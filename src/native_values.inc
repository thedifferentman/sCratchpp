// Included inside Compiler. Positive formats are integer byte widths. A
// negative sign denotes floating point, with -3 reserved for bfloat16.
static int format(const Json& t) {
    unsigned w=bits_of(t);
    if(t.at("kind")=="int" && (w==1 || w==8 || w==16 || w==32 || w==64 || w==128))
        return int(size_of(t));
    if(t.at("kind")=="float") {
        if(w==16)return t.value("format","")=="bfloat"?-3:-2;
        if(w==32 || w==64 || t.value("format","")=="fp128")return -int(size_of(t));
    }
    return 0;
}
static unsigned width_of(int f) {return f==-3?2u:unsigned(std::abs(f));}
unsigned parts(int f) const {
    if(f<0)return f==-16 && options.float_mode==NumericMode::Fast?2:1;
    return f>4?unsigned(f/4):1;
}
bool enabled(int f) const {
    return f && (f<0?options.float_mode:options.integer_mode)!=NumericMode::Strict;
}
bool word_gep(const Json& i) const {
    const auto& type=i.at("type");
    if(options.integer_mode==NumericMode::Strict || pointer_bytes!=8 ||
        type.at("kind")!="pointer" || type.value("index_bits",64u)!=64)return false;
    for(const auto& step:i.at("gep")) {
        if(step.contains("offset") || step.at("index").value("kind","")!="ref")continue;
        const auto f=format(step.at("index").at("type"));
        if((f!=4 && f!=8) || step.at("stride").get<uint64_t>()>=1048576)return false;
    }
    return true;
}
// In ultra mode a wide arithmetic chain lives in one binary64 register.
// A wide load may also carry a pair of unrelated fields, so keep its words
// intact until the first numeric use. Shifts, addresses and ABI copies never
// have to round-trip through a potentially lossy Scratch number.
bool ultra_integer(const std::string& name) const {
    // The linked SoftFloat/libm kernels manipulate the exact IEEE bits.
    return options.integer_mode==NumericMode::Ultra && !starts(name,"__sclr_");
}
bool single_math(const Json& i) const {
    if(options.integer_mode!=NumericMode::Ultra || format(i.at("type"))<=4 || !ultra_integer(numeric_function))return false;
    const std::string op=i.at("op");
    // Power-of-two products are shifts even when LLVM spells them as mul.
    if(op=="mul")for(const auto& a:i.at("operands"))if(a.value("kind","")=="bytes") {
        unsigned ones=0;
        for(const auto& byte:a.at("bytes"))for(unsigned b=byte;b;b&=b-1)++ones;
        if(ones<=1)return false;
    }
    return (op=="add" || op=="sub" || op=="mul" || op=="sdiv" || op=="srem") &&
        contains_ssa_reference(i.at("operands"));
}
bool native_op(const Json& i) const {
    if(options.integer_mode==NumericMode::Strict && options.float_mode==NumericMode::Strict)return false;
    const std::string op=i.at("op");
    if(starts(op,"native."))return true;
    const auto& operands=i.at("operands");
    int f=format(i.at("type"));
    if(op=="store")f=format(operands[0].at("type"));
    if(op=="load" || op=="store")return enabled(f) && f!=1;
    if(op=="phi" || op=="select")return enabled(f) && f!=1;
    if(options.integer_mode==NumericMode::Strict || operands.empty())return false;
    int a=format(operands[0].at("type"));
    if(op=="ptrtoint" && f>0 && f<=4 && operands[0].at("type").at("kind")=="pointer" &&
        width_of(f)<=pointer_bytes && bits_of(i.at("type"))>=8)return true;
    if(a<=0 || f<=0)return false;
    if(single_math(i))return true;
    if(op=="add" || op=="sub" || op=="icmp")return bits_of(operands[0].at("type"))>=8;
    if(op=="sext" || op=="zext" || op=="trunc")return true;
    if((op=="shl" || op=="lshr" || op=="ashr") && (a==4 || a==8))return true;
    if(a>4 || bits_of(operands[0].at("type"))<8)return false;
    return op=="mul" || op=="sdiv" || op=="udiv" || op=="srem" || op=="urem";
}

