    // Guest exceptions leave a Scratch procedure by ordinary return. Pending
    // is live only between frames. A landing pad saves it in its SSA tuple
    // before calling destructors, so cleanup can itself throw and catch.
    static constexpr const char *pending = "__scl_exception";
    static constexpr const char *selector = "__scl_selector";
    static constexpr const char *clauses = "__scl_eh_clauses";
    static constexpr const char *derived = "__scl_eh_derived";
    static constexpr const char *parents = "__scl_eh_parents";
    static constexpr const char *pointers = "__scl_eh_pointers";
    std::set<std::string> throwing;
    std::string uncaught;
    bool has_eh = false, has_filters = false;
    std::map<std::vector<int>, unsigned> clause_offsets;

    static std::string direct_name(const Json& i) {
        if (!i.contains("callee") || i["callee"].value("kind","") != "symbol") return {};
        return i["callee"]["name"];
    }
    bool can_unwind(const Json& i) const {
        if (!has_eh || i.contains("asm") || (i.contains("attrs") && i["attrs"].contains("nounwind"))) return false;
        auto name = direct_name(i);
        return name.empty() || aliases.count(name) || throwing.count(name);
    }
    bool always_enters(const Json& pad) {
        if (pad.at("cleanup")==true) return true;
        for (const auto& clause : pad.at("clauses"))
            if (clause.contains("catch") && !eh_address(clause.at("catch"))) return true;
        return false;
    }
    void analyze_exceptions() {
        if (!declarations.count("__scratch_eh_raise")) return;
        has_eh = true;
        // A catch-only landing pad can propagate without executing resume.
        // Account for those implicit exits as well as explicit cleanup exits.
        std::map<std::string,std::vector<std::string>> callers;
        std::vector<std::string> work{"__scratch_eh_raise"};
        for (const auto& [name, f] : functions) {
            if (f.source->at("attrs").contains("nounwind")) continue;
            for (const auto& block : f.source->at("blocks")) for (const auto& i : block.at("instructions")) {
                if (i.at("op") == "resume" || (i.at("op") == "landingpad" && !always_enters(i)))
                    work.push_back(name);
                if (i.at("op") != "call" || i.contains("asm") ||
                    (i.contains("attrs") && i["attrs"].contains("nounwind"))) continue;
                auto target = direct_name(i);
                if (target.empty() || aliases.count(target)) work.push_back(name);
                else callers[target].push_back(name);
            }
        }
        while (!work.empty()) {
            auto name = work.back(); work.pop_back();
            if (!throwing.insert(name).second) continue;
            for (const auto& caller : callers[name]) work.push_back(caller);
        }
    }
    // Clang leaves fundamental typeinfo and the ABI vtables external. Only
    // their identity is needed. Do not synthesize arbitrary missing globals.
    bool exception_symbol(const std::string& name) {
        if (starts(name,"_ZTVN10__cxxabiv1") && name.find("type_infoE") != std::string::npos)
            return true;
        if (!starts(name,"_ZTI")) return false;
        std::string type = name.substr(4);
        if (starts(type,"P")) type.erase(0,1);
        if (starts(type,"K")) type.erase(0,1);
        return (type.size()==1 && std::string("vwbcahtsijlmxynofdeg").find(type[0])!=std::string::npos)
            || type=="Dn" || type=="Du" || type=="Ds" || type=="Di" || type=="Dh";
    }
    unsigned eh_address(const Json& operand) {
        auto bytes = constant_value(operand);
        unsigned address = 0;
        for (auto it=bytes.rbegin(); it!=bytes.rend(); ++it) {
            if (address > 0xffff) error("exception type address out of range");
            address = address * 256 + *it;
        }
        return address;
    }
    void exception_types() {
        std::map<unsigned,unsigned> bases;
        for (const auto& g : module.at("globals")) {
            const std::string name = g.at("name");
            if (!starts(name,"_ZTI")) continue;
            const auto& init = g.at("initializer");
            if (starts(name,"_ZTIP")) project.lists[pointers].push_back(symbols.at(name));
            if (!init.is_object() || !init.contains("elements")) continue;
            const auto& fields = init["elements"];
            // The Itanium si_class form guarantees a single public,
            // non-virtual base at offset zero. Never guess a vmi base offset.
            const auto si = symbols.find("_ZTVN10__cxxabiv120__si_class_type_infoE");
            if (fields.size()==3 && si!=symbols.end() &&
                eh_address(fields[0])==si->second + 2*pointer_bytes) {
                bases[static_cast<unsigned>(symbols.at(name))]=eh_address(fields[2]);
            }
        }
        for (const auto& [type,base] : bases) {
            unsigned depth=0;
            for (auto parent=base; bases.count(parent); parent=bases.at(parent))
                if (++depth > bases.size()) error("cyclic single-inheritance exception metadata");
            project.lists[derived].push_back(type);
            project.lists[parents].push_back(base);
        }
    }
    Expr index_in(const char *list, Expr value) {
        return expr("data_itemnumoflist",{{"ITEM",value}},{{"LIST",list}});
    }
    bool exception_call(const Json& i, const std::string& name, Script& out) {
        const auto& args=i.at("operands");
        if (declarations.count(name) && (name=="__cxa_throw" || name=="__cxa_allocate_exception" ||
            name=="__cxa_begin_catch" || name=="__cxa_rethrow"))
            error("missing C++ exception runtime for '"+name+"': enable build.exceptions or link scratch-stdlib-eh.bc");
        if (name=="__scratch_eh_raise") {
            if (args.size()!=2 || !functions.count(args[1].value("name","")))
                error("invalid Scratch exception runtime callback");
            if (!uncaught.empty() && uncaught!=args[1].at("name"))
                error("conflicting Scratch exception runtime callbacks");
            uncaught=args[1].at("name");
            auto object=slot_memory.decode(operand_slot(args[0],out),out,"exception object");
            out.push_back(slot_memory.check_access(object,pointer_bytes));
            out.push_back(set(pending,object));
        } else if (name=="__scratch_eh_is_pointer") {
            Expr match=0;
            if (project.lists.contains(pointers)) {
                auto type=slot_memory.decode(operand_slot(args.at(0),out),out,"exception type");
                match=add(0,gt(index_in(pointers,type),0));
            }
            out.push_back(replace(MEMORY,address_of(i.at("id")),match));
        } else if (starts(name,"llvm.eh.typeid.for")) {
            unsigned type=eh_address(args.at(0));
            out.push_back(slot_memory.encode(address_of(i.at("id")),type ? type : 1,4));
        } else return false;
        return true;
    }
    unsigned clause_plan(const Json& pad) {
        std::vector<int> plan;
        for (const auto& clause : pad.at("clauses")) {
            if (clause.contains("catch")) {
                auto type=eh_address(clause.at("catch"));
                plan.push_back(type ? type : 1); // catch (...)
            } else {
                has_filters=true;
                const auto& types=clause.at("filter");
                plan.push_back(-1-static_cast<int>(types.size()));
                for (const auto& type : types) plan.push_back(eh_address(type));
            }
        }
        auto& offset=clause_offsets[plan];
        if (!offset) {
            auto& table=project.lists[clauses];
            if (table.size()+plan.size()+1>200000) error("exception clause table exceeds Scratch list capacity");
            offset=static_cast<unsigned>(table.size())+1;
            for (auto value : plan) table.push_back(value);
            table.push_back(0);
        }
        return offset;
    }
    void install_exception_matcher() {
        if (clause_offsets.empty()) return;
        const char *pos="__scl_eh_index", *type="__scl_eh_type", *candidate="__scl_eh_candidate";
        const char *match="__scl_eh_match", *base="__scl_eh_base";
        Script test={set(base,var(type))};
        if (project.lists.contains(parents)) {
            auto index=index_in(derived,var(base));
            test.push_back(until(lor(eq(var(base),arg("wanted")),lnot(gt(var(base),0))),{
                set(base,add(0,item(parents,index)))}));
        }
        test.push_back(set(match,eq(var(base),arg("wanted"))));
        project.procedure("__scl_eh_matches",{"wanted"},std::move(test));
        Script next={set(candidate,item(clauses,var(pos))),set(pos,add(var(pos),1))};
        Script typed={call("__scl_eh_matches",{var(candidate)}),iff(var(match),{set(selector,var(candidate))})};
        if (has_filters) {
            const char *allowed="__scl_eh_allowed";
            Script filter={set(allowed,0),repeat(sub(-1,var(candidate)),{
                call("__scl_eh_matches",{item(clauses,var(pos))}),
                iff(var(match),{set(allowed,1)}),set(pos,add(var(pos),1))}),
                iff(eq(var(allowed),0),{set(selector,-1)})};
            typed={iff(lt(var(candidate),0),std::move(filter),std::move(typed))};
        }
        next.push_back(iff(eq(var(candidate),1),{set(selector,1)},std::move(typed)));
        Script search={set(pos,arg("offset")),set(selector,0)};
        auto address=slot_memory.decode(var(pending),search,"exception type");
        search.push_back(set(type,address));
        search.push_back(until(lor(lnot(eq(var(selector),0)),eq(item(clauses,var(pos)),0)),std::move(next)));
        project.procedure("__scl_eh_select",{"offset"},std::move(search));
    }
    void invoke_edges(const Json& i, Script& out) {
        Script normal;
        bridge(i,normal);
        edge(i.at("normal"),normal);
        if (!can_unwind(i)) { extend(out,normal); return; }
        const auto& target=i.at("unwind");
        const auto& instructions=current->blocks.at(target)->at("instructions");
        auto pad=std::find_if(instructions.begin(),instructions.end(),[](const Json& inst){return inst.at("op")!="phi";});
        if (pad==instructions.end() || pad->at("op")!="landingpad") error("invoke must unwind to an Itanium landingpad");
        Script unwind,enter;
        edge(target,enter);
        const auto& rules=pad->at("clauses");
        const bool simple=rules.empty() || (rules[0].contains("catch") && !eh_address(rules[0].at("catch")));
        // Cleanup-only and catch-all invokes do not need a type search.
        // When neither edge moves phi values, share the branch and PC writes.
        if (simple && normal.size()==1 && enter.size()==1 && current->block_ids.size()<=255) {
            constexpr auto jump="__scl_eh_branch";
            if (kernels.insert(jump).second)
                project.procedure(jump,{"frame","normal","unwind","id"},{
                    iff(eq(var(pending),0),{replace(MEMORY,frame(),arg("normal"))},
                        {set(selector,arg("id")),replace(MEMORY,frame(),arg("unwind"))})});
            out.push_back(call(jump,{frame(),current->block_ids.at(i.at("normal")),
                                     current->block_ids.at(target),rules.empty()?0:1}));
            return;
        }
        if (simple) unwind.push_back(set(selector,rules.empty()?0:1));
        else unwind.push_back(call("__scl_eh_select",{clause_plan(*pad)}));
        if (always_enters(*pad))
            extend(unwind,enter);
        else unwind.push_back(iff(eq(var(selector),0),{set_pc(0)},std::move(enter)));
        out.push_back(iff(eq(var(pending),0),std::move(normal),std::move(unwind)));
    }
    void landing_pad(const Json& i, Script& out) {
        const auto& t=i.at("type");
        if (t.at("kind")!="struct" || t.at("fields").size()!=2 || t["fields"][0]["kind"]!="pointer" ||
            t["fields"][1]["kind"]!="int" || bits_of(t["fields"][1])!=32)
            error("Itanium landingpad requires {ptr, i32}");
        constexpr auto save_pad="__scl_eh_landingpad";
        if (kernels.insert(save_pad).second) {
            auto id=add(arg("dest"),arg("offset"));
            project.procedure(save_pad,{"dest","offset"},{
                slot_memory.encode(arg("dest"),var(pending)),
                iff(lt(var(selector),0),{slot_memory.fill(id,255,4)},{slot_memory.encode(id,var(selector),4)}),
                set(pending,0)});
        }
        out.push_back(call(save_pad,{address_of(i.at("id")),t.at("offsets")[1]}));
    }
    void check_uncaught(Script& boot) {
        if (!has_eh) return;
        Script stop;
        if (!uncaught.empty()) {
            stop.push_back(slot_memory.encode(boot_args,var(pending)));
            stop.push_back(set(pending,0));
            stop.push_back(call(functions.at(uncaught).entry,{0,boot_args,boot_result,0}));
        }
        extend(stop,trap("uncaught exception"));
        boot.push_back(iff(gt(var(pending),0),std::move(stop)));
    }
