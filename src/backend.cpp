#include "scratch/backend.hpp"
#include "scratch/numeric.hpp"
#include "scratch/assembly.hpp"
#include "scratch/slot_memory.hpp"
#include "scratch/slot_numeric.hpp"
#include "scratch/constants.hpp"
#include <llvm-c/Core.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <sstream>

namespace scratch {
namespace {
constexpr const char* MEMORY = "__scl_memory";
constexpr const char* SP = "__scl_sp";
constexpr const char* HP = "__scl_heap";
constexpr const char* STATUS = "__scl_status";
unsigned size_of(const Json& t) {
    const uint64_t n=t.value("size",uint64_t(0));
    if(n>200000)throw Error("value storage size exceeds the Scratch memory capacity");
    return static_cast<unsigned>(n);
}
unsigned bits_of(const Json& t) { return t.value("bits", size_of(t) * 8); }
unsigned align_up(unsigned n, unsigned a) {
    a=std::max(1u,a);const uint64_t result=(uint64_t(n)+a-1)/a*a;
    if(result>200000)throw Error("aligned layout exceeds the Scratch memory capacity");
    return static_cast<unsigned>(result);
}
bool starts(const std::string& s, const std::string& prefix) { return s.compare(0, prefix.size(), prefix) == 0; }
bool invariant_group_pointer(const std::string& name) {
    return starts(name,"llvm.launder.invariant.group.") || starts(name,"llvm.strip.invariant.group.");
}
Bytes literal(uint64_t n, unsigned bytes) {
    Bytes b; for (unsigned i=0; i<bytes; ++i) { b.push_back(i<8 ? (n & 255) : 0); n >>= 8; } return b;
}
Bytes zeros(unsigned n) { return Bytes(n, Expr(0)); }
struct Slot { unsigned offset; Json type; };
struct Function {
    const Json* source = nullptr;
    std::string name, entry, body;
    unsigned address = 0, frame_size = 0, outgoing = 0, outgoing_size = 0;
    std::map<std::string, Slot> slots;
    std::map<std::string, unsigned> block_ids;
    std::map<std::string, const Json*> blocks;
    std::vector<unsigned> arg_offsets;
    std::map<std::string,unsigned> native;
    std::set<std::string> packed, unpacked, forwarded;
    std::set<std::string> wide_inputs, wide_results, need_words;
    std::map<std::string,unsigned> singles,local_numbers;
};

class Compiler {
    const Json& module;
    BackendOptions options;
    Project project;
    Numeric numeric{true};
    SlotMemory slot_memory;
    SlotNumeric slot_numeric;
    bool building_runtime=false,uses_tail=false,uses_indirect=false;
    Expr runtime_destination;
    std::map<std::string,std::string> runtime_operations;
    std::set<std::string> kernels;
    std::map<std::string,unsigned> constant_slots;
    std::vector<std::pair<unsigned,Json>> constant_initializers;
    unsigned pointer_bytes, serial = 0, data_start = 0, heap_start = 0, boot_args = 0, boot_result = 0, tail_args = 0, tail_size = 16;
    std::map<std::string, Function> functions;
    std::map<std::string, uint64_t> symbols;
    std::map<std::string, Json> aliases;
    std::map<std::pair<std::string,std::string>,unsigned> block_addresses;
    std::map<std::string, const Json*> declarations;
    unsigned argv_address=0;
    std::vector<std::pair<unsigned,std::string>> argument_strings;
    Function* current = nullptr;
    std::string current_block;
    std::string temp(const std::string& hint = "t") { return "__scl_"+hint+std::to_string(serial++); }
    Expr save(Expr e, Script& out, const std::string& hint="t") { auto n=temp(hint); out.push_back(set(n,e)); return var(n); }
    void error(const std::string& why) const {
        throw Error((current ? "function '"+current->name+"', block '"+current_block+"': " : "") + why);
    }
    Script trap(const std::string& why) {
        return slot_memory.trap(why);
    }
    static unsigned script_weight(const Json& value) {
        unsigned count=value.is_object() && value.contains("op") ? 1 : 0;
        if(value.is_object()) {
            for(const auto& child:value.items())if(child.key()!="debug_point")count+=script_weight(child.value());
        }else if(value.is_array())for(const auto& child:value)count+=script_weight(child);
        return count;
    }
    static bool contains_ssa_reference(const Json& value) {
        if(value.is_object() && value.value("kind","")=="ref")return true;
        if(value.is_structured())for(const auto& child:value)if(contains_ssa_reference(child))return true;
        return false;
    }
    Script outline_script(Script code) {
        // Large STL functions can overwhelm TurboWarp's JS compiler when one
        // Scratch procedure contains tens of thousands of reporter blocks.
        // Helpers share the existing LLVM frame; they do not allocate another
        // virtual frame or change phi, return, recursion or musttail semantics.
        constexpr unsigned limit=512;
        for(auto& statement:code)if(statement.contains("branches")) {
            for(auto& branch:statement["branches"])
                branch=outline_script(branch.get<Script>());
        }
        unsigned total=0;for(const auto& statement:code)total+=script_weight(statement);
        if(total<=limit)return code;
        Script calls,part;unsigned weight=0;
        auto flush=[&] {
            if(part.empty())return;
            const auto name=temp("chunk");
            project.procedure(name,{"frame","args","result"},std::move(part));
            calls.push_back(call(name,{arg("frame"),arg("args"),arg("result")}));
            part.clear();weight=0;
        };
        for(auto& statement:code) {
            const auto size=script_weight(statement);
            if(weight && weight+size>limit)flush();
            weight+=size;part.push_back(std::move(statement));
        }
        flush();return calls;
    }
    Bytes read(Expr address, unsigned count) {
        Bytes b; for(unsigned i=0;i<count;++i) b.push_back(item(MEMORY,i ? add(address,i) : address)); return b;
    }
    void write(Expr address, const Bytes& bytes, Script& out) {
        if(bytes.empty())return;
        if(std::all_of(bytes.begin(),bytes.end(),[](const Expr& b){return b.is_number() && b==0;})) {
            out.push_back(slot_memory.fill(address,0,static_cast<unsigned>(bytes.size())));return;
        }
        for(unsigned i=0;i<bytes.size();++i) out.push_back(replace(MEMORY,i?add(address,i):address,bytes[i]));
    }
    Bytes snapshot(const Bytes& b, Script& out) { Bytes r; for(const auto& x:b) r.push_back(save(x,out,"byte")); return r; }
    Expr frame() { return arg("frame"); }
    Expr address_of(const std::string& id) {
        if(!current || !current->slots.count(id)) error("unknown SSA value '"+id+"'");
        return add(frame(),current->slots.at(id).offset);
    }
    Expr operand_slot(const Json& operand,Script&) {
        const auto kind=operand.value("kind","");
        if(kind=="ref")return address_of(operand.at("id"));
        if(kind=="runtime_slot")return operand.at("address");
        const auto encoded=constant_value(operand);
        const auto key=Json(encoded).dump();
        auto found=constant_slots.find(key);
        if(found!=constant_slots.end())return found->second;
        const unsigned count=size_of(operand.at("type"));
        unsigned address=align_up(heap_start,operand.at("type").value("align",1u));
        if(uint64_t(address)+count+256>=options.memory_size)error("constant pool exceeds configured memory capacity");
        heap_start=address+std::max(1u,count);
        constant_slots[key]=address;constant_initializers.push_back({address,{{"kind","bytes"},{"type",operand.at("type")},{"bytes",encoded}}});
        return address;
    }
    void slot_copy(Expr destination,Expr source,unsigned bytes,Script& out) {
        if(bytes && destination!=source)out.push_back(slot_memory.copy(destination,source,bytes));
    }
    // A slot argument normally costs an add and a frame reporter. Pass
    // the frame just once, keeping all offsets in literal argument sockets.
    // A separate signature for absolute operands avoids a tag test per
    // argument, and the explicit base survives nested calls and dynamic SP.
    std::map<std::string,std::string> relative_calls;
    bool frame_offset(const Expr& value,unsigned& offset) {
        if(value==frame()){offset=0;return true;}
        if(!value.is_object() || value.value("op","")!="operator_add")return false;
        const auto& inputs=value.at("inputs");
        const auto& delta=inputs.at("NUM2");
        if(!delta.is_number_unsigned() || !frame_offset(inputs.at("NUM1"),offset))return false;
        offset+=delta.get<unsigned>();
        return true;
    }
    void compact_instruction(Script& code,std::size_t first,const std::string& op) {
        if(first==code.size())return;
        // An edge or return passes only stable slot addresses and literals.
        // Keep other multi-step instructions separate: later arguments can
        // depend on the result of an earlier call.
        const bool edge=op=="br";
        const bool group=edge || op=="ret";
        if(!group && (code.size()!=first+1 || !code[first].contains("callee")))return;

        std::vector<std::string> parameters{"frame"};
        std::vector<Expr> actual{frame()};
        bool relative=false;
        auto bind=[&](Expr& value) {
            unsigned offset=0;
            const bool local=frame_offset(value,offset);
            if(local && !offset)return; // Already the frame parameter.
            relative|=local;
            parameters.push_back("a"+std::to_string(parameters.size()));
            actual.push_back(local?Expr(offset):value);
            value=arg(parameters.back());
            if(local)value=add(frame(),value);
        };
        auto bind_call=[&](Stmt& op) {
            if(op.at("op")=="data_replaceitemoflist") {
                // A one-byte PC write has a frame index and a literal target.
                bind(op.at("inputs").at("ITEM"));
                return;
            }
            for(auto& value:op.at("args")) {
                // memset can take the low byte of a slot as an input.
                if(value.is_object() && value.value("op","")=="data_itemoflist")
                    bind(value.at("inputs").at("INDEX"));
                else bind(value);
            }
        };
        Script body(code.begin()+first,code.end());
        for(auto& statement:body) {
            if(edge && statement.at("op")=="control_if_else") {
                bind(statement.at("inputs").at("CONDITION").at("inputs").at("INDEX"));
                for(auto& arm:statement.at("branches"))for(auto& move:arm)bind_call(move);
            }else bind_call(statement);
        }
        if(!relative && body.size()==1 && body.front().at("op")!="control_if_else")return;

        // The normalized body is the cache key. It includes the destination
        // helper, relative/absolute argument positions and both phi schedules,
        // but no SSA offsets, constant addresses or block numbers.
        auto& name=relative_calls[Json(body).dump()];
        if(name.empty()) {
            name="__scl_relative_"+std::to_string(relative_calls.size());
            project.procedure(name,parameters,std::move(body));
        }
        code.resize(first);
        code.push_back(call(name,actual));
    }
    // Keep the displacement exact: fixed GEPs pass literal bytes, indexed
    // GEPs add the bias in two 32-bit halves during multiplication.
    void scalar_gep(const Json& i,Script& out) {
        const auto& type=i.at("type");
        const auto& base=i.at("operands")[0];
        const unsigned bits=type.value("index_bits",bits_of(type));
        Json fixed=i;fixed["kind"]="constexpr";
        fixed["operands"]=Json::array({{{"kind","zero"},{"type",type}}});
        fixed["gep"]=Json::array();
        std::vector<const Json*> dynamic;
        for(const auto& step:i.at("gep")) {
            if(step.contains("offset") || step.at("index").value("kind","")!="ref")fixed["gep"].push_back(step);
            else if(step.at("stride")!=0)dynamic.push_back(&step);
        }
        // The general byte arithmetic path also handles partial-byte index
        // layouts and products too large for the fast path's exact bound.
        if(!bits || bits%8 || bits>pointer_bytes*8 || std::any_of(dynamic.begin(),dynamic.end(),[](const Json* step){
            return step->at("stride").get<uint64_t>()>0xffffffffULL || bits_of(step->at("index").at("type"))%8;
        })) {
            store_result(i,operation(i,out),out);
            return;
        }
        auto bias=constant_value(fixed);
        uint32_t lo=0,hi=0;
        for(unsigned k=0;k<bits/8;++k)(k<4?lo:hi)|=uint32_t(bias.at(k))<<(8*(k%4));
        auto d=address_of(i.at("id")),a=operand_slot(base,out);
        if(!lo && !hi && dynamic.empty()){slot_copy(d,a,pointer_bytes,out);return;}
        // Keep the guest pointer byte-addressable. Two 32-bit limbs and
        // a bounded stride leave enough headroom for exact binary64 carries.
        if(word_gep(i)) {
            if(dynamic.empty())dynamic.push_back(nullptr);
            for(const auto* step:dynamic) {
                auto n=step?size_of(step->at("index").at("type")):0;
                const std::string name="__scl_gep_words_"+std::to_string(n);
                if(kernels.insert(name).second) {
                    auto base=arg("A"),dest=arg("D"),index=arg("I");
                    Script body;
                    auto low=add(word(base,4),arg("L"));
                    auto high=add(word(add(base,4),4),arg("H"));
                    if(n) {
                        auto digit=cell(index);
                        if(n==4 && options.integer_mode==NumericMode::Ultra)digit=mod(digit,limb);
                        low=add(low,mul(digit,arg("S")));
                        auto top=n==8?cell(index,1):mul(gt(digit,2147483647),-1);
                        high=add(high,mul(top,arg("S")));
                    }
                    low=save(low,body);
                    high=save(add(high,floor_(scratch::div(low,limb))),body);
                    split_word(body,dest,low,4);
                    split_word(body,add(dest,4),high,4);
                    project.procedure(name,{"D","A","L","H","I","S"},body);
                }
                out.push_back(call(name,{d,a,lo,hi,step?native_slot(step->at("index"),out):Expr(0),
                    step?step->at("stride"):Expr(0)}));
                a=d;lo=hi=0;
            }
            return;
        }
        // A pointer has at most eight bytes. The bounded carry chain
        // avoids converting a 64-bit displacement into a Scratch number.
        if(dynamic.empty()) {
            const std::string name="__scl_gep_offset";
            if(kernels.insert(name).second) {
                Script body;
                std::vector<std::string> params={"D","base"};
                Expr carry=0;
                for(unsigned k=0;k<bits/8;++k) {
                    params.push_back("b"+std::to_string(k));
                    auto sum=save(add(add(item(MEMORY,add(arg("base"),k)),arg(params.back())),carry),body);
                    body.push_back(replace(MEMORY,add(arg("D"),k),mod(sum,256)));
                    carry=floor_(scratch::div(sum,256));
                }
                if(bits/8<pointer_bytes)slot_copy(add(arg("D"),bits/8),add(arg("base"),bits/8),pointer_bytes-bits/8,body);
                project.procedure(name,params,std::move(body));
            }
            std::vector<Expr> args{d,a};
            for(unsigned k=0;k<bits/8;++k)args.push_back(bias.at(k));
            out.push_back(call(name,args));
            return;
        }
        const std::string name="__scl_gep_index";
        if(kernels.insert(name).second) {
            auto k=temp("gep_byte"),carry=temp("gep_carry"),digit=temp("gep_index");
            Script body={set(k,0),set(carry,arg("lo"))};
            Script step;
            if(bits>32)step.push_back(iff(eq(var(k),4),{set(carry,add(var(carry),arg("hi")))}));
            auto high=item(MEMORY,sub(add(arg("index"),arg("bytes")),1));
            auto fill=save(mul(floor_(scratch::div(high,128)),255),body);
            step.push_back(iff(lt(var(k),arg("bytes")),
                {set(digit,item(MEMORY,add(arg("index"),var(k))))},{set(digit,fill)}));
            // 8-bit digit times a 32-bit stride plus bias and carry < 2^41.
            auto sum=add(add(var(carry),item(MEMORY,add(arg("base"),var(k)))),mul(var(digit),arg("stride")));
            extend(step,{set(carry,sum),replace(MEMORY,add(arg("D"),var(k)),mod(var(carry),256)),
                set(carry,floor_(scratch::div(var(carry),256))),set(k,add(var(k),1))});
            body.push_back(repeat(bits/8,step));
            if(bits/8<pointer_bytes)slot_copy(add(arg("D"),bits/8),add(arg("base"),bits/8),pointer_bytes-bits/8,body);
            project.procedure(name,{"D","base","lo","hi","index","bytes","stride"},std::move(body));
        }
        for(const auto* step:dynamic) {
            const auto& index=step->at("index");
            out.push_back(call(name,{d,a,lo,hi,operand_slot(index,out),size_of(index.at("type")),step->at("stride")}));
            a=d;lo=hi=0;
        }
    }
    void allocate(const Json& i,Script& out) {
        const auto& t=i.at("allocated_type");
        const auto& amount=i.at("operands")[0];
        const unsigned size=t.value("alloc_size",size_of(t)),align=std::max(1u,i.value("align",t.value("align",1u)));
        const unsigned bytes=size_of(amount.at("type"));
        auto name="__scl_alloca_"+std::to_string(bytes);
        if(kernels.insert(name).second) {
            Script body;
            auto count=slot_memory.decode_unsigned(arg("count"),bytes,body,"allocation count");
            auto next=save(mul(floor_(scratch::div(sub(var(SP),mul(count,arg("size"))),arg("align"))),arg("align")),body);
            body.push_back(iff(lt(next,var(HP)),trap("stack exhausted")));
            if(slot_memory.tagged) {
                // A previous frame can leave partial tags in recycled stack
                // space, including just below the first live guest byte.
                body.push_back(slot_memory.fill(next,0,sub(var(SP),next)));
                body.push_back(iff(gt(next,var(HP)),{put(sub(next,1),0)}));
            }
            extend(body,{set(SP,next),slot_memory.encode(arg("D"),next)});
            project.procedure(name,{"D","count","size","align"},std::move(body));
        }
        out.push_back(call(name,{address_of(i.at("id")),operand_slot(amount,out),size,align}));
    }
    void share_instruction(const Json& original,Script& out) {
        Json model=original;model.erase("id");model.erase("debug");model.erase("debug_origin");
        std::vector<Json> operands;
        std::map<std::string,unsigned> indexes;
        std::function<void(Json&)> bind=[&](Json& node) {
            if(node.is_object()) {
                const auto kind=node.value("kind","");
                if(node.contains("type") && (kind=="ref" || kind=="bytes" || kind=="zero" || kind=="undef" || kind=="poison" || kind=="symbol" || kind=="aggregate" || kind=="constexpr" || kind=="blockaddress")) {
                    const auto key=node.dump();auto it=indexes.find(key);unsigned index;
                    if(it==indexes.end()){index=static_cast<unsigned>(operands.size());indexes[key]=index;operands.push_back(node);}else index=it->second;
                    node={{"kind","runtime_slot"},{"type",node.at("type")},{"address",arg("a"+std::to_string(index))}};return;
                }
                for(auto& item:node.items())if(item.key()!="callee")bind(item.value());
            }else if(node.is_array())for(auto& child:node)bind(child);
        };
        bind(model);
        const auto key=model.dump();auto found=runtime_operations.find(key);
        std::string procedure;
        if(found==runtime_operations.end()) {
            procedure="__scl_rt_op_"+std::to_string(runtime_operations.size());runtime_operations[key]=procedure;
            std::vector<std::string> parameters={"D"};
            for(unsigned n=0;n<operands.size();++n)parameters.push_back("a"+std::to_string(n));
            Script body;building_runtime=true;runtime_destination=arg("D");
            instruction(model,body);
            runtime_destination=nullptr;building_runtime=false;
            project.procedure(procedure,parameters,std::move(body));
        }else procedure=found->second;
        std::vector<Expr> arguments={size_of(original.at("type"))?address_of(original.at("id")):Expr(boot_result)};
        for(const auto& operand:operands)arguments.push_back(operand_slot(operand,out));
        out.push_back(call(procedure,arguments));
    }
    Expr small(const Bytes& b, Script& out, const std::string& what) {
        if(b.empty()) return 0;
        Expr result=0, factor=1;
        for(unsigned i=0;i<std::min<unsigned>(3,static_cast<unsigned>(b.size()));++i) {
            result=add(result,mul(b[i],factor)); factor=mul(factor,256);
        }
        if(b.size()>3) {
            Expr nonzero=eq(0,1);
            for(unsigned i=3;i<b.size();++i) nonzero=lor(nonzero,lnot(eq(b[i],0)));
            out.push_back(iff(nonzero,trap(what+" exceeds addressable memory")));
        }
        return save(result,out,"index");
    }
    Expr checked_address(const Bytes& b, unsigned n, Script& out) {
        Expr p=small(b,out,"pointer");
        if(n) out.push_back(iff(lor(lt(p,data_start),gt(add(p,n-1),options.memory_size)),trap("invalid memory access")));
        return p;
    }
    Expr vector_index(const Bytes& bytes, unsigned count, Script& out) {
        Expr low=0, valid=eq(0,0);double factor=1;
        for(unsigned i=0;i<bytes.size();++i) {
            if(i<3){low=add(low,mul(bytes[i],factor));factor*=256;}
            else valid=land(valid,eq(bytes[i],0));
        }
        auto name=temp("vector_index");out.push_back(set(name,count));
        out.push_back(iff(valid,{set(name,low)}));
        return var(name);
    }
    Bytes from_small(Expr n,unsigned count) {
        Bytes b; double factor=1;
        for(unsigned i=0;i<count;++i) { b.push_back(i<3 ? mod(floor_(scratch::div(n,factor)),256) : Expr(0)); factor*=256; }
        return b;
    }
    Bytes accept(NumericResult r, Script& out) { extend(out,r.code); return r.bytes; }
    Bytes canonical(Bytes bytes, const Json& type) {
        const auto kind = type.value("kind", "");
        if ((kind == "int" || kind == "vector") && !bytes.empty()) {
            const unsigned bits = bits_of(type);
            if (bits % 8) bytes.back() = mod(bytes.back(), 1u << (bits % 8));
        }
        return bytes;
    }
    unsigned aggregate_offset(const Json& type,const Json& indices,Json* final_type=nullptr) {
        Json t=type; unsigned offset=0;
        for(const auto& ix:indices) {
            unsigned i=ix.get<unsigned>(); const auto kind=t.value("kind","");
            if(kind=="struct") { offset+=t.at("offsets").at(i).get<unsigned>(); t=t.at("fields").at(i); }
            else if(kind=="array") { offset+=i*t.at("element").value("alloc_size",size_of(t.at("element"))); t=t.at("element"); }
            else error("invalid aggregate index");
        }
        if(final_type) *final_type=t; return offset;
    }
    Bytes element(const Bytes& bytes,unsigned index,unsigned bits) {
        if(bits%8==0) {
            const unsigned offset=index*(bits/8), count=bits/8;
            if(offset+count>bytes.size())error("vector value has insufficient storage");
            return Bytes(bytes.begin()+offset,bytes.begin()+offset+count);
        }
        Bytes r((bits+7)/8,Expr(0));
        for(unsigned bit=0;bit<bits;++bit) {
            unsigned src=index*bits+bit;
            if(src/8>=bytes.size()) error("vector value has insufficient storage");
            Expr v=mod(floor_(scratch::div(bytes[src/8],1u<<(src%8))),2);
            r[bit/8]=add(r[bit/8],mul(v,1u<<(bit%8)));
        }
        return r;
    }
    void pack(Bytes& target,const Bytes& value,unsigned bit_offset,unsigned bits) {
        if(bit_offset%8==0 && bits%8==0) {
            const unsigned offset=bit_offset/8,count=bits/8;
            if(offset+count>target.size() || count>value.size())error("packed value exceeds target storage");
            for(unsigned i=0;i<count;++i) {
                if(target[offset+i].is_number() && target[offset+i]==0)target[offset+i]=value[i];
                else target[offset+i]=add(target[offset+i],value[i]);
            }
            return;
        }
        for(unsigned bit=0;bit<bits;++bit) {
            unsigned dst=bit_offset+bit;
            if(dst/8>=target.size()) error("packed value exceeds target storage");
            target[dst/8]=add(target[dst/8],mul(mod(floor_(scratch::div(value[bit/8],1u<<(bit%8))),2),1u<<(dst%8)));
        }
    }
    std::vector<unsigned> constant_value(const Json& v,std::set<std::string>* resolving=nullptr) {
        std::set<std::string> own;auto& seen=resolving?*resolving:own;
        return evaluate_constant(v,[&](const Json& symbol) {
            const unsigned n=size_of(symbol.at("type"));std::vector<unsigned> bytes(n,0);
            if(symbol.at("kind")=="blockaddress") {
                const auto key=std::make_pair(symbol.at("function").get<std::string>(),symbol.at("block").get<std::string>());
                if(!block_addresses.count(key))error("unallocated block address");
                uint64_t address=block_addresses.at(key);
                for(unsigned i=0;i<std::min(n,8u);++i){bytes[i]=address&255;address>>=8;}
                return bytes;
            }
            const std::string name=symbol.at("name");
            if(symbols.count(name)) {
                uint64_t address=symbols.at(name);
                for(unsigned i=0;i<std::min(n,8u);++i){bytes[i]=address&255;address>>=8;}
            }else if(aliases.count(name)) {
                if(!seen.insert(name).second)error("cyclic alias '"+name+"'");
                bytes=constant_value(aliases.at(name),&seen);bytes.resize(n,0);seen.erase(name);
            }else if(name=="__scrpp_io_read" || name=="__scrpp_io_write") {
                error("standard I/O terminal adapter is missing; link console >= 0.2.0 with SDK ABI 2 (or provide "+name+")");
            }else error("unresolved symbol '"+name+"'");
            const auto offset=symbol.value("addend",int64_t(0));unsigned carry=0;
            for(unsigned i=0;i<n;++i) {
                unsigned delta=i<8?((static_cast<uint64_t>(offset)>>(i*8))&255u):(offset<0?255u:0u);
                unsigned sum=bytes[i]+delta+carry;bytes[i]=sum&255;carry=sum>>8;
            }
            return bytes;
        });
    }
    Bytes value(const Json& v,Script& out,std::set<std::string>* resolving=nullptr) {
        const auto kind=v.value("kind","");const unsigned n=size_of(v.at("type"));
        if(kind=="ref")return read(address_of(v.at("id")),n);
        if(kind=="runtime_slot")return snapshot(read(v.at("address"),n),out);
        if(kind=="runtime_bytes")return v.at("bytes").get<Bytes>();
        Bytes result;for(auto byte:constant_value(v,resolving))result.push_back(byte);return result;
    }
    // Packed vectors are little-endian bit streams. A power-of-two lookup
    // keeps dynamic bit addressing exact without logarithms or exponentials.
    Expr bit_scale(Expr bit) {
        project.lists["__scl_bit_scale"]=Json::array({1,2,4,8,16,32,64,128});
        return item("__scl_bit_scale",add(mod(bit,8),1));
    }
    Expr field(Expr byte,Expr scale,unsigned modulus) {
        return mod(floor_(scratch::div(byte,scale)),modulus);
    }
    void packed_element(bool insert,Expr vector,Expr scalar,Expr index,unsigned width,Script& out) {
        // The caller has copied the original vector or cleared the scalar.
        // A lane that divides a byte needs only one masked read/modify/write.
        auto start=save(mul(index,width),out);
        auto transfer=[&](Expr bit,unsigned count,Script& code) {
            auto pos=count==width?start:save(add(start,bit),code);
            auto v=save(add(vector,floor_(scratch::div(pos,8))),code);
            auto s=count==width?scalar:save(add(scalar,floor_(scratch::div(bit,8))),code);
            auto vs=save(bit_scale(pos),code);
            auto ss=count==width?Expr(1):save(bit_scale(bit),code);
            auto x=field(item(MEMORY,v),vs,1u<<count);
            if(insert) {
                auto y=field(item(MEMORY,s),ss,1u<<count);
                code.push_back(replace(MEMORY,v,add(item(MEMORY,v),mul(sub(y,x),vs))));
            } else code.push_back(replace(MEMORY,s,add(item(MEMORY,s),mul(x,ss))));
        };
        if(8%width==0)transfer(0,width,out);
        else {
            auto k=temp("bit");Script body;
            transfer(var(k),1,body);
            body.push_back(set(k,add(var(k),1)));
            extend(out,{set(k,0),repeat(width,body)});
        }
    }
    // Get just the current lane. No whole-vector snapshot is needed because
    // shared operations write a separate SSA result.
    Bytes lane_bytes(const Json& operand,Expr lane,Script& out) {
        const auto& type=operand.at("type");
        if(type.value("kind","")!="vector")return value(operand,out);
        const unsigned width=bits_of(type.at("element"));
        auto base=operand_slot(operand,out);
        if(width%8==0)return read(add(base,mul(lane,width/8)),width/8);
        auto bit=save(mul(lane,width),out);
        auto offset=save(floor_(scratch::div(bit,8)),out);
        auto scale=save(bit_scale(bit),out);
        Bytes result;
        for(unsigned k=0;k<width;k+=8) {
            auto pos=add(offset,k/8);
            auto word=item(MEMORY,add(base,pos));
            unsigned take=std::min(8u,width-k);
            if(8%width!=0) {
                auto high=temp("high");
                out.push_back(iff(lt(add(pos,1),size_of(type)),
                    {set(high,item(MEMORY,add(base,add(pos,1))))},{set(high,0)}));
                word=add(word,mul(var(high),256));
            }
            result.push_back(field(word,scale,1u<<take));
        }
        return result;
    }
    // Packed results start at zero. Adjacent lanes contribute disjoint
    // fields to a shared byte, so their contributions can simply be added.
    void write_lane(Expr base,Expr lane,unsigned width,const Bytes& bytes,Script& out) {
        if(width%8==0){write(add(base,mul(lane,width/8)),bytes,out);return;}
        auto bit=save(mul(lane,width),out);
        auto pos=save(add(base,floor_(scratch::div(bit,8))),out);
        auto scale=save(bit_scale(bit),out);
        for(unsigned k=0;k<width;k+=8) {
            auto x=save(mul(mod(bytes.at(k/8),1u<<std::min(8u,width-k)),scale),out);
            auto low=add(pos,k/8),high=add(low,1);
            out.push_back(replace(MEMORY,low,add(item(MEMORY,low),mod(x,256))));
            if(8%width!=0)out.push_back(iff(gt(x,255),{
                replace(MEMORY,high,add(item(MEMORY,high),floor_(scratch::div(x,256))))
            }));
        }
    }
    // One scaled index is the common vector GEP. Fuse sign extension,
    // multiplication and pointer addition into a byte stream. A 32-bit
    // stride times a byte plus carry fits exactly in a Scratch number.
    bool scaled_vector_gep(const Json& inst,Script& out) {
        const auto& steps=inst.at("gep");
        const auto& vt=inst.at("type");
        const auto& ptr=vt.at("element");
        if(steps.size()!=1 || !steps[0].contains("index") ||
           steps[0].at("stride").get<uint64_t>()>0xffffffffULL ||
           ptr.value("index_bits",bits_of(ptr))!=bits_of(ptr))return false;
        const auto& index=steps[0].at("index");
        const auto& type=index.at("type");
        const auto& element=type.value("kind","")=="vector"?type.at("element"):type;
        if(bits_of(element)%8)return false;
        const unsigned n=size_of(element),p=size_of(ptr);
        auto lane=temp("lane"),k=temp("byte"),carry=temp("carry"),digit=temp("digit");
        Script body;
        auto base=[&](const Json& operand,unsigned stride) {
            auto address=operand_slot(operand,out);
            if(operand.at("type").value("kind","")=="vector")
                address=save(add(address,mul(var(lane),stride)),body);
            return address;
        };
        auto a=base(inst.at("operands")[0],p),b=base(index,n);
        auto d=save(add(runtime_destination,mul(var(lane),p)),body);
        Script step;
        auto read_digit=set(digit,item(MEMORY,add(b,var(k))));
        if(n<p) {
            auto fill=save(mul(floor_(scratch::div(item(MEMORY,add(b,n-1)),128)),255),body);
            step.push_back(iff(lt(var(k),n),{read_digit},{set(digit,fill)}));
        } else step.push_back(read_digit);
        extend(step,{
            set(carry,add(var(carry),add(item(MEMORY,add(a,var(k))),mul(var(digit),steps[0].at("stride"))))),
            replace(MEMORY,add(d,var(k)),mod(var(carry),256)),
            set(carry,floor_(scratch::div(var(carry),256))),set(k,add(var(k),1))
        });
        extend(body,{set(k,0),set(carry,0),repeat(p,step),set(lane,add(var(lane),1))});
        extend(out,{set(lane,0),repeat(vt.at("count"),body)});
        return true;
    }
    void vector_operation(const Json& inst,Script& out) {
        const auto& type=inst.at("type");
        auto lane=temp("lane");Script body;
        auto scalar_operand=[&](const Json& operand) -> Json {
            const auto& t=operand.at("type");
            if(t.value("kind","")!="vector")return operand;
            return {{"kind","runtime_bytes"},{"type",t.at("element")},{"bytes",lane_bytes(operand,var(lane),body)}};
        };
        Json scalar=inst;
        scalar["type"]=type.at("element");
        if(inst.contains("gep")) {
            scalar["operands"][0]=scalar_operand(inst.at("operands")[0]);
            for(auto& step:scalar.at("gep"))
                if(step.contains("index"))step["index"]=scalar_operand(step.at("index"));
        } else {
            for(auto& operand:scalar.at("operands"))operand=scalar_operand(operand);
        }
        if(bits_of(type.at("element"))%8)
            out.push_back(slot_memory.fill(runtime_destination,0,size_of(type)));
        auto result=operation(scalar,body);
        write_lane(runtime_destination,var(lane),bits_of(type.at("element")),result,body);
        body.push_back(set(lane,add(var(lane),1)));
        extend(out,{set(lane,0),repeat(type.at("count"),body)});
    }
    Bytes operation(const Json& inst,Script& out) {
        const std::string op=inst.at("op"); const Json& t=inst.at("type");
        const auto& ops=inst.at("operands");
        if(op=="getelementptr" || op=="gep") {
            Bytes base=snapshot(value(ops.at(0),out),out); unsigned pbits=bits_of(t), ibits=t.value("index_bits",pbits);
            if(!ibits) ibits=pbits;
            Bytes sum=pbits==ibits?base:accept(numeric.cast("trunc",pbits,ibits,base),out);
            for(const auto& step:inst.at("gep")) {
                Bytes delta;
                if(step.contains("offset_bytes")){for(const auto& byte:step.at("offset_bytes"))delta.push_back(byte);delta.resize((ibits+7)/8,0);}
                else if(step.contains("offset")) delta=literal(step.at("offset").get<uint64_t>(),(ibits+7)/8);
                else {
                    auto x=value(step.at("index"),out);
                    const unsigned source_bits=bits_of(step.at("index").at("type"));
                    if(source_bits!=ibits)x=accept(numeric.cast(source_bits>ibits?"trunc":"sext",source_bits,ibits,x),out);
                    const uint64_t stride=step.at("stride");
                    if(stride==1)delta=x;
                    else if(stride && !(stride&(stride-1))) {
                        unsigned shift=0;for(uint64_t s=stride;s>1;s>>=1)++shift;
                        delta=accept(numeric.binary("shl",ibits,x,literal(shift,(ibits+7)/8)),out);
                    }else delta=accept(numeric.binary("mul",ibits,x,literal(stride,(ibits+7)/8)),out);
                }
                sum=accept(numeric.binary("add",ibits,sum,delta),out);
            }
            for(unsigned i=0;i<base.size();++i) {
                if(i*8>=ibits) continue;
                if((i+1)*8<=ibits) base[i]=sum.at(i);
                else base[i]=add(sum.at(i),mul(floor_(scratch::div(base[i],1u<<(ibits%8))),1u<<(ibits%8)));
            }
            return base;
        }
        if(op=="freeze") return snapshot(value(ops.at(0),out),out);
        if(op=="select") {
            Bytes c=value(ops.at(0),out), a=value(ops.at(1),out), b=value(ops.at(2),out);
            Bytes r; Script yes,no;
            for(unsigned i=0;i<size_of(t);++i) { auto n=temp("select"); r.push_back(var(n)); yes.push_back(set(n,a.at(i)));no.push_back(set(n,b.at(i))); }
            out.push_back(iff(c.at(0),yes,no)); return r;
        }
        if(op=="bitcast") { auto b=value(ops.at(0),out); if(b.size()!=size_of(t))error("invalid bitcast storage size"); return b; }
        static const std::set<std::string> binary={"add","sub","mul","udiv","sdiv","urem","srem","and","or","xor","shl","lshr","ashr"};
        static const std::set<std::string> casts={"trunc","zext","sext","ptrtoint","inttoptr"};
        if(binary.count(op) || op=="icmp" || casts.count(op)) {
            auto a=value(ops.at(0),out); auto source=ops.at(0).at("type");
            if(casts.count(op)) return accept(numeric.cast(op,bits_of(source),bits_of(t),a),out);
            auto b=value(ops.at(1),out);
            if(op=="icmp") return accept(numeric.compare(inst.at("predicate"),bits_of(source),a,b),out);
            return accept(numeric.binary(op,bits_of(t),a,b),out);
        }
        if(op=="shufflevector") {
            auto a=value(ops.at(0),out),b=value(ops.at(1),out); auto vt=ops.at(0).at("type");
            unsigned width=bits_of(vt.at("element")),count=vt.at("count"); Bytes r=zeros(size_of(t)); unsigned i=0;
            for(const auto& m:inst.at("mask")) {int ix=m.get<int>(); if(ix>=0)pack(r,element(ix<static_cast<int>(count)?a:b,ix%count,width),i*width,width);++i;}
            return snapshot(r,out);
        }
        error("unsupported value instruction '"+op+"'"); return {};
    }
    void store_result(const Json& i,const Bytes& b,Script& out) {
        if(!size_of(i.at("type")))return;
        if(b.size()!=size_of(i.at("type"))) error("result byte count mismatch for '"+i.at("op").get<std::string>()+"'");
        write(runtime_destination.is_null()?address_of(i.at("id")):runtime_destination,canonical(b,i.at("type")),out);
    }
    Stmt set_pc(unsigned target) {
        // The dispatcher reads only the low byte for up to 255 blocks.
        // Leave the remaining reserved frame bytes untouched in that case.
        if(current->block_ids.size()<=255)return replace(MEMORY,frame(),target);
        return slot_memory.encode(frame(),target,4);
    }
    // Copy plans are sequences of (destination offset, source, byte count).
    // Negative sources denote absolute constant slots. Plans contain no
    // guest pointers and run synchronously before a branch or guest call.
    struct Transfer { unsigned dst; int src; unsigned bytes; };
    using Transfers=std::vector<Transfer>;
    static constexpr const char* moves="__scl_moves";
    static constexpr const char* move_table="__scl_move_table";
    std::map<std::vector<int>,unsigned> move_plans;