#include "native_abi.inc"
std::string numeric_function;
std::set<int> stored_formats;
std::map<std::pair<int,unsigned>,unsigned> native_constants;
Script native_init;

// Non-escaping scalar allocas with exclusively same-type direct accesses
// can use their pointer slot as a local register. No address is ever exposed.
// Keep the allocation and stack checks, and disable this in source debugging.
void classify_locals(Function& fn) {
    if(options.debug_info)return;
    const auto& blocks=fn.source->at("blocks");
    std::map<std::string,int> possible;
    for(const auto& i:blocks[0].at("instructions"))if(i.at("op")=="alloca") {
        const auto& count=i.at("operands")[0];
        const auto& t=i.at("allocated_type");
        auto f=format(t);
        if(!pass_value(t) || parts(f)>pointer_bytes || count.value("kind","")!="bytes" ||
            count.at("bytes")[0]!=1 || !std::all_of(count.at("bytes").begin()+1,count.at("bytes").end(),
                [](const Json& b){return b==0;}))continue;
        possible[i.at("id")]=f;
    }
    if(possible.empty())return;
    auto remove=[&](auto& self,const Json& node)->void {
        if(node.is_object() && node.value("kind","")=="ref")possible.erase(node.at("id").get<std::string>());
        else if(node.is_structured())for(const auto& c:node)self(self,c);
    };
    for(const auto& b:blocks)for(const auto& i:b.at("instructions")) {
        bool store=i.at("op")=="store";
        if((store || i.at("op")=="load") && !i.value("volatile",false) && i.value("ordering",0)==0) {
            const auto& args=i.at("operands");
            if(store)remove(remove,args[0]);
            const auto& p=args[store?1:0];
            if(p.value("kind","")=="ref") {
                auto it=possible.find(p.at("id"));
                if(it!=possible.end() && it->second!=format(store?args[0].at("type"):i.at("type")))
                    possible.erase(it);
            }
        } else remove(remove,i);
    }
    for(const auto& entry:possible)fn.local_numbers[entry.first]=fn.slots.at(entry.first).offset;
}
bool local_access(const Function& fn,const Json& i) const {
    if(fn.local_numbers.empty() || (i.at("op")!="load" && i.at("op")!="store"))return false;
    const auto& p=i.at("operands").back();
    return p.value("kind","")=="ref" && fn.local_numbers.count(p.at("id"));
}

