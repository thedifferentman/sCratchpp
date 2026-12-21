// Only functions whose addresses never escape can change their internal
// calling convention. External entry points, ABI coercions, varargs and
// musttail chains continue to receive the original byte sequences.
std::set<std::string> direct_abi;
void analyze_abi() {
    if(options.integer_mode==NumericMode::Strict && options.float_mode==NumericMode::Strict)return;
    std::map<std::string,const Json*> defs;
    for(const auto& f:module.at("functions")) {
        const std::string name=f.at("name");
        defs[name]=&f;
        if(name!="main" && !f.value("vararg",false) && !starts(name,"__sclr_"))
            direct_abi.insert(name);
    }
    auto scan=[&](auto& self,const Json& node)->void {
        if(node.is_object() && node.value("kind","")=="symbol")direct_abi.erase(node.at("name").get<std::string>());
        else if(node.is_structured())for(const auto& c:node)self(self,c);
    };
    for(const auto& key:{"globals","aliases"})if(module.contains(key))scan(scan,module.at(key));
    for(const auto& f:module.at("functions"))for(const auto& b:f.at("blocks"))for(const auto& i:b.at("instructions")) {
        if(i.at("op")=="bitcast" && format(i.at("operands")[0].at("type"))<0)
            direct_abi.erase(f.at("name").get<std::string>());
        if(i.value("tail_kind","")=="musttail")direct_abi.erase(f.at("name").get<std::string>());
        if(!i.contains("callee") || i.at("callee").value("kind","")!="symbol"){scan(scan,i);continue;}
        scan(scan,i.at("operands"));
        const std::string name=i.at("callee").at("name");
        if(i.value("tail_kind","")=="musttail")direct_abi.erase(name);
        if(!direct_abi.count(name))continue;
        const auto& args=defs.at(name)->at("args");
        const auto& actual=i.at("operands");
        if(i.value("vararg",false) || args.size()!=actual.size() || i.at("type")!=defs.at(name)->at("return_type"))
            direct_abi.erase(name);
        else for(unsigned j=0;j<args.size();++j)if(args[j].at("type")!=actual[j].at("type"))direct_abi.erase(name);
    }
}
bool numeric_call(const Json& i) const {
    return i.contains("callee") && i.at("callee").value("kind","")=="symbol" &&
        direct_abi.count(i.at("callee").value("name",""));
}
bool pass_value(const Json& t) const {
    auto f=format(t);return enabled(f) && f!=1;
}
int native_source(const Json& value,Script& out) {
    auto src=native_slot(value,out);
    unsigned offset=0;
    return frame_offset(src,offset)?int(offset):-src.get<int>();
}