    int transfer_source(const Json& value,Script& out) {
        if(value.value("kind","")=="ref")return int(current->slots.at(value.at("id")).offset);
        return -operand_slot(value,out).get<int>();
    }
    void install_moves() {
        const char *pos="__scl_move_pos",*src="__scl_move_src",*dst="__scl_move_dst",*len="__scl_move_len";
        // Fixed-size copies already have overlap-safe fast paths.
        Script copy={slot_memory.copy(var(dst),var(src),var(len))};
        for(unsigned n:{1u,2u,8u,4u})
            copy={iff(eq(var(len),n),{slot_memory.copy(var(dst),var(src),n)},std::move(copy))};
        Script step={
            set(dst,add(frame(),item(move_table,var(pos)))),
            set(src,item(move_table,add(var(pos),1))),
            iff(lt(var(src),0),{set(src,sub(0,var(src)))},{set(src,add(frame(),var(src)))}),
            set(len,item(move_table,add(var(pos),2)))
        };
        extend(step,copy);
        step.push_back(set(pos,add(var(pos),3)));
        project.procedure(moves,{"frame","plan"},{
            set(pos,add(arg("plan"),1)),repeat(item(move_table,arg("plan")),step)
        });
    }
    unsigned plan_for(const Transfers& transfers,Script& overflow) {
        if(transfers.empty())return 0;
        std::vector<int> words{int(transfers.size())};
        for(auto t:transfers)words.insert(words.end(),{int(t.dst),t.src,int(t.bytes)});
        auto found=move_plans.find(words);
        if(found!=move_plans.end())return found->second;
        auto& table=project.lists[move_table];
        if(table.size()+words.size()>200000) {
            // Preserve compilability when a vanilla Scratch list is full.
            for(auto t:transfers)slot_copy(add(frame(),t.dst),t.src<0?Expr(-t.src):add(frame(),t.src),t.bytes,overflow);
            return 0;
        }
        if(table.is_null()){table=Json::array();install_moves();}
        unsigned start=static_cast<unsigned>(table.size()+1);
        for(int word:words)table.push_back(word);
        move_plans.emplace(std::move(words),start);
        return start;
    }
    Transfers phi_moves(const std::string& target,Script& out) {
        if(!current->blocks.count(target))error("unknown branch target");
        Transfers copies,ordered;
        for(const auto& i:current->blocks.at(target)->at("instructions")) {
            if(i.at("op")!="phi")break;
            bool found=false;
            for(const auto& incoming:i.at("incoming")) if(incoming.at("block")==current_block) {
                if(native_op(i)) {
                    int source=native_source(incoming.at("value"),out);
                    const unsigned destination=current->native.at(i.at("id"));
                    if(source!=int(destination))copies.push_back({destination,source,parts(format(i.at("type")))});
                    found=true;break;
                }
                const int source=transfer_source(incoming.at("value"),out);
                const unsigned destination=current->slots.at(i.at("id")).offset;
                if(source!=int(destination))copies.push_back({destination,source,size_of(i.at("type"))});
                found=true;break;
            }
            if(!found)error("phi has no value on edge to '"+target+"'");
        }
        unsigned temporary_bytes=0;
        auto overlaps=[](unsigned a,unsigned an,unsigned b,unsigned bn){return a<b+bn && b<a+an;};
        while(!copies.empty()) {
            auto ready=copies.end();
            for(auto it=copies.begin();it!=copies.end();++it) {
                bool blocked=false;
                for(auto other=copies.begin();other!=copies.end();++other)
                    if(other!=it && other->src>=0 && overlaps(it->dst,it->bytes,unsigned(other->src),other->bytes)){blocked=true;break;}
                if(!blocked){ready=it;break;}
            }
            if(ready!=copies.end()) {
                ordered.push_back(*ready);copies.erase(ready);
            }else {
                // Break only a real dependency cycle. Scratch runtime helpers
                // cannot call guest code, so the outgoing area is free here.
                auto& move=copies.front();unsigned offset=current->outgoing+temporary_bytes;
                ordered.push_back({offset,move.src,move.bytes});
                move.src=int(offset);
                temporary_bytes+=move.bytes;
                current->outgoing_size=std::max(current->outgoing_size,temporary_bytes);
                current->frame_size=align_up(current->outgoing+current->outgoing_size,16);
                if(current->frame_size>options.memory_size)error("phi temporary slots exceed memory capacity");
            }
        }
        return ordered;
    }
    void edge(const std::string& target,Script& out) {
        auto copies=phi_moves(target,out);
        // Short homogeneous local transfers are common loop back edges.
        // Limit the fast path to one width, never a cross product of widths.
        if(copies.size()<=2 && std::all_of(copies.begin(),copies.end(),[&](const Transfer& t){
            return t.src>=0 && t.bytes==copies.front().bytes && t.bytes<=8;
        })) {
            for(auto t:copies)slot_copy(add(frame(),t.dst),add(frame(),unsigned(t.src)),t.bytes,out);
        } else {
            auto plan=plan_for(copies,out);
            if(plan)out.push_back(call(moves,{frame(),plan}));
        }
        out.push_back(set_pc(current->block_ids.at(target)));
    }
    // The default row comes first. Every other row is a destination, a
    // copy plan and the exact little-endian case bytes. No guest slots are
    // needed for switch constants, including integers wider than 53 bits.
    static constexpr const char* cases_table="__scl_cases";
    bool word_cases=false,byte_cases=false;
    bool table_switch(const Json& i,Script& out) {
        const auto& input=i.at("operands")[0];
        const unsigned bytes=size_of(input.at("type"));
        const auto& cases=i.at("cases");
        if(cases.empty()){edge(i.at("default"),out);return true;}
        const auto used=project.lists.contains(cases_table)?project.lists.at(cases_table).size():0;
        const bool word_key=options.integer_mode!=NumericMode::Strict && bytes<=4;
        if(used+2+cases.size()*((word_key?1:bytes)+2)>200000)return false;
        std::vector<unsigned> rows;
        auto target=[&](const std::string& label) {
            Script overflow;
            const auto plan=plan_for(phi_moves(label,overflow),overflow);
            rows.push_back(current->block_ids.at(label));rows.push_back(plan);
            return overflow.empty();
        };
        if(!target(i.at("default")))return false;
        for(const auto& c:cases) {
            if(!target(c.at("target")))return false;
            const auto key=constant_value(c.at("value"));
            if(word_key) {
                unsigned value=0;
                for(auto digit=key.rbegin();digit!=key.rend();++digit)value=value*256+*digit;
                rows.push_back(value);
            } else rows.insert(rows.end(),key.begin(),key.end());
        }
        auto& table=project.lists[cases_table];
        if(table.is_null())table=Json::array();
        for(auto v:rows)table.push_back(v);
        if(word_key) {
            word_cases=true;
            out.push_back(call("__scl_switch_word",{frame(),word(operand_slot(input,out),bytes),used+1,cases.size()}));
        } else {
            byte_cases=true;
            out.push_back(call("__scl_switch",{frame(),operand_slot(input,out),bytes,used+1,cases.size()}));
        }
        return true;
    }
    void install_switch() {
        if(!project.lists.contains(cases_table))return;
        const char *row="__scl_case_row",*left="__scl_case_left",*k="__scl_case_byte";
        auto equal=eq(item(MEMORY,add(arg("key"),var(k))),item(cases_table,add(add(var(row),2),var(k))));
        Script body={
            set(row,add(arg("start"),2)),set(left,arg("count")),
            until(eq(var(left),0),{
                set(k,0),
                until(lor(eq(var(k),arg("bytes")),lnot(equal)),{set(k,add(var(k),1))}),
                iff(eq(var(k),arg("bytes")),{set(left,0)},{
                    set(left,sub(var(left),1)),
                    iff(eq(var(left),0),{set(row,arg("start"))},{set(row,add(var(row),add(arg("bytes"),2)))})
                })
            })
        };
        Script dispatch;
        if(!move_plans.empty()) {
            auto plan=item(cases_table,add(var(row),1));
            dispatch.push_back(iff(gt(plan,0),{call(moves,{frame(),plan})}));
        }
        dispatch.push_back(slot_memory.encode(frame(),item(cases_table,var(row)),4));
        if(byte_cases) {
            extend(body,dispatch);
            project.procedure("__scl_switch",{"frame","key","bytes","start","count"},std::move(body));
        }
        if(word_cases) {
            Script search={set(row,add(arg("start"),2)),set(left,arg("count")),
                until(lor(eq(var(left),0),eq(arg("key"),item(cases_table,add(var(row),2)))),{
                    set(row,add(var(row),3)),set(left,sub(var(left),1))}),
                iff(eq(var(left),0),{set(row,arg("start"))})};
            extend(search,dispatch);
            project.procedure("__scl_switch_word",{"frame","key","start","count"},std::move(search));
        }
    }
    void shuffle(const Json& i,Script& out) {
        const auto& ops=i.at("operands");
        const auto& t=ops[0].at("type");
        const unsigned width=bits_of(t.at("element")),count=t.at("count");
        if(width%8) {store_result(i,operation(i,out),out);return;}
        const unsigned stride=width/8,d=current->slots.at(i.at("id")).offset;
        const int sources[]={transfer_source(ops[0],out),transfer_source(ops[1],out)};
        Transfers copies;
        unsigned dst=d;
        bool clear_padding=false;
        for(const auto& entry:i.at("mask")) {
            const int index=entry.get<int>();
            if(index<0)clear_padding=true;
            else {
                if(unsigned(index)>=2*count)error("shuffle index exceeds source lanes");
                const int base=sources[unsigned(index)/count];
                const int offset=int((unsigned(index)%count)*stride);
                copies.push_back({dst,base<0?base-offset:base+offset,stride});
            }
            dst+=stride;
        }
        if(clear_padding)out.push_back(slot_memory.fill(add(frame(),d),0,size_of(i.at("type"))));
        auto plan=plan_for(copies,out);
        if(plan)out.push_back(call(moves,{frame(),plan}));
    }
    void copy_memory(Expr dst,Expr src,Expr count,Script& out,bool move) {
        (void)move;
        Script body={slot_memory.check_access(dst,count),slot_memory.check_access(src,count)};
        slot_memory.prepare(body,dst,count,true);
        slot_memory.prepare(body,src,count,true);
        body.push_back(slot_memory.copy(dst,src,count));
        out.push_back(iff(gt(count,0),body));
    }
#include "varargs.inc"
#include "exceptions.inc"
    bool intrinsic(const Json& i,const std::string& name,Script& out) {
        const auto& ops=i.at("operands");
        if(varargs_intrinsic(i,name,out))return true;
        if(starts(name,"llvm.invariant.start.")){store_result(i,zeros(size_of(i.at("type"))),out);return true;}
        if(starts(name,"llvm.invariant.end."))return true;
        if(starts(name,"llvm.expect.")){store_result(i,value(ops.at(0),out),out);return true;}
        if(starts(name,"llvm.trap") || starts(name,"llvm.debugtrap")){extend(out,trap(name));return true;}
        if(starts(name,"llvm.stacksave")){store_result(i,from_small(var(SP),size_of(i.at("type"))),out);return true;}
        if(starts(name,"llvm.stackrestore")){
            auto p=small(value(ops.at(0),out),out,"saved stack pointer");
            out.push_back(iff(lor(lt(p,var(SP)),gt(p,frame())),trap("invalid stack restore")));
            out.push_back(set(SP,p));return true;
        }
        if(starts(name,"llvm.memcpy") || starts(name,"llvm.memmove")) {
            auto count=small(value(ops.at(2),out),out,"copy length");Script access;
            auto dst=small(value(ops.at(0),access),access,"destination"),src=small(value(ops.at(1),access),access,"source");
            copy_memory(dst,src,count,access,starts(name,"llvm.memmove"));out.push_back(iff(gt(count,0),access));return true;
        }
        if(starts(name,"llvm.memset")) {
            auto count=small(value(ops.at(2),out),out,"fill length");Script fill;
            auto dst=small(value(ops.at(0),fill),fill,"destination"),byte=save(value(ops.at(1),fill).at(0),fill);
            auto k=temp("fill");
            fill.push_back(iff(lor(lt(dst,data_start),gt(add(dst,sub(count,1)),options.memory_size)),trap("invalid memory fill")));
            slot_memory.prepare(fill,dst,count,true);
            fill.push_back(set(k,0));fill.push_back(repeat(count,{replace(MEMORY,add(dst,var(k)),byte),set(k,add(var(k),1))}));
            out.push_back(iff(gt(count,0),fill));return true;
        }
        if(starts(name,"llvm.masked.load.") || starts(name,"llvm.masked.gather.") || starts(name,"llvm.masked.store.") || starts(name,"llvm.masked.scatter.")) {
            const bool loading=starts(name,"llvm.masked.load.") || starts(name,"llvm.masked.gather.");
            const bool scattered=starts(name,"llvm.masked.gather.") || starts(name,"llvm.masked.scatter.");
            const Json& vector_type=loading?i.at("type"):ops.at(0).at("type");
            const auto& elem=vector_type.at("element");unsigned width=bits_of(elem),count=vector_type.at("count"),size=size_of(elem);
            if(width%8)error("masked memory operations currently require byte-aligned vector element widths");
            const unsigned pointer_index=loading?0:1,mask_index=static_cast<unsigned>(ops.size())-(loading?2:1);
            auto lane=temp("lane");
            Script body,access;
            auto active=lane_bytes(ops[mask_index],var(lane),body).at(0);
            auto values=operand_slot(ops[loading?ops.size()-1:0],out);
            if(loading)slot_copy(runtime_destination,values,size_of(vector_type),out);
            auto offset=mul(var(lane),size);
            auto ptr=lane_bytes(ops[pointer_index],var(lane),access);
            if(!scattered)ptr=accept(numeric.binary("add",pointer_bytes*8,ptr,from_small(offset,pointer_bytes)),access);
            // A disabled lane must never decode or validate its pointer.
            auto address=checked_address(ptr,size,access);
            slot_memory.prepare(access,address,size,!loading);
            if(loading)slot_copy(add(runtime_destination,offset),address,size,access);
            else slot_copy(address,add(values,offset),size,access);
            extend(body,{iff(active,access),set(lane,add(var(lane),1))});
            extend(out,{set(lane,0),repeat(count,body)});
            return true;
        }
        if(starts(name,"llvm.ucmp.") || starts(name,"llvm.scmp.")) {
            // LLVM 22 three-way compares have independently overloaded input
            // and result widths; -1/0/+1 are signed results even for ucmp.
            // This path lives inside the existing cached slot instruction
            // helper and reuses exact byte comparisons, never native numbers.
            if(ops.size()!=2)error("three-way compare intrinsic requires two operands");
            const auto& source=ops.at(0).at("type");
            const auto& other=ops.at(1).at("type");
            const auto& target=i.at("type");
            const bool vector=source.value("kind","")=="vector";
            const auto& input=vector?source.at("element"):source;
            if(input.value("kind","")!="int" || source!=other ||
               (vector?(target.value("kind","")!="vector" || target.value("count",0u)!=source.value("count",0u)):
                       target.value("kind","")!="int"))
                error("three-way compare intrinsic requires matching integer operands and scalar/vector result shape");
            const auto& output=vector?target.at("element"):target;
            if(output.value("kind","")!="int" || bits_of(output)<2)
                error("three-way compare intrinsic result must be an integer of at least 2 bits");
            const unsigned width=bits_of(input),result_width=bits_of(output),lanes=vector?source.at("count").get<unsigned>():1;
            auto lane=temp("lane");
            Script body;
            auto a=lane_bytes(ops[0],var(lane),body),b=lane_bytes(ops[1],var(lane),body);
            const auto less=save(accept(numeric.compare(starts(name,"llvm.scmp.")?"slt":"ult",width,a,b),body).at(0),body);
            const auto greater=save(accept(numeric.compare(starts(name,"llvm.scmp.")?"sgt":"ugt",width,a,b),body).at(0),body);
            Bytes result((result_width+7)/8,mul(less,255));
            result[0]=add(result[0],greater);
            if(result_width%8)result.back()=mod(result.back(),1u<<(result_width%8));
            if(vector) {
                if(result_width%8)out.push_back(slot_memory.fill(runtime_destination,0,size_of(target)));
                write_lane(runtime_destination,var(lane),result_width,result,body);
                body.push_back(set(lane,add(var(lane),1)));
                extend(out,{set(lane,0),repeat(lanes,body)});
            } else {
                extend(out,body);
                store_result(i,result,out);
            }
            return true;
        }
        if(starts(name,"llvm.")) {
            if(!ops.empty() && ops.at(0).at("type").value("kind","")=="vector") {
                const auto& source=ops.at(0).at("type");
                unsigned count=source.at("count"),width=bits_of(source.at("element"));
                const auto& target=i.at("type");
                auto lane=temp("lane");Script body;
                auto first=lane_bytes(ops[0],var(lane),body);
                if(starts(name,"llvm.experimental.cttz.elts.")) {
                    if(ops.size()!=2 || target.value("kind","")!="int")error("unsupported cttz.elts signature");
                    auto index=temp("first_nonzero");
                    auto nonzero=accept(numeric.compare("ne",width,first,zeros((width+7)/8)),body).at(0);
                    body.push_back(iff(nonzero,{set(index,var(lane))}));
                    body.push_back(set(lane,add(var(lane),1)));
                    extend(out,{set(index,count),set(lane,0),
                        until(lor(eq(var(lane),count),lt(var(index),count)),body)});
                    auto poison=value(ops.at(1),out).at(0);
                    out.push_back(iff(land(poison,eq(var(index),count)),trap("cttz.elts zero poison")));
                    store_result(i,from_small(var(index),size_of(target)),out);
                    return true;
                }
                if(starts(name,"llvm.vector.reduce.")) {
                    std::string op=name.substr(std::string("llvm.vector.reduce.").size());op=op.substr(0,op.find('.'));
                    const bool binary=op=="add" || op=="mul" || op=="and" || op=="or" || op=="xor";
                    auto dest=runtime_destination;
                    if(width%8==0) {
                        auto src=operand_slot(ops[0],out);
                        slot_copy(dest,src,width/8,out);
                        auto next=add(src,mul(var(lane),width/8));
                        body.push_back(binary?slot_numeric.binary(op,width,dest,dest,next):
                            slot_numeric.intrinsic(op,width,dest,{dest,next},{width/8,width/8}));
                    } else {
                        auto initial=lane_bytes(ops[0],0,out);
                        write(dest,initial,out);
                        auto prev=read(dest,(width+7)/8);
                        auto result=accept(binary?numeric.binary(op,width,prev,first):
                            numeric.intrinsic(op,width,{prev,first}),body);
                        write(dest,result,body);
                    }
                    body.push_back(set(lane,add(var(lane),1)));
                    extend(out,{set(lane,1),repeat(count-1,body)});
                    return true;
                }
                const bool tuple=target.value("kind","")=="struct";
                const auto& vt=tuple?target.at("fields").at(0):target;
                if(vt.value("kind","")!="vector")error("unsupported vector intrinsic result shape: "+name);
                unsigned result_width=bits_of(vt.at("element"));
                if(tuple || result_width%8)out.push_back(slot_memory.fill(runtime_destination,0,size_of(target)));
                std::vector<Bytes> args{first};
                for(unsigned a=1;a<ops.size();++a)args.push_back(lane_bytes(ops[a],var(lane),body));
                auto result=accept(numeric.intrinsic(name,width,args),body);
                auto dest=runtime_destination;
                if(tuple) {
                    if(result.size()!=(result_width+7)/8+1)error("unsupported vector intrinsic tuple layout");
                    write_lane(add(dest,target.at("offsets")[1]),var(lane),1,{result.back()},body);
                    result.pop_back();
                    dest=add(dest,target.at("offsets")[0]);
                }
                write_lane(dest,var(lane),result_width,result,body);
                body.push_back(set(lane,add(var(lane),1)));
                extend(out,{set(lane,0),repeat(count,body)});
                return true;
            }
            std::vector<Bytes> args;for(const auto& a:ops)args.push_back(value(a,out));
            unsigned bits=ops.empty()?bits_of(i.at("type")):bits_of(ops.at(0).at("type"));
            auto result=accept(numeric.intrinsic(name,bits,args),out);
            if(i.at("type").value("kind","")=="struct" && i.at("type").at("fields").size()==2 && result.size()==size_of(i.at("type").at("fields").at(0))+1) {
                Bytes padded=zeros(size_of(i.at("type")));auto n=size_of(i.at("type").at("fields").at(0));
                std::copy(result.begin(),result.begin()+n,padded.begin());padded[i.at("type").at("offsets").at(1).get<unsigned>()]=result.back();result=std::move(padded);
            }
            store_result(i,result,out);return true;
        }
        return false;
    }
    void invoke(const Json& i,Script& out) {
        if(i.contains("asm")) {if(building_runtime || i.at("asm").at("template").get<std::string>().find_first_not_of(" \t\r\n")==std::string::npos)assembly(i,out);else share_instruction(i,out);return;}
        const auto& callee=i.at("callee");const auto& args=i.at("operands");
        std::string name=callee.value("kind","")=="symbol"?callee.value("name",""):"";
        if(exception_call(i,name,out))return;
        // Hints have no runtime effect. In particular prefetch must not
        // dereference or even validate an inaccessible guest address.
        if(starts(name,"llvm.lifetime.") || starts(name,"llvm.dbg.") ||
           starts(name,"llvm.assume") || starts(name,"llvm.prefetch."))return;
        if(invariant_group_pointer(name)) {
            slot_copy(address_of(i.at("id")),operand_slot(args[0],out),size_of(i.at("type")),out);
            return;
        }
        if(!building_runtime && starts(name,"llvm.")) {
            if(starts(name,"llvm.invariant.start.")){store_result(i,zeros(size_of(i.at("type"))),out);return;}
            if(starts(name,"llvm.invariant.end."))return;
            if(starts(name,"llvm.trap") || starts(name,"llvm.debugtrap")){extend(out,trap(name));return;}
            if(starts(name,"llvm.memcpy") || starts(name,"llvm.memmove")) {
                auto d=operand_slot(args.at(0),out),s=operand_slot(args.at(1),out),n=operand_slot(args.at(2),out);
                out.push_back(starts(name,"llvm.memmove")?slot_memory.memmove_slot(d,s,n,size_of(args.at(2).at("type"))):slot_memory.memcpy_slot(d,s,n,size_of(args.at(2).at("type"))));return;
            }
            if(starts(name,"llvm.memset")) {
                auto p=operand_slot(args.at(0),out),byte=operand_slot(args.at(1),out),n=operand_slot(args.at(2),out);
                out.push_back(slot_memory.memset_slot(p,item(MEMORY,byte),n,size_of(args.at(2).at("type"))));return;
            }
            if(starts(name,"llvm.expect.")) {slot_copy(address_of(i.at("id")),operand_slot(args.at(0),out),size_of(i.at("type")),out);return;}
            if(varargs_intrinsic(i,name,out))return;
            if(starts(name,"llvm.stackrestore")) {out.push_back(slot_memory.stack_restore(operand_slot(args.at(0),out),frame()));return;}
            if(starts(name,"llvm.stacksave")) {out.push_back(slot_memory.encode(address_of(i.at("id")),var(SP)));return;}
            static const std::vector<std::string> numeric_prefixes={"llvm.ctlz.","llvm.cttz.","llvm.ctpop.","llvm.bswap.","llvm.bitreverse.","llvm.fshl.","llvm.fshr.","llvm.abs.","llvm.smin.","llvm.smax.","llvm.umin.","llvm.umax.","llvm.uadd.","llvm.sadd.","llvm.usub.","llvm.ssub.","llvm.umul.","llvm.smul.","llvm.ushl.sat.","llvm.sshl.sat."};
            if(!args.empty() && args.at(0).at("type").value("kind","")!="vector" &&
               std::any_of(numeric_prefixes.begin(),numeric_prefixes.end(),[&](const auto& prefix){return starts(name,prefix);})) {
                std::vector<Expr> slots;std::vector<unsigned> lengths;
                for(const auto& a:args){slots.push_back(operand_slot(a,out));lengths.push_back(size_of(a.at("type")));}
                auto destination=address_of(i.at("id"));unsigned bits=bits_of(args.at(0).at("type"));
                out.push_back(slot_numeric.intrinsic(name,bits,destination,slots,lengths));
                if(i.at("type").value("kind","")=="struct") {
                    const unsigned bytes=(bits+7)/8,flag=i.at("type").at("offsets").at(1);
                    if(flag!=bytes){slot_copy(add(destination,flag),add(destination,bytes),1,out);out.push_back(slot_memory.fill(add(destination,bytes),0,flag-bytes));}
                    if(size_of(i.at("type"))>flag+1)out.push_back(slot_memory.fill(add(destination,flag+1),0,size_of(i.at("type"))-flag-1));
                }
                return;
            }
            share_instruction(i,out);return;
        }
        if(!name.empty() && intrinsic(i,name,out))return;
        if(i.value("vararg",false) && i.value("tail_kind","")=="musttail")error("musttail forwarding of variadic arguments is not implemented yet");
        if(i.value("tail_kind","")=="musttail") {
            uses_tail=true;
            auto target=slot_memory.decode(operand_slot(callee,out),out,"tail-call target");
            std::vector<Expr> sources;unsigned pack_size=0;
            for(const auto& a:args){sources.push_back(operand_slot(a,out));pack_size+=size_of(a.at("type"));}
            unsigned copy_offset=align_up(pack_size,16),arg_offset=0;
            for(unsigned index=0;index<args.size();++index) {
                const auto attrs=i.value("arg_attrs",Json::array());
                if(index<attrs.size() && attrs[index].contains("byval")) {
                    const auto& t=attrs[index].at("byval");unsigned n=t.value("alloc_size",size_of(t));
                    copy_offset=align_up(copy_offset,attrs[index].value("align",t.value("align",1u)));
                    auto src=slot_memory.decode(sources[index],out);out.push_back(slot_memory.check_access(src,n));
                    copy_memory(tail_args+copy_offset,src,n,out,false);
                    out.push_back(slot_memory.encode(tail_args+arg_offset,tail_args+copy_offset));copy_offset+=n;
                }else {
                    slot_copy(tail_args+arg_offset,sources[index],size_of(args[index].at("type")),out);
                }
                arg_offset+=size_of(args[index].at("type"));
            }
            out.push_back(set("__scl_tail_id",target));out.push_back(set_pc(0));return;
        }
        const bool direct=!name.empty() && functions.count(name);
        if(direct) {
            const auto& fn=functions.at(name);
            if(args.size()<fn.source->at("args").size() || (!fn.source->value("vararg",false) && args.size()!=fn.source->at("args").size()))error("call signature argument count mismatch");
        }
        unsigned plan=0;
        if(i.value("vararg",false)) {
            write_varargs_call(i,add(frame(),current->outgoing),out);
        } else {
            Transfers copies;
            unsigned offset=current->outgoing;
            for(const auto& operand:args) {
                unsigned bytes=size_of(operand.at("type"));
                if(numeric_call(i) && pass_value(operand.at("type")))
                    copies.push_back({offset,native_source(operand,out),parts(format(operand.at("type")))});
                else copies.push_back({offset,transfer_source(operand,out),bytes});
                offset+=bytes;
            }
            plan=plan_for(copies,out);
        }
        unsigned result=size_of(i.at("type"))?current->slots.at(i.at("id")).offset:current->outgoing;
        if(numeric_call(i) && pass_value(i.at("type")))result=current->native.at(i.at("id"));
        if(direct)out.push_back(call(functions.at(name).entry,{frame(),current->outgoing,result,plan}));
        else {
            uses_indirect=true;
            out.push_back(call("__scl_indirect",{frame(),operand_slot(callee,out),current->outgoing,result,plan}));
        }
    }
    void assembly(const Json& i,Script& out) {
        std::vector<Json> types;std::vector<Bytes> operands;
        for(const auto& operand:i.at("operands")){types.push_back(operand.at("type"));operands.push_back(value(operand,out));}
        auto result=emit_assembly(i.at("asm"),i.at("type"),types,operands,project);
        extend(out,result.code);store_result(i,result.bytes,out);
    }
    // The SSA result holds the pre-update value throughout. Each branch
    // writes the guest object once, even when usub_cond leaves it unchanged.
    void bounded_atomic(const Json& i,LLVMAtomicRMWBinOp op,Script& out) {
        const auto& operands=i.at("operands");
        const auto& type=i.at("type");
        const unsigned bytes=size_of(type),bits=bits_of(type);
        auto address=slot_memory.decode(operand_slot(operands[0],out),out);
        out.push_back(slot_memory.check_access(address,bytes));
        slot_memory.prepare(out,address,bytes);
        auto old=address_of(i.at("id")),limit=operand_slot(operands[1],out);
        slot_copy(old,address,bytes,out);
        auto flag=add(frame(),current->outgoing);
        auto constant=[&](unsigned value) {
            return operand_slot({{"kind","bytes"},{"type",type},{"bytes",literal(value,bytes)}},out);
        };
        const bool inc=op==LLVMAtomicRMWBinOpUIncWrap,dec=op==LLVMAtomicRMWBinOpUDecWrap;
        // All four operations can use the same unsigned comparison helper.
        out.push_back(slot_numeric.compare("ult",bits,flag,dec?limit:old,dec?old:limit));
        Expr fallback=item(MEMORY,flag);
        if(inc)fallback=lnot(fallback);
        if(dec) {
            auto zero=add(flag,1);
            out.push_back(slot_numeric.compare("eq",bits,zero,old,constant(0)));
            fallback=lor(fallback,item(MEMORY,zero));
        }
        auto alternate=dec ? slot_memory.copy(address,limit,bytes) :
            op==LLVMAtomicRMWBinOpUSubCond ? slot_memory.copy(address,old,bytes) :
            slot_memory.fill(address,0,bytes);
        auto update=slot_numeric.binary(inc?"add":"sub",bits,address,old,inc || dec?constant(1):limit);
        out.push_back(iff(fallback,{alternate},{update}));
    }
    #include "float_slots.inc"
#include "native_values.inc"
    void instruction(const Json& i,Script& out) {
        const std::string op=i.at("op");const auto& ops=i.at("operands");
        if(op=="phi" || op=="fence")return;
        if(!building_runtime && native_op(i)){emit_native(i,out);return;}
        if(op=="invoke"){invoke(i,out);invoke_edges(i,out);return;}
        if(op=="landingpad"){landing_pad(i,out);return;}
        if(op=="resume"){
            auto object=slot_memory.decode(operand_slot(ops.at(0),out),out,"resumed exception");
            out.push_back(set(pending,object));out.push_back(set_pc(0));return;
        }
        if(op=="int.to.fp" || op=="fp.to.int"){float_conversion(i,out);return;}
        static const std::set<std::string> binary={"add","sub","mul","udiv","sdiv","urem","srem","and","or","xor","shl","lshr","ashr"};
        // Shared procedures receive slot addresses. Each SSA result has its own
        // storage, so a lane can be written without clobbering future inputs.
        if(building_runtime && (op=="gep" || op=="getelementptr") && i.at("type").value("kind","")=="vector") {
            if(!scaled_vector_gep(i,out))vector_operation(i,out);
            return;
        }
        if(building_runtime && (op=="extractelement" || op=="insertelement")) {
            const bool insert=op=="insertelement";
            const auto& vt=ops[0].at("type");
            const unsigned count=vt.at("count"),width=bits_of(vt.at("element"));
            auto src=operand_slot(ops[0],out);
            auto index=vector_index(value(ops[insert?2:1],out),count,out);
            Script valid;
            if(insert)slot_copy(runtime_destination,src,size_of(vt),valid);
            auto vector=insert?runtime_destination:src;
            auto scalar=insert?operand_slot(ops[1],out):runtime_destination;
            if(width%8==0) {
                auto element_address=add(vector,mul(index,width/8));
                slot_copy(insert?element_address:scalar,insert?scalar:element_address,width/8,valid);
            } else {
                if(!insert)valid.push_back(slot_memory.fill(scalar,0,size_of(i.at("type"))));
                packed_element(insert,vector,scalar,index,width,valid);
            }
            out.push_back(iff(lt(index,count),valid,
                {slot_memory.fill(runtime_destination,0,size_of(i.at("type")))}));
            return;
        }
        if(building_runtime && binary.count(op) && ops[0].at("type").value("kind","")=="vector") {
            const auto& vt=ops[0].at("type");
            const unsigned count=vt.at("count"),width=bits_of(vt.at("element"));
            if(width%8==0) {
                auto offset=temp("lane");
                auto src=operand_slot(ops[0],out),rhs=operand_slot(ops[1],out);
                out.push_back(set(offset,0));
                out.push_back(repeat(count,{
                    slot_numeric.binary(op,width,add(runtime_destination,var(offset)),
                                        add(src,var(offset)),add(rhs,var(offset))),
                    set(offset,add(var(offset),width/8))
                }));
                return;
            }
        }
        if(building_runtime && op=="select" && ops[0].at("type").value("kind","")=="int") {
            // The inputs are already canonical SSA slots. Copy only the chosen
            // range, using the existing memory loop for large values.
            const unsigned bytes=size_of(i.at("type"));
            out.push_back(iff(eq(item(MEMORY,operand_slot(ops[0],out)),1),
                {slot_memory.copy(runtime_destination,operand_slot(ops[1],out),bytes)},
                {slot_memory.copy(runtime_destination,operand_slot(ops[2],out),bytes)}));
            return;
        }
        static const std::set<std::string> casts={"trunc","zext","sext","ptrtoint","inttoptr"};
        if(building_runtime && (binary.count(op) || op=="select" || op=="icmp" || casts.count(op)) &&
           ops[0].at("type").value("kind","")=="vector") {
            vector_operation(i,out);return;
        }
        if(!building_runtime) {
            const auto& type=i.at("type");
            const bool scalar=!ops.empty() && ops.at(0).at("type").value("kind","")!="vector";
            static const std::set<std::string> foldable={"gep","getelementptr","add","sub","mul","udiv","sdiv","urem","srem","and","or","xor","shl","lshr","ashr","icmp","trunc","zext","sext","ptrtoint","ptrtoaddr","inttoptr","bitcast","freeze","select","extractvalue","insertvalue","extractelement","insertelement","shufflevector"};
            if(foldable.count(op) && !contains_ssa_reference(i)) {
                Json constant=i;constant["kind"]="constexpr";
                slot_copy(address_of(i.at("id")),operand_slot(constant,out),size_of(type),out);return;
            }
            if((op=="gep" || op=="getelementptr") && type.value("kind","")!="vector"){scalar_gep(i,out);return;}
            if(op=="alloca"){allocate(i,out);return;}
            if(op=="shufflevector"){shuffle(i,out);return;}
            if(op=="insertvalue") {
                auto d=address_of(i.at("id"));
                slot_copy(d,operand_slot(ops[0],out),size_of(type),out);
                slot_copy(add(d,aggregate_offset(type,i.at("indices"))),operand_slot(ops[1],out),size_of(ops[1].at("type")),out);
                return;
            }
            if(op=="load") {
                out.push_back(slot_memory.load(address_of(i.at("id")),operand_slot(ops.at(0),out),size_of(type),
                    type.value("kind","")=="int" || type.value("kind","")=="vector"?bits_of(type):0));return;
            }
            if(op=="store") {
                const auto& t=ops.at(0).at("type");
                if(ops.at(0).value("kind","")!="ref") {
                    const auto bytes=constant_value(ops.at(0));
                    if(!bytes.empty() && std::all_of(bytes.begin(),bytes.end(),[&](unsigned b){return b==bytes.front();})) {
                        out.push_back(slot_memory.memset(operand_slot(ops.at(1),out),bytes.front(),size_of(t)));return;
                    }
                }
                out.push_back(slot_memory.store(operand_slot(ops.at(1),out),operand_slot(ops.at(0),out),size_of(t),
                    t.value("kind","")=="int" || t.value("kind","")=="vector"?bits_of(t):0));return;
            }
            if(binary.count(op) && scalar) {
                auto equals_constant=[&](const Json& v,unsigned expected) {
                    if(v.value("kind","")=="ref")return false;
                    const auto bytes=constant_value(v);
                    return !bytes.empty() && bytes[0]==expected && std::all_of(bytes.begin()+1,bytes.end(),[](unsigned b){return b==0;});
                };
                const bool right_zero=equals_constant(ops[1],0),right_one=equals_constant(ops[1],1);
                if((right_zero && (op=="add" || op=="sub" || op=="or" || op=="xor" || op=="shl" || op=="lshr" || op=="ashr")) || (right_one && op=="mul")) {
                    slot_copy(address_of(i.at("id")),operand_slot(ops[0],out),size_of(type),out);return;
                }
                if((equals_constant(ops[0],0) && (op=="add" || op=="or" || op=="xor")) || (equals_constant(ops[0],1) && op=="mul")) {
                    slot_copy(address_of(i.at("id")),operand_slot(ops[1],out),size_of(type),out);return;
                }
                if(op=="mul" && (right_zero || equals_constant(ops[0],0))) {out.push_back(slot_memory.fill(address_of(i.at("id")),0,size_of(type)));return;}
                if((op=="shl" || op=="lshr" || op=="ashr") && ops[1].value("kind","")!="ref") {
                    const auto bytes=constant_value(ops[1]);unsigned amount=0,bits=bits_of(type);
                    for(auto it=bytes.rbegin();it!=bytes.rend();++it)amount=static_cast<unsigned>(std::min<uint64_t>(bits,uint64_t(amount)*256+*it));
                    out.push_back(slot_numeric.shift_constant(op,bits,amount,address_of(i.at("id")),operand_slot(ops[0],out)));return;
                }
                if(op=="mul")for(unsigned side=0;side<2;++side)if(ops[side].value("kind","")!="ref") {
                    const auto bytes=constant_value(ops[side]);unsigned shift=0,ones=0;
                    for(unsigned n=0;n<bytes.size();++n)for(unsigned bit=0;bit<8;++bit)if(bytes[n]&(1u<<bit)){++ones;shift=n*8+bit;}
                    if(ones==1){out.push_back(slot_numeric.shift_constant("shl",bits_of(type),shift,address_of(i.at("id")),operand_slot(ops[1-side],out)));return;}
                }
                out.push_back(slot_numeric.binary(op,bits_of(type),address_of(i.at("id")),operand_slot(ops.at(0),out),operand_slot(ops.at(1),out)));return;
            }
            if(op=="icmp" && scalar) {
                out.push_back(slot_numeric.compare(i.at("predicate"),bits_of(ops.at(0).at("type")),address_of(i.at("id")),operand_slot(ops.at(0),out),operand_slot(ops.at(1),out)));return;
            }
            if(casts.count(op) && scalar) {
                const auto from=bits_of(ops.at(0).at("type")),to=bits_of(type);
                if(from==to)slot_copy(address_of(i.at("id")),operand_slot(ops.at(0),out),size_of(type),out);
                else out.push_back(slot_numeric.cast(op,from,to,address_of(i.at("id")),operand_slot(ops.at(0),out)));
                return;
            }
            if(op=="ptrtoaddr") {
                // LLVM verifies the index width. Narrow vectors need the low
                // bytes of each pointer, not a prefix of the whole vector.
                const auto& source=ops[0].at("type");
                auto dst=address_of(i.at("id")),src=operand_slot(ops[0],out);
                if(scalar && bits_of(type)%8)
                    out.push_back(slot_numeric.cast("trunc",bits_of(source),bits_of(type),dst,src));
                else if(scalar || bits_of(source)==bits_of(type))slot_copy(dst,src,size_of(type),out);
                else {
                    const auto stride=size_of(source.at("element")),width=bits_of(type.at("element"));
                    auto lane=temp("lane");
                    auto pointer=add(src,mul(var(lane),stride));
                    Script body;
                    if(width%8) {
                        out.push_back(slot_memory.fill(dst,0,size_of(type)));
                        write_lane(dst,var(lane),width,read(pointer,(width+7)/8),body);
                    } else body.push_back(slot_memory.copy(add(dst,mul(var(lane),width/8)),pointer,width/8));
                    body.push_back(set(lane,add(var(lane),1)));
                    extend(out,{set(lane,0),repeat(type.at("count"),body)});
                }
                return;
            }
            if(op=="bitcast" || op=="freeze") {
                slot_copy(address_of(i.at("id")),operand_slot(ops.at(0),out),size_of(type),out);return;
            }
            if(op=="extractvalue") {
                auto source=operand_slot(ops.at(0),out);
                auto offset=aggregate_offset(ops.at(0).at("type"),i.at("indices"));
                if(offset)source=add(source,offset);
                auto dest=address_of(i.at("id"));
                if(bits_of(type)%8)out.push_back(slot_numeric.cast("trunc",size_of(type)*8,bits_of(type),dest,source));
                else slot_copy(dest,source,size_of(type),out);
                return;
            }
            if(op=="va_arg"){varargs_argument(i,out);return;}
            if(op!="atomicrmw" && op!="cmpxchg" && op!="br" && op!="switch" && op!="indirectbr" && op!="call" && op!="ret" && op!="unreachable") {
                share_instruction(i,out);return;
            }
        }
        if(op=="br") {
            const auto& targets=i.at("targets");
            if(targets.size()==1)edge(targets[0],out);
            else {
                auto condition=operand_slot(ops.at(0),out);
                Script yes,no;edge(targets[0],yes);edge(targets[1],no);
                // Branch arguments are addresses, never eagerly loaded
                // values. Only the chosen edge executes its ordered phi moves.
                out.push_back(iff(item(MEMORY,condition),std::move(yes),std::move(no)));
            }
            return;
        }
        if(op=="indirectbr") {
            auto address=small(value(ops.at(0),out),out,"block address");Script chain=trap("invalid indirect branch target");
            const auto& targets=i.at("targets");
            for(auto target=targets.rbegin();target!=targets.rend();++target) {
                Script path;edge(target->get<std::string>(),path);
                const auto key=std::make_pair(current->name,target->get<std::string>());
                chain={iff(eq(address,block_addresses.at(key)),std::move(path),std::move(chain))};
            }
            extend(out,chain);return;
        }
        if(op=="switch") {
            if(table_switch(i,out))return;
            // Only needed when the project exceeds a vanilla list's capacity.
            auto c=operand_slot(ops.at(0),out);Script chain;edge(i.at("default"),chain);
            auto temporary=add(frame(),current->outgoing);
            const auto& cases=i.at("cases");
            for(auto it=cases.rbegin();it!=cases.rend();++it) {
                Script path,compare;auto b=operand_slot(it->at("value"),compare);
                compare.push_back(slot_numeric.compare("eq",bits_of(ops.at(0).at("type")),temporary,c,b));
                edge(it->at("target"),path);compare.push_back(iff(item(MEMORY,temporary),path,chain));chain=std::move(compare);
            }
            extend(out,chain);return;
        }
        if(op=="ret") {
            if(!ops.empty()) {
                const auto& t=ops[0].at("type");
                if(direct_abi.count(current->name) && pass_value(t))
                    slot_copy(arg("result"),native_slot(ops[0],out),parts(format(t)),out);
                else slot_copy(arg("result"),operand_slot(ops[0],out),size_of(t),out);
            }
            out.push_back(set_pc(0));return;
        }
        if(op=="unreachable") {extend(out,trap("reached unreachable"));return;}
        if(op=="call") {invoke(i,out);return;}
        if(op=="load") {auto p=checked_address(value(ops.at(0),out),size_of(i.at("type")),out);store_result(i,read(p,size_of(i.at("type"))),out);return;}
        if(op=="store") {auto b=snapshot(value(ops.at(0),out),out);auto p=checked_address(value(ops.at(1),out),static_cast<unsigned>(b.size()),out);write(p,b,out);return;}
        if(op=="atomicrmw" || op=="cmpxchg") {
            const auto operation=op=="atomicrmw"?i.at("operation").get<LLVMAtomicRMWBinOp>():LLVMAtomicRMWBinOpXchg;
            if(operation==LLVMAtomicRMWBinOpUIncWrap || operation==LLVMAtomicRMWBinOpUDecWrap ||
               operation==LLVMAtomicRMWBinOpUSubCond || operation==LLVMAtomicRMWBinOpUSubSat) {
                bounded_atomic(i,operation,out);return;
            }
            auto operand=snapshot(value(ops.at(1),out),out);auto p=checked_address(value(ops.at(0),out),static_cast<unsigned>(operand.size()),out);
            slot_memory.prepare(out,p,operand.size());
            auto old=snapshot(read(p,static_cast<unsigned>(operand.size())),out);
            if(op=="cmpxchg") {
                auto replacement=snapshot(value(ops.at(2),out),out);auto same=accept(numeric.compare("eq",bits_of(ops.at(1).at("type")),old,operand),out);
                Script yes;write(p,replacement,yes);out.push_back(iff(same.at(0),yes));Bytes result=zeros(size_of(i.at("type")));
                std::copy(old.begin(),old.end(),result.begin());result[i.at("type").at("offsets").at(1).get<unsigned>()]=same.at(0);store_result(i,result,out);
            } else {
                Bytes result;
                const unsigned bits=bits_of(i.at("type"));
                if(operation==LLVMAtomicRMWBinOpXchg)result=operand;
                else if(operation==LLVMAtomicRMWBinOpAdd)result=accept(numeric.binary("add",bits,old,operand),out);
                else if(operation==LLVMAtomicRMWBinOpSub)result=accept(numeric.binary("sub",bits,old,operand),out);
                else if(operation==LLVMAtomicRMWBinOpAnd || operation==LLVMAtomicRMWBinOpNand) {
                    result=accept(numeric.binary("and",bits,old,operand),out);
                    if(operation==LLVMAtomicRMWBinOpNand)
                        result=accept(numeric.binary("xor",bits,result,Bytes(result.size(),Expr(255))),out);
                }
                else if(operation==LLVMAtomicRMWBinOpOr || operation==LLVMAtomicRMWBinOpXor)
                    result=accept(numeric.binary(operation==LLVMAtomicRMWBinOpOr?"or":"xor",bits,old,operand),out);
                else if(operation>=LLVMAtomicRMWBinOpMax && operation<=LLVMAtomicRMWBinOpUMin) {
                    const auto name=operation==LLVMAtomicRMWBinOpMax?"smax":operation==LLVMAtomicRMWBinOpMin?"smin":
                                    operation==LLVMAtomicRMWBinOpUMax?"umax":"umin";
                    result=accept(numeric.intrinsic(name,bits,{old,operand}),out);
                } else error("unsupported atomicrmw operation");
                write(p,result,out);store_result(i,old,out);
            }
            return;
        }
        store_result(i,operation(i,out),out);
    }
    Script block_tree(const std::vector<Script>& bodies,unsigned first,unsigned last,Expr pc) {
        if(first==last)return bodies[first-1];
        unsigned mid=(first+last)/2;
        return {iff(lt(pc,mid+1),block_tree(bodies,first,mid,pc),block_tree(bodies,mid+1,last,pc))};
    }
    Script dispatch_tree(const std::vector<Function*>& fns,unsigned first,unsigned last) {
        if(first==last) return {iff(eq(arg("id"),fns[first]->address),{call(fns[first]->entry,{0,arg("args"),arg("result"),0})},trap("invalid function pointer"))};
        unsigned mid=(first+last)/2;
        return {iff(lt(arg("id"),fns[mid]->address+1),dispatch_tree(fns,first,mid),dispatch_tree(fns,mid+1,last))};
    }
    Script tail_tree(const std::vector<Function*>& fns,unsigned first,unsigned last) {
        if(first==last) {
            auto* f=fns[first];
            Script body={set("__scl_tail_id",0),slot_memory.frame_enter(f->frame_size),call(f->body,{var(SP),tail_args,arg("result")}),slot_memory.frame_leave(f->frame_size)};
            return {iff(eq(arg("id"),f->address),body,trap("invalid tail-call target"))};
        }
        unsigned mid=(first+last)/2;
        return {iff(lt(arg("id"),fns[mid]->address+1),tail_tree(fns,first,mid),tail_tree(fns,mid+1,last))};
    }
    void layout() {
        unsigned code=16,index=0;
        for(const auto& f:module.at("functions")) {
            if(f.value("vararg",false))variadic_header(f);
            Function fn;fn.source=&f;fn.name=f.at("name");fn.entry="__scl_fn_"+std::to_string(index);fn.body="__scl_body_"+std::to_string(index++);
            code=align_up(code,std::max(16u,f.value("align",0u)));fn.address=code;symbols[fn.name]=code;code+=16;
            unsigned slot=4,argoff=0;
            for(const auto& a:f.at("args")) {
                const auto& t=a.at("type");slot=align_up(slot,t.value("align",1u));fn.slots[a.at("id")]={slot,t};slot+=size_of(t);fn.arg_offsets.push_back(argoff);argoff+=size_of(t);
                if(slot>options.memory_size || argoff>options.memory_size)throw Error("function parameters exceed memory capacity: "+fn.name);
                const auto& attrs=a.at("attrs");if(attrs.contains("inalloca") || attrs.contains("preallocated"))error("inalloca/preallocated are not yet lowered");
            }
            unsigned blockid=1;
            for(const auto& b:f.at("blocks")) {
                fn.block_ids[b.at("id")]=blockid++;fn.blocks[b.at("id")]=&b;
                for(const auto& i:b.at("instructions")) {
                    const auto& t=i.at("type");if(size_of(t)){slot=align_up(slot,t.value("align",1u));fn.slots[i.at("id")]={slot,t};slot+=size_of(t);}
                    if(slot>options.memory_size)throw Error("SSA frame exceeds memory capacity: "+fn.name);
                    if(i.at("op")=="call" || i.at("op")=="invoke") {
                        unsigned n=0;for(const auto& a:i.at("operands")){n+=size_of(a.at("type"));if(n>options.memory_size)throw Error("call arguments exceed memory capacity");}
                        if(i.value("vararg",false) && !i.contains("asm"))n=varargs_layout(i).size;
                        fn.outgoing_size=std::max(fn.outgoing_size,n);
                        if(i.value("tail_kind","")=="musttail") {
                            unsigned total=align_up(n,16);
                            for(const auto& attrs:i.value("arg_attrs",Json::array())) if(attrs.contains("byval")) {
                                const auto& byval_type=attrs.at("byval");total=align_up(total,attrs.value("align",byval_type.value("align",1u)));total+=byval_type.value("alloc_size",size_of(byval_type));
                            }
                            tail_size=std::max(tail_size,total);
                        }
                    }
                }
            }
            numeric_function=fn.name;
            analyze_values(fn,slot);
            std::map<std::string,std::pair<std::string,unsigned>> views;
            for(const auto& block:f.at("blocks"))for(const auto& inst:block.at("instructions")) {
                const auto& operands=inst.at("operands");if(operands.empty() || operands[0].value("kind","")!="ref")continue;
                const std::string op=inst.at("op");const auto& type=inst.at("type");const auto& source=operands[0].at("type");
                const bool identity=op=="bitcast" || op=="ptrtoint" || op=="inttoptr" || op=="freeze" ||
                    ((op=="call" || op=="invoke") && inst.contains("callee") &&
                     invariant_group_pointer(inst.at("callee").value("name","")));
                if(native_op(inst))continue;
                if((identity && bits_of(type)==bits_of(source) && size_of(type)==size_of(source)) ||
                   (op=="ptrtoaddr" && ((source.at("kind")=="pointer" && bits_of(type)%8==0) || bits_of(type)==bits_of(source))))
                    views[inst.at("id")]={operands[0].at("id"),0};
                else if(op=="extractvalue" && bits_of(type)%8==0)
                    views[inst.at("id")]={operands[0].at("id"),aggregate_offset(source,inst.at("indices"))};
                else if((op=="gep" || op=="getelementptr") && size_of(type)==size_of(source) &&
                    std::all_of(inst.at("gep").begin(),inst.at("gep").end(),[](const Json& step) {
                        if(step.contains("offset"))return step.at("offset")==0;
                        if(step.at("stride")==0)return true;
                        const auto& index=step.at("index");
                        return index.value("kind","")=="bytes" && std::all_of(index.at("bytes").begin(),index.at("bytes").end(),[](const Json& byte){return byte==0;});
                    }))views[inst.at("id")]={operands[0].at("id"),0};
            }
            std::set<std::string> resolving;
            for(const auto& block:f.at("blocks"))for(const auto& inst:block.at("instructions")) {
                if(inst.at("op")!="phi" || native_op(inst))continue;
                const auto& incoming=inst.at("incoming");if(incoming.empty())continue;
                const auto& first=incoming[0].at("value");if(first.value("kind","")!="ref")continue;
                const std::string source=first.at("id"),destination=inst.at("id");
                if(!std::all_of(incoming.begin(),incoming.end(),[&](const Json& edge){return edge.at("value").value("kind","")=="ref" && edge.at("value").at("id")==source;}))continue;
                auto cursor=source;std::set<std::string> visited;
                while(cursor!=destination && views.count(cursor) && visited.insert(cursor).second)cursor=views.at(cursor).first;
                if(cursor!=destination)views[destination]={source,0};
            }
            std::function<void(const std::string&)> resolve_view=[&](const std::string& id) {
                auto found=views.find(id);if(found==views.end())return;
                if(!resolving.insert(id).second)throw Error("cyclic SSA slot view");
                const auto source=found->second;resolve_view(source.first);
                fn.slots.at(id).offset=fn.slots.at(source.first).offset+source.second;
                views.erase(id);resolving.erase(id);
            };
            while(!views.empty())resolve_view(views.begin()->first);
            fn.outgoing=align_up(slot,16);fn.frame_size=align_up(fn.outgoing+std::max(16u,fn.outgoing_size),16);
            if(fn.frame_size>=options.memory_size)throw Error("function frame exceeds memory capacity: "+fn.name);
            functions.emplace(fn.name,std::move(fn));
        }
        auto reserve_block=[&](const std::string& function,const std::string& block) {
            const auto key=std::make_pair(function,block);
            if(block_addresses.count(key))return;
            if(!functions.count(function) || !functions.at(function).blocks.count(block))throw Error("unknown blockaddress target: "+function+":"+block);
            code=align_up(code,4);block_addresses[key]=code;code+=4;
        };
        std::function<void(const Json&)> collect_blocks=[&](const Json& node) {
            if(node.is_object()) {
                if(node.value("kind","")=="blockaddress")reserve_block(node.at("function"),node.at("block"));
                for(const auto& field:node.items())collect_blocks(field.value());
            } else if(node.is_array())for(const auto& entry:node)collect_blocks(entry);
        };
        collect_blocks(module);
        for(const auto& function:module.at("functions"))for(const auto& block:function.at("blocks"))for(const auto& instruction:block.at("instructions"))
            if(instruction.at("op")=="indirectbr")for(const auto& target:instruction.at("targets"))reserve_block(function.at("name"),target);
        for(const auto& d:module.at("declarations")) {declarations[d.at("name")]=&d;if(d.value("linkage",0u)==12)symbols[d.at("name")]=0;}
        for(const auto& a:module.at("aliases"))aliases[a.at("name")]=a.at("value");
        data_start=align_up(code,16);unsigned cursor=data_start;
        for(const auto& g:module.at("globals")) {
            const auto name=g.at("name").get<std::string>();
            if(g.at("initializer").is_null() && exception_symbol(name)) {
                cursor=align_up(cursor,pointer_bytes);
                symbols[name]=cursor;
                cursor+=3*pointer_bytes;
                continue;
            }
            if(g.at("initializer").is_null()) {if(g.value("linkage",0u)==12){symbols[name]=0;continue;}throw Error("unresolved global '"+name+"'");}
            if(starts(name,"llvm.global_"))continue;
            const uint64_t global_size=g.at("size").get<uint64_t>();
            if(global_size>options.memory_size)throw Error("global object exceeds memory capacity: "+name);
            cursor=align_up(cursor,g.value("align",1u));symbols[name]=cursor;
            if(uint64_t(cursor)+global_size>options.memory_size)throw Error("static data exceeds memory capacity");
            cursor+=static_cast<unsigned>(global_size);
        }
        const unsigned result_size=functions.count("main")?std::max(32u,size_of(functions.at("main").source->at("return_type"))):32u;
        boot_args=align_up(cursor,16);boot_result=boot_args+64;tail_args=align_up(boot_result+result_size,16);cursor=align_up(tail_args+tail_size,16);
        if(functions.count("main") && !functions.at("main").source->at("args").empty()) {
            const auto& args=functions.at("main").source->at("args");
            if(args.size()!=2 || args[0].at("type").value("kind","")!="int" || bits_of(args[0].at("type"))!=32 || args[1].at("type").value("kind","")!="pointer")
                throw Error("entry adapter supports main() or main(i32, ptr)");
            argv_address=align_up(cursor,args[1].at("type").value("align",pointer_bytes));
            const uint64_t table_size=(static_cast<uint64_t>(options.program_args.size())+2)*pointer_bytes;
            if(table_size>options.memory_size)throw Error("program argument table exceeds memory capacity");
            cursor=argv_address+static_cast<unsigned>(table_size);
            std::vector<std::string> strings={"program"};strings.insert(strings.end(),options.program_args.begin(),options.program_args.end());
            for(const auto& text:strings) {
                if(text.size()+1>options.memory_size || cursor+text.size()+1>options.memory_size)throw Error("program argument strings exceed memory capacity");
                argument_strings.push_back({cursor,text});cursor+=static_cast<unsigned>(text.size()+1);
            }
        }
        heap_start=align_up(cursor,16);
        if(heap_start+256>=options.memory_size)throw Error("static memory and code addresses exceed configured capacity");
    }
    void emit_function(Function& f) {
        numeric_function=f.name;
        current=&f;Script body;
        const auto& blocks=f.source->at("blocks");
        const bool straight=blocks.size()==1 && !blocks[0].at("instructions").empty() &&
                            blocks[0].at("instructions").back().at("op")=="ret";
        if(!straight)body.push_back(set_pc(1));
        unsigned index=0;
        for(const auto& a:f.source->at("args")) {
            const auto& attrs=a.at("attrs");auto source_slot=add(arg("args"),f.arg_offsets[index++]);
            const auto& type=a.at("type");auto destination=address_of(a.at("id"));
            if(attrs.contains("byval")) {
                const auto& t=attrs.at("byval");unsigned n=t.value("alloc_size",size_of(t)),al=attrs.value("align",t.value("align",1u));
                auto source=slot_memory.decode(source_slot,body);body.push_back(slot_memory.check_access(source,n));
                auto dst=save(mul(floor_(scratch::div(sub(var(SP),n),std::max(1u,al))),std::max(1u,al)),body,"byval");
                body.push_back(iff(lt(dst,var(HP)),trap("stack exhausted")));body.push_back(set(SP,dst));
                body.push_back(slot_memory.copy(dst,source,n));body.push_back(slot_memory.encode(destination,dst));
            }else if(direct_abi.count(f.name) && pass_value(type)) {
                slot_copy(add(frame(),f.native.at(a.at("id"))),source_slot,parts(format(type)),body);
            }else if((type.value("kind","")=="int" || type.value("kind","")=="vector") && bits_of(type)%8) {
                body.push_back(slot_numeric.cast("trunc",size_of(type)*8,bits_of(type),destination,source_slot));
            }else {
                slot_copy(destination,source_slot,size_of(type),body);
            }
            bridge(a,body);
        }
        std::vector<Script> bodies;
        unsigned debug_ordinal=0;
        Json debug_instructions=Json::object();
        for(const auto& b:f.source->at("blocks")) {
            current_block=b.at("id");Script code,lanes;
            std::vector<size_t> guards;
            std::string lane;
            unsigned iterations=0;
            for(const auto& i:b.at("instructions")) {
                const std::string op=i.at("op");
                Script& target=lane.empty() || op=="fp.end" ? code : lanes;
                const auto before=target.size();
                try {
                    if(op=="fp.begin") {
                        const unsigned first=i.at("first");
                        iterations=i.at("count").get<unsigned>()-first;
                        lane=temp("fp_lane");
                        auto dest=address_of(i.at("id"));
                        if(!i.at("operands").empty())
                            slot_copy(dest,operand_slot(i.at("operands")[0],code),size_of(i.at("type")),code);
                        else if(bits_of(i.at("type"))%8)
                            code.push_back(slot_memory.fill(dest,0,size_of(i.at("type"))));
                        code.push_back(set(lane,first));
                    } else if(op=="fp.read") {
                        float_lane(false,i.at("operands")[0],address_of(i.at("id")),var(lane),lanes);
                    } else if(op=="fp.end") {
                        const auto& result=i.at("operands")[0];
                        auto src=operand_slot(i.at("operands")[1],lanes);
                        if(result.at("type").at("kind")=="vector")float_lane(true,result,src,var(lane),lanes);
                        else {
                            slot_copy(operand_slot(result,lanes),src,size_of(result.at("type")),lanes);
                            bridge(result,lanes);
                        }
                        lanes.push_back(set(lane,add(var(lane),1)));
                        code.push_back(repeat(iterations,std::move(lanes)));
                        lanes.clear();lane.clear();
                    } else {
                        instruction(i,target);
                        compact_instruction(target,before,op);
                    }
                    if(op!="invoke" && op!="fp.end" && i.value("tail_kind","")!="musttail")
                        bridge(i,target);
                } catch(const Error&) {throw;}
                catch(const std::exception& e) {error("instruction "+i.at("id").get<std::string>()+" ("+op+"): "+e.what());}
                if(options.debug_info) {
                    Json point=i.value("debug",Json::object());
                    point["function"]=f.name;point["instruction"]=i.at("id");
                    point["block"]=current_block;point["ordinal"]=debug_ordinal++;
                    point["op"]=i.at("op");
                    debug_instructions[i.at("id").get<std::string>()]=point;
                    if(before<target.size())target[before]["debug_point"]=std::move(point);
                }
                if(op=="call" && i.value("tail_kind","")=="musttail")break;
                if(op=="call" && can_unwind(i))guards.push_back(code.size());
            }
            // Keep the continuation after a potentially throwing call flat.
            // A pending exception skips the rest of this block and rejoins
            // the ordinary frame epilogue (including dynamic alloca restore).
            if(!guards.empty()) {
                Script guarded(code.begin(),code.begin()+guards.front());
                for(size_t n=0;n<guards.size();++n) {
                    const bool last=n+1==guards.size();
                    auto end=last?code.size():guards[n+1];
                    Script segment(code.begin()+guards[n],code.begin()+end);
                    Script leave;
                    if(last && !straight)leave.push_back(set_pc(0));
                    guarded.push_back(iff(eq(var(pending),0),std::move(segment),std::move(leave)));
                }
                code=std::move(guarded);
            }
            bodies.push_back(outline_script(std::move(code)));
        }
        if(bodies.empty())error("function has no blocks");
        // A single returning block has no successor to dispatch. Keep the
        // body procedure and return site for recursion and debug stepping.
        if(straight)extend(body,bodies.front());
        else {
            unsigned pc_bytes=1;for(size_t count=bodies.size();count>255;count>>=8)++pc_bytes;
            auto pc=read(frame(),pc_bytes);Expr done=eq(pc[0],0),decoded=pc[0];double factor=256;
            for(unsigned n=1;n<pc_bytes;++n){done=land(done,eq(pc[n],0));decoded=add(decoded,mul(pc[n],factor));factor*=256;}
            auto selector=temp("pc");Script iteration={set(selector,decoded)};
            extend(iteration,block_tree(bodies,1,static_cast<unsigned>(bodies.size()),var(selector)));
            body.push_back(until(done,std::move(iteration)));
        }
        body.push_back(set(SP,frame()));
        // A large CFG can also accumulate many small blocks in its dispatcher.
        // Bound those branches and the prologue, not only individual blocks.
        project.procedure(f.body,{"frame","args","result"},outline_script(std::move(body)));
        // Entry generation waits until all callers have registered their
        // plans. Arguments and the return slot are relative to the caller.
        if(options.debug_info) {
            Json slots=Json::object();
            for(const auto& slot:f.slots)slots[slot.first]={{"offset",slot.second.offset},{"type",slot.second.type}};
            project.debug_map["functions"][f.name]={{"entry",f.entry+" %s %s %s %s"},{"body",f.body+" %s %s %s"},
                {"frameSize",f.frame_size},{"address",f.address},{"slots",std::move(slots)},
                {"source",f.source->value("debug",Json::object())},
                {"variables",f.source->value("debug_variables",Json::array())},{"instructions",std::move(debug_instructions)}};
        }
        current=nullptr;
    }
public:
    Compiler(const Json& m,BackendOptions o):module(m),options(o),slot_memory(project,m.at("pointer_bytes")),slot_numeric(project),pointer_bytes(m.at("pointer_bytes")){}
    Project run() {
        if(!module.value("little_endian",false))throw Error("only little-endian memory is supported");
        if(options.memory_size<1024 || options.memory_size>200000)throw Error("--memory must be between 1024 and 200000 bytes for vanilla Scratch");
        if(pointer_bytes>16 || pointer_bytes<3)throw Error("unsupported pointer representation width");
        analyze_abi();
        layout();slot_memory.set_bounds(data_start,options.memory_size);if(!functions.count("main"))throw Error("entry function 'main' is not defined");
        if(options.debug_info) {
            project.debug_map={{"schemaVersion",1},{"memoryList",MEMORY},{"pointerBytes",pointer_bytes},
                {"memorySize",options.memory_size},{"functions",Json::object()},{"globals",Json::object()}};
            for(const auto& global:module.at("globals")) {
                const std::string name=global.at("name");
                if(symbols.count(name))project.debug_map["globals"][name]={{"address",symbols.at(name)},
                    {"type",global.value("type",Json::object())},{"size",global.value("size",0u)}};
            }
        }
        analyze_exceptions();
        if(has_eh)exception_types();
        if(slot_memory.tagged)install_tags();
        for(auto& f:functions)emit_function(f.second);
        install_exception_matcher();
        install_switch();
        for(const auto& pair:functions) {
            const auto& f=pair.second;
            auto result=add(arg("caller"),arg("result"));
            Script entry;
            if(!move_plans.empty())entry.push_back(iff(gt(arg("plan"),0),{call(moves,{arg("caller"),arg("plan")})}));
            if(uses_tail)entry.push_back(set("__scl_tail_id",0));
            extend(entry,{slot_memory.frame_enter(f.frame_size),
                call(f.body,{var(SP),add(arg("caller"),arg("args")),result}),
                slot_memory.frame_leave(f.frame_size)});
            if(uses_tail)entry.push_back(iff(lnot(eq(var("__scl_tail_id"),0)),{call("__scl_tail_loop",{result})}));
            project.procedure(f.entry,{"caller","args","result","plan"},std::move(entry));
        }
        heap_start=align_up(heap_start,16);
        std::vector<Function*> ordered;for(auto& f:functions)ordered.push_back(&f.second);
        std::sort(ordered.begin(),ordered.end(),[](const auto* a,const auto* b){return a->address<b->address;});
        if(uses_indirect) {
            // Decode before packing, then pass absolute addresses through the
            // dispatcher. Nested calls may reuse all scratch variables.
            Script body;
            auto target=slot_memory.decode(arg("target"),body,"function pointer");
            if(!move_plans.empty())body.push_back(iff(gt(arg("plan"),0),{call(moves,{frame(),arg("plan")})}));
            body.push_back(call("__scl_dispatch",{target,add(frame(),arg("out")),add(frame(),arg("result"))}));
            project.procedure("__scl_indirect",{"frame","target","out","result","plan"},std::move(body));
            project.procedure("__scl_dispatch",{"id","args","result"},dispatch_tree(ordered,0,static_cast<unsigned>(ordered.size()-1)));
        }
        if(uses_tail)project.procedure("__scl_tail_step",{"id","result"},tail_tree(ordered,0,static_cast<unsigned>(ordered.size()-1)));
        if(uses_tail)project.procedure("__scl_tail_loop",{"result"},{until(eq(var("__scl_tail_id"),0),{call("__scl_tail_step",{var("__scl_tail_id"),arg("result")})})});
        Script boot={set(STATUS,"running"),set("exit_code",0),clear(MEMORY),clear("return_bytes"),repeat(options.memory_size,{append(MEMORY,0)}),set(HP,heap_start),set(SP,(options.memory_size+1)/16*16)};
        if(has_eh)boot.push_back(set(pending,0));
        std::vector<std::pair<unsigned,unsigned>> initial_data;
        for(const auto& g:module.at("globals")) {
            const std::string name=g.at("name");if(g.at("initializer").is_null() || starts(name,"llvm.global_"))continue;
            // The green flag already zeroes the whole byte memory. Large
            // runtime arenas and callback tables need no per-byte zero blocks.
            const auto bytes=value(g.at("initializer"),boot);
            for(unsigned index=0;index<bytes.size();++index) {
                if(bytes[index].is_number() && bytes[index].get<double>()==0)continue;
                initial_data.push_back({static_cast<unsigned>(symbols.at(name))+index,bytes[index].get<unsigned>()});
            }
        }
        for(const auto& entry:constant_initializers) {
            auto bytes=value(entry.second,boot); // Constant evaluator already normalized partial bytes.
            for(unsigned n=0;n<bytes.size();++n)if(!bytes[n].is_number() || bytes[n]!=0)
                initial_data.push_back({entry.first+n,bytes[n].get<unsigned>()});
        }
        auto initialize_integer=[&](unsigned address,uint64_t value,unsigned bytes) {
            for(unsigned n=0;n<bytes;++n){unsigned byte=n<8?((value>>(n*8))&255u):0;if(byte)initial_data.push_back({address+n,byte});}
        };
        if(argv_address) {
            initialize_integer(boot_args,argument_strings.size(),4);initialize_integer(boot_args+4,argv_address,pointer_bytes);
            for(unsigned n=0;n<argument_strings.size();++n) {
                const auto& entry=argument_strings[n];initialize_integer(argv_address+n*pointer_bytes,entry.first,pointer_bytes);
                for(unsigned j=0;j<entry.second.size();++j)if(static_cast<unsigned char>(entry.second[j]))initial_data.push_back({entry.first+j,static_cast<unsigned char>(entry.second[j])});
            }
        }
        if(initial_data.size()<=64) {
            for(const auto& entry:initial_data)boot.push_back(replace(MEMORY,entry.first,entry.second));
        }else {
            // Constant data are numeric tables, not thousands of sequential
            // blocks. Each table remains within the original Scratch list cap.
            project.lists["__scl_initial_addresses"]=Json::array();project.lists["__scl_initial_bytes"]=Json::array();
            for(const auto& entry:initial_data){project.lists["__scl_initial_addresses"].push_back(entry.first);project.lists["__scl_initial_bytes"].push_back(entry.second);}
            const auto cursor="__scl_initial_cursor";
            project.procedure("__scl_rt_initialize",{}, {set(cursor,1),repeat(initial_data.size(),{
                replace(MEMORY,item("__scl_initial_addresses",var(cursor)),item("__scl_initial_bytes",var(cursor))),set(cursor,add(var(cursor),1))})});
            boot.push_back(call("__scl_rt_initialize",{}));
        }
        extend(boot,native_init);
        auto call_initializers=[&](const std::string& name,bool reverse) {
            for(const auto& g:module.at("globals"))if(g.at("name")==name && g.at("initializer").value("kind","")=="aggregate") {
                std::vector<std::pair<unsigned,Json>> entries;
                for(const auto& e:g.at("initializer").at("elements")) {
                    const auto& fields=e.at("elements");unsigned priority=0,shift=0;
                    for(const auto& b:fields.at(0).at("bytes")){if(shift<32)priority|=b.get<unsigned>()<<shift;shift+=8;}
                    entries.push_back({priority,fields.at(1)});
                }
                std::stable_sort(entries.begin(),entries.end(),[&](const auto& a,const auto& b){return reverse?a.first>b.first:a.first<b.first;});
                for(const auto& e:entries) {
                    const auto bytes=constant_value(e.second);uint64_t address=0;bool high=false;
                    for(unsigned n=0;n<bytes.size();++n){if(n<8)address|=uint64_t(bytes[n])<<(n*8);else high=high || bytes[n]!=0;}
                    if(!address && !high)continue;
                    auto found=std::find_if(functions.begin(),functions.end(),[&](const auto& f){return !high && f.second.address==address;});
                    if(found!=functions.end())boot.push_back(call(found->second.entry,{0,boot_args,boot_result,0}));
                    else extend(boot,trap("invalid initializer function pointer"));
                    check_uncaught(boot);
                }
            }
        };
        // Sample only when the SDK requests elapsed time. Green flags may
        // restart a project without resetting its Scratch variables.
        if(project.variables.contains("__scrpp_start_days"))
            boot.push_back(set("__scrpp_start_days",expr("sensing_dayssince2000")));
        call_initializers("llvm.global_ctors",false);
        const auto& main=functions.at("main");
        boot.push_back(call(main.entry,{0,boot_args,boot_result,0}));
        check_uncaught(boot);
        unsigned n=size_of(main.source->at("return_type"));for(unsigned i=0;i<n;++i)boot.push_back(append("return_bytes",item(MEMORY,boot_result+i)));
        if(n<=4) {
            Expr code=0;double factor=1;for(unsigned i=0;i<n;++i){code=add(code,mul(item(MEMORY,boot_result+i),factor));factor*=256;}
            boot.push_back(set("exit_code",code));
        }
        call_initializers("llvm.global_dtors",true);boot.push_back(set(STATUS,"done"));
        project.procedure("__scl_start",{},std::move(boot));project.green_flag({call("__scl_start",{})});
        numeric.install(project);slot_numeric.install(project);project.variables[STATUS]="ready";project.variables["exit_code"]=0;
        return std::move(project);
    }
};
}
Project compile(const Json& module,const BackendOptions& options){return Compiler(module,options).run();}
}