// Keep original byte slots for the ABI and for operations observing actual
// bits. Only a value with consumers on both sides needs a second slot.
void analyze_values(Function& fn,unsigned& next) {
    if(options.integer_mode==NumericMode::Strict && options.float_mode==NumericMode::Strict)return;
    classify_locals(fn);
    std::set<std::string> raw,nums,producers;
    if(direct_abi.count(fn.name))for(const auto& a:fn.source->at("args"))
        if(pass_value(a.at("type"))) {producers.insert(a.at("id"));nums.insert(a.at("id"));}
    auto visit=[&](auto& self,const Json& node,bool native)->void {
        if(node.is_object() && node.value("kind","")=="ref") {
            if(format(node.at("type"))!=1)(native?nums:raw).insert(node.at("id"));
        } else if(node.is_structured())for(const auto& sub:node)self(self,sub,native);
    };
    for(const auto& b:fn.source->at("blocks"))for(const auto& i:b.at("instructions")) {
        bool transfer=numeric_call(i) || (i.at("op")=="ret" && direct_abi.count(fn.name));
        const bool direct=native_op(i) || transfer;
        if(direct && i.at("op")=="store" && !local_access(fn,i)) {
            stored_formats.insert(format(i.at("operands")[0].at("type")));
            slot_memory.tagged=true;
        }
        if(direct && size_of(i.at("type")) && format(i.at("type"))!=1 && (!transfer || pass_value(i.at("type")))) {
            producers.insert(i.at("id"));nums.insert(i.at("id"));
        }
        if(single_math(i)) {
            fn.wide_results.insert(i.at("id"));
            for(const auto& a:i.at("operands"))if(a.value("kind","")=="ref")
                fn.wide_inputs.insert(a.at("id"));
        } else if(options.integer_mode==NumericMode::Ultra) {
            auto mark=[&](auto& self,const Json& node)->void {
                if(node.is_object() && node.value("kind","")=="ref")fn.need_words.insert(node.at("id"));
                else if(node.is_structured())for(const auto& x:node)self(self,x);
            };
            mark(mark,i);
        }
        if(direct) {
            for(const auto& a:i.at("operands"))visit(visit,a,transfer?pass_value(a.at("type")):format(a.at("type"))!=0);
            if(i.contains("incoming"))visit(visit,i.at("incoming"),true);
        } else if((i.at("op")=="gep" || i.at("op")=="getelementptr") && word_gep(i)) {
            visit(visit,i.at("operands")[0],false);
            visit(visit,i.at("gep"),true);
        } else visit(visit,i,false);
    }
    for(const auto& id:nums) {
        const auto& s=fn.slots.at(id);
        const int f=format(s.type);
        if(!f)continue;
        const bool from_native=producers.count(id);
        if(fn.wide_inputs.count(id) || fn.wide_results.count(id)) {
            if(options.debug_info)fn.need_words.insert(id);
            fn.singles[id]=fn.wide_results.count(id) && !fn.need_words.count(id)?s.offset:next++;
        }
        if(from_native && !raw.count(id) && !options.debug_info)fn.native[id]=s.offset;
        else {
            fn.native[id]=next;next+=parts(f);
            (from_native?fn.packed:fn.unpacked).insert(id);
        }
    }
    // A truncation to complete words already has the desired little-endian
    // prefix. Likewise a neutral operation needs no additional live copy.
    // Resolve forward references independent of the layout order of blocks.
    std::map<std::string,std::string> views;
    for(const auto& b:fn.source->at("blocks"))for(const auto& i:b.at("instructions")) {
        const std::string op=i.at("op");
        if(op!="trunc" && op!="add" && op!="sub" && op!="mul")continue;
        const auto& args=i.at("operands");
        if(!native_op(i) || args[0].at("kind")!="ref" || single_math(i))continue;
        if(op=="trunc") {
            if(bits_of(i.at("type"))<32)continue;
        } else {
            if(bits_of(i.at("type"))<16 || args[1].at("kind")!="bytes")continue;
            const auto& bytes=args[1].at("bytes");
            if(bytes[0]!=(op=="mul"?1:0) ||
                !std::all_of(bytes.begin()+1,bytes.end(),[](const Json& byte){return byte==0;}))continue;
        }
        views[i.at("id")]=args[0].at("id");
    }
    for(const auto& [id,source]:views) {
        auto base=source;
        std::size_t hops=0;
        while(views.count(base)) {
            if(++hops>views.size())throw Error("cyclic numeric SSA slot view");
            base=views.at(base);
        }
        fn.native.at(id)=fn.native.at(base);
        fn.forwarded.insert(id);
    }
}

static Expr cell(Expr p,unsigned n=0) {return item(MEMORY,n?add(p,n):p);}
static Stmt put(Expr p,Expr x,unsigned n=0) {return replace(MEMORY,n?add(p,n):p,x);}
static Expr math_fn(std::string name,Expr x) {
    return expr("operator_mathop",{{"NUM",x}},{{"OPERATOR",Json::array({name,nullptr})}});
}
static Expr abs_num(Expr x) {return math_fn("abs",x);}
static Expr signed_num(Expr x,double base) {return sub(mod(add(x,base/2),base),base/2);}
static Expr trunc_num(Expr x) {return sub(floor_(x),mul(lt(x,0),sub(floor_(x),math_fn("ceiling",x))));}
static constexpr double limb=4294967296.;
static Expr word(Expr p,unsigned n) {
    Expr x=cell(p,n-1);
    while(--n)x=add(mul(x,256),cell(p,n-1));
    return x;
}
static void split_word(Script& code,Expr p,Expr x,unsigned n) {
    for(unsigned j=0;j<n;++j)code.push_back(put(p,mod(j?floor_(scratch::div(x,std::ldexp(1.,8*j))):x,256),j));
}

