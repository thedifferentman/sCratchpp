// Each 4-byte segment is ["#", format or continuation, ":", payload].
// The continuation is 100 + byte displacement. Two-byte values use a single
// distinctive marker. The last item of each segment carries the payload.
// This makes reverse lookup bounded even for an unaligned interior pointer.
static Expr marker(int f) {return f==2?"@":f==-2?"h":f==-3?"b":"#";}
static Expr tagged_as(Expr p,int f) {
    return width_of(f)==2?eq(cell(p),marker(f)):land(eq(cell(p),"#"),eq(cell(p,1),f));
}
static Expr tagged_start(Expr x) {
    // All other legal cells are numeric. The empty string returned for a
    // past-end read is harmless since the locator checks the actual tag.
    return expr("operator_contains",{{"STRING1","#@hb"},{"STRING2",x}});
}
Stmt convert_value(int f,bool pack,Expr dst,Expr src) {
    auto name=std::string("__scl_")+(pack?"pack_":"unpack_")+std::to_string(f);
    if(kernels.insert(name).second) {
        Script body;
        auto d=arg("D"),a=arg("A");
        if(f<0)body=pack?pack_fp(f):unpack_fp(f);
        else {
            unsigned n=width_of(f),bytes=std::min(n,4u);
            if(n<=4) {
                if(pack)split_word(body,d,cell(a),bytes);
                else body.push_back(put(d,word(a,bytes)));
            } else {
                auto k=temp("limb");
                auto raw=add(pack?d:a,mul(var(k),4)),reg=add(pack?a:d,var(k));
                Script loop;
                if(pack)split_word(loop,raw,cell(reg),4);
                else loop.push_back(put(reg,word(raw,4)));
                loop.push_back(set(k,add(var(k),1)));
                extend(body,{set(k,0),repeat(n/4,loop)});
            }
        }
        project.procedure(name,{"D","A"},body);
    }
    return call(name,{dst,src});
}
void copy_payload(Script& body,int f,Expr p,Expr slot,bool store) {
    unsigned off=width_of(f)==2?1:3;
    for(unsigned j=0;j<parts(f);++j) {
        Expr value=cell(slot,j);
        if(store && f>0 && f<=4 && options.integer_mode==NumericMode::Ultra)
            value=mod(value,std::ldexp(1.,f*8));
        body.push_back(store?put(p,value,off+j*4):put(slot,cell(p,off+j*4),j));
    }
}
void install_tags() {
    // A shared unaddressable staging area avoids clobbering later segments
    // when the packed representation overwrites the source metadata.
    unsigned scratch=heap_start;heap_start+=4;
    auto p=arg("P"),n=arg("N");
    auto start=temp("base"),code=temp("type");
    Expr base=var(start),tag=var(code);
    Script unpack=trap("invalid numeric memory tag");
    for(int f:stored_formats) {
        Script body;
        copy_payload(body,f,base,scratch,false);
        body.push_back(convert_value(f,true,base,scratch));
        unpack={iff(eq(tag,f),body,unpack)};
    }
    auto prev=cell(sub(p,1)),here=cell(p);
    // Inspect both boundaries before a partial write. No operation is needed
    // at an exact object boundary. A continuation still belongs to its head.
    Script locate={
        set(start,p),
        iff(eq(prev,":"),{set(start,sub(p,3))},{
            iff(eq(here,":"),{set(start,sub(p,2))},{
                iff(tagged_start(prev),{set(start,sub(p,1))})})}),
        set(code,0),
        iff(eq(cell(base),"#"),{
            set(code,cell(base,1)),
            iff(gt(tag,100),{set(start,sub(base,sub(tag,100))),set(code,cell(base,1))})
        })};
    for(int f:stored_formats)if(width_of(f)==2)
        locate.push_back(iff(eq(cell(base),marker(f)),{set(code,f)}));
    locate.push_back(iff(land(lnot(eq(tag,0)),lor(eq(arg("all"),1),lt(base,p))),unpack));
    project.procedure("__scl_unpack_one",{"P","all"},locate);
    project.procedure("__scl_split_edges",{"P","N"},{
        iff(gt(n,0),{call("__scl_unpack_one",{p,0}),call("__scl_unpack_one",{add(p,n),0})})});
    auto cursor=temp("byte");
    project.procedure("__scl_unpack_range",{"P","N"},{
        iff(gt(n,0),{call("__scl_unpack_one",{p,1}),set(cursor,add(p,1)),
            repeat(sub(n,1),{iff(tagged_start(cell(var(cursor))),{call("__scl_unpack_one",{var(cursor),1})}),
            set(cursor,add(var(cursor),1))})})});
}
void access_value(Script& body,int f,bool store) {
    auto p=slot_memory.decode(arg(store?"a1":"a0"),body);
    auto reg=arg(store?"a0":"D");
    unsigned n=width_of(f);
    body.push_back(slot_memory.check_access(p,n));
    Script hit,miss;
    if(store) {
        slot_memory.prepare(miss,p,n,true);
        if(n==2)miss.push_back(put(p,marker(f)));
        else {
            extend(miss,{put(p,"#"),put(p,f,1),put(p,":",2)});
            for(unsigned j=1;j<n/4;++j) {
                extend(miss,{put(p,"#",4*j),put(p,100+4*j,4*j+1),put(p,":",4*j+2)});
                if(j>=parts(f))miss.push_back(put(p,0,4*j+3));
            }
        }
        body.push_back(iff(lnot(tagged_as(p,f)),miss));
        copy_payload(body,f,p,reg,true);
    } else {
        if(slot_memory.tagged)slot_memory.prepare(miss,p,n);
        miss.push_back(convert_value(f,false,reg,p));
        if(!stored_formats.count(f))extend(body,miss);
        else {
            copy_payload(hit,f,p,reg,false);
            body.push_back(iff(tagged_as(p,f),hit,miss));
        }
    }
}