#include "native_float.inc"
#include "native_memory.inc"

Expr native_slot(const Json& v,Script& out) {
    const int f=format(v.at("type"));
    if(!f || f==1)return operand_slot(v,out);
    if(v.at("kind")=="ref")return add(frame(),current->native.at(v.at("id")));
    auto raw=operand_slot(v,out).get<unsigned>();
    auto& address=native_constants[{f,raw}];
    if(!address) {
        address=heap_start;heap_start+=parts(f);
        if(heap_start+256>=options.memory_size)error("native constants exceed memory capacity");
        native_init.push_back(convert_value(f,false,address,raw));
    }
    return address;
}
Stmt wide_register(int f,bool split,Expr dst,Expr src) {
    auto name=std::string("__scl_ultra_")+(split?"words":"scalar");
    if(kernels.insert(name).second) {
        auto d=arg("D"),a=arg("A"),n=arg("N");
        auto k=temp("word"),value=temp("wide");
        Script body;
        if(split) {
            extend(body,{set(k,0),set(value,cell(a)),repeat(n,{
                put(add(d,var(k)),mod(var(value),limb)),
                set(value,floor_(scratch::div(var(value),limb))),set(k,add(var(k),1))})});
        } else {
            extend(body,{set(k,sub(n,1)),set(value,signed_num(cell(add(a,var(k))),limb)),
                repeat(sub(n,1),{set(k,sub(var(k),1)),
                    set(value,add(mul(var(value),limb),cell(add(a,var(k)))))}),put(d,var(value))});
        }
        project.procedure(name,{"D","A","N"},body);
    }
    return call(name,{dst,src,parts(f)});
}
Expr single_slot(const Json& v,Script& out) {
    if(v.at("kind")=="ref")return add(frame(),current->singles.at(v.at("id")));
    auto src=native_slot(v,out).get<unsigned>();
    auto& dst=native_constants[{0,src}];
    if(!dst) {
        dst=heap_start++;
        if(heap_start+256>=options.memory_size)error("numeric constants exceed memory capacity");
        native_init.push_back(wide_register(format(v.at("type")),false,dst,src));
    }
    return dst;
}
void bridge(const Json& i,Script& code) {
    if(current->native.empty())return;
    const std::string id=i.at("id");
    const bool pack=current->packed.count(id)!=0,unpack=current->unpacked.count(id)!=0;
    const bool singles=current->singles.count(id)!=0;
    if(!pack && !unpack && !singles)return;
    auto native=add(frame(),current->native.at(id)),bytes=address_of(id);
    auto emit=[&](Stmt s){
        auto first=code.size();
        code.push_back(std::move(s));
        compact_instruction(code,first,"bridge");
    };
    int f=format(i.at("type"));
    if(unpack)emit(convert_value(f,false,native,bytes));
    if(singles) {
        auto scalar=add(frame(),current->singles.at(id));
        if(!current->wide_results.count(id))emit(wide_register(f,false,scalar,native));
        else if(current->need_words.count(id))emit(wide_register(f,true,native,scalar));
    }
    if(pack)emit(convert_value(f,true,bytes,native));
}

void integer_body(const Json& i,Script& body) {
    const std::string op=i.at("op");
    auto d=arg("D"),a=arg("a0"),b=arg("a1");
    const auto& from=i.at("operands")[0].at("type");
    const auto& to=i.at("type");
    const unsigned w=bits_of(from),n=parts(format(from)),m=parts(format(to));
    const double base=std::ldexp(1.,std::min(32u,w));
    auto x=cell(a),y=cell(b);
    if(single_math(i)) {
        Expr result;
        if(op=="add")result=add(x,y);
        else if(op=="sub")result=sub(x,y);
        else if(op=="mul")result=mul(x,y);
        else {
            auto q=trunc_num(save(scratch::div(x,y),body));
            result=op=="sdiv"?q:sub(x,mul(q,y));
        }
        body.push_back(put(d,result));return;
    }
    if(op=="shl" || op=="lshr" || op=="ashr") {
        const bool fixed=i.at("operands")[1].value("kind","")!="ref";
        auto amount=fixed?Expr(0):save(mod(y,w),body);
        auto scale=fixed?b:save(pow2(mod(amount,32)),body);
        auto other=scratch::div(limb,scale);
        auto below=fixed?eq(arg("upper"),0):lt(amount,32);
        auto high=cell(a,1);
        if(n==1 && op=="lshr" && options.integer_mode==NumericMode::Ultra)x=mod(x,limb);
        auto left=[&](Expr v){return mul(mod(v,other),scale);};
        auto right=[&](Expr v){return floor_(scratch::div(v,scale));};
        auto sign_right=[&](Expr v) {
            return op=="ashr"?mod(right(signed_num(v,limb)),limb):right(v);
        };
        if(n==1)body.push_back(put(d,op=="shl"?mod(mul(x,scale),limb):sign_right(x)));
        else if(op=="shl")body.push_back(iff(below,{
            put(d,left(x)),put(d,add(left(high),floor_(scratch::div(x,other))),1)
        },{put(d,0),put(d,left(x),1)}));
        else body.push_back(iff(below,{
            put(d,add(right(x),mul(mod(high,scale),other))),put(d,sign_right(high),1)
        },{put(d,sign_right(high)),put(d,op=="ashr"?mul(gt(high,2147483647),limb-1):Expr(0),1)}));
        return;
    }
    if(op=="sext" || op=="zext" || op=="trunc") {
        if(op=="trunc" && bits_of(to)<32) {
            body.push_back(put(d,mod(x,std::ldexp(1.,bits_of(to)))));return;
        }
        if(op=="sext" && w<32) {
            x=mod(signed_num(x,base),std::ldexp(1.,std::min(32u,bits_of(to))));
        } else if(w<=32)x=mod(x,base);
        body.push_back(put(d,x));
        for(unsigned j=1;j<m;++j) {
            Expr high=j<n?cell(a,j):Expr(0);
            if(j>=n && op=="sext")high=mul(gt(mod(cell(a,n-1),base),base/2-1),limb-1);
            body.push_back(put(d,high,j));
        }
        return;
    }
    const bool ultra=ultra_integer(numeric_function) && w>8;
    if(n==1 && (op=="add" || op=="sub" || op=="mul") && (ultra || w<32 || op!="mul")) {
        Expr result=op=="add"?add(x,y):op=="sub"?sub(x,y):mul(x,y);
        body.push_back(put(d,ultra?result:mod(result,base)));return;
    }
    if(op=="add" || op=="sub") {
        auto carry=temp("carry");
        body.push_back(set(carry,0));
        for(unsigned j=0;j<n;++j) {
            body.push_back(set(carry,add(var(carry),op=="add"?add(cell(a,j),cell(b,j)):sub(cell(a,j),cell(b,j)))));
            body.push_back(put(d,mod(var(carry),limb),j));
            if(j+1<n)body.push_back(set(carry,floor_(scratch::div(var(carry),limb))));
        }
        return;
    }
    if(ultra && n==1) {x=mod(x,base);y=mod(y,base);}
    if(op=="mul") {
        // Discard the high half of the cross products before scaling.
        auto lo=mod(x,65536),hi=floor_(scratch::div(x,65536));
        auto cross=add(mul(hi,mod(y,65536)),mul(lo,floor_(scratch::div(y,65536))));
        body.push_back(put(d,mod(add(mul(lo,mod(y,65536)),mul(mod(cross,65536),65536)),limb)));return;
    }
    if(op=="icmp") {
        const std::string pred=i.at("predicate");
        const bool equal=pred=="eq" || pred=="ne",sign=pred[0]=='s';
        bool greater=pred.substr(1)=="gt" || pred.substr(1)=="le";
        Expr test;
        for(unsigned j=0;j<n;++j) {
            auto l=j?cell(a,j):x,r=j?cell(b,j):y;
            if(sign && j+1==n){l=signed_num(l,base);r=signed_num(r,base);}
            auto cmp=equal?eq(l,r):greater?gt(l,r):lt(l,r);
            test=j==0?cmp:equal?land(cmp,test):lor(cmp,land(eq(l,r),test));
        }
        if(pred=="ne" || pred.substr(1)=="le" || pred.substr(1)=="ge")test=lnot(test);
        body.push_back(put(d,mul(test,1)));return;
    }
    const bool sign=op[0]=='s';
    if(sign){x=signed_num(x,base);y=signed_num(y,base);}
    auto quotient=save(scratch::div(x,y),body);
    auto q=sign?trunc_num(quotient):floor_(quotient);
    auto value=op.substr(1)=="div"?q:sub(x,mul(q,y));
    body.push_back(put(d,mod(value,base)));
}

void emit_native(const Json& i,Script& out) {
    if(current->forwarded.count(i.at("id")))return;
    const std::string op=i.at("op");
    auto& ops=i.at("operands");
    const bool store=op=="store";
    const bool fixed_shift=(op=="shl" || op=="lshr" || op=="ashr") && ops[1].value("kind","")!="ref";
    const int f=format(store?ops[0].at("type"):i.at("type"));
    if(local_access(*current,i)) {
        auto local=add(frame(),current->local_numbers.at(ops.back().at("id")));
        if(store)slot_copy(local,native_slot(ops[0],out),parts(f),out);
        else slot_copy(add(frame(),current->native.at(i.at("id"))),local,parts(f),out);
        return;
    }
    std::string key="__scl_native_"+op+"_"+std::to_string(f)+i.value("predicate","");
    bool single=single_math(i);
    if(single)key+="_single";
    if(options.integer_mode==NumericMode::Ultra && !ultra_integer(numeric_function))key+="_exact";
    std::vector<Expr> actual;
    std::vector<std::string> params;
    if(!store) {
        params.push_back("D");
        actual.push_back(f==1?address_of(i.at("id")):add(frame(),(single?current->singles:current->native).at(i.at("id"))));
    }
    for(unsigned j=0;j<ops.size();++j) {
        params.push_back("a"+std::to_string(j));
        const auto& t=ops[j].at("type");
        key+="_"+std::to_string(format(t))+"b"+std::to_string(bits_of(t));
        if(fixed_shift && j==1) {
            auto distance=constant_value(ops[j])[0]%bits_of(i.at("type"));
            key+="_const";
            actual.push_back(std::ldexp(1.,distance%32));
            if(bits_of(i.at("type"))==64){params.push_back("upper");actual.push_back(distance>=32?1:0);}
        } else actual.push_back(single?single_slot(ops[j],out):native_slot(ops[j],out));
    }
    if(f==1)key+="_"+std::to_string(bits_of(i.at("type")));
    if(kernels.insert(key).second) {
        Script body;
        if(op=="load" || store)access_value(body,f,store);
        else if(op=="ptrtoint")body.push_back(put(arg("D"),word(arg("a0"),width_of(f))));
        else if(op=="select")body.push_back(iff(eq(cell(arg("a0")),1),
            {slot_memory.copy(arg("D"),arg("a1"),parts(f))},
            {slot_memory.copy(arg("D"),arg("a2"),parts(f))}));
        else if(starts(op,"native."))float_body(i,body);
        else integer_body(i,body);
        project.procedure(key,params,std::move(body));
    }
    out.push_back(call(key,actual));
}
