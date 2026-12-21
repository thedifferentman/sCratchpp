// Binary scale factors are exact even at the subnormal boundary. Scratch's
// 10^ operator cannot provide a correctly rounded general power of two.
Expr pow2(Expr e) {
    const char* table="__scl_pow2";
    if(!project.lists.contains(table)) {
        auto& list=project.lists[table];list=Json::array();
        for(int k=-1074;k<=1023;++k)list.push_back(std::ldexp(1.,k));
    }
    return item(table,add(e,1075));
}
static unsigned fraction_bits(int f) {
    return f==-3?7:f==-2?10:f==-4?23:f==-8?52:112;
}
static int bias_of(int f) {return f==-2?15:f==-8?1023:f==-16?16383:127;}

// x must be finite, positive. The log estimate can be off by one near a
// power of two. Correct it by comparison before quantizing or serializing.
Expr exponent_of(Expr x,Script& body) {
    auto e=temp("exp");
    extend(body,{set(e,floor_(scratch::div(math_fn("ln",x),std::log(2.)))),
        iff(gt(var(e),1023),{set(e,1023)}),iff(lt(var(e),-1074),{set(e,-1074)}),
        iff(lt(x,pow2(var(e))),{set(e,sub(var(e),1))},
            {iff(lnot(lt(x,mul(pow2(var(e)),2))),{set(e,add(var(e),1))})})});
    return var(e);
}
static Expr negative(Expr x) {
    return lor(lt(x,0),eq(scratch::div(1,x),"-Infinity"));
}
static Expr nan(Expr x) {return eq(x,"NaN");}
static Expr infinity() {return scratch::div(1,0);}
static Expr quiet_nan() {return scratch::div(0,0);}
static Expr round_even(Expr x) {
    // Addition to 2^52 performs a round-to-nearest-even on [0,2^52).
    return sub(add(x,4503599627370496.),4503599627370496.);
}

Stmt rounded(int f,Expr dst,Expr input,bool force=false) {
    if(f<=-8 || (!force && options.float_mode==NumericMode::Ultra))return put(dst,input);
    std::string name="__scl_round_"+std::to_string(f);
    if(kernels.insert(name).second) {
        auto d=arg("D"),x=arg("X");
        Script body;
        auto a=save(abs_num(x),body);
        auto v=temp("rounded");
        Script finite;
        auto exp=exponent_of(a,finite);
        auto unit=temp("ulp");
        int bias=bias_of(f),bits=int(fraction_bits(f));
        extend(finite,{set(unit,sub(exp,bits)),iff(lt(exp,1-bias),{set(unit,1-bias-bits)}),
            set(unit,pow2(var(unit))),
            set(v,mul(round_even(scratch::div(a,var(unit))),var(unit))),
            iff(gt(var(v),std::ldexp(2.-std::ldexp(1.,-bits),bias)),{set(v,infinity())}),
            iff(lt(x,0),{set(v,mul(var(v),-1))}),put(d,var(v))});
        body.push_back(iff(lor(lor(nan(x),eq(a,0)),eq(a,"Infinity")),{put(d,x)},finite));
        project.procedure(name,{"D","X"},body);
    }
    return call(name,{dst,input});
}

// Convert IEEE memory to a binary64 register (or normalized double-double).
Script unpack_fp(int f) {
    auto d=arg("D"),p=arg("A");
    unsigned bytes=width_of(f),lower=bytes-2,bits=fraction_bits(f);
    int bias=bias_of(f);
    double split=std::ldexp(1.,bits-8*lower);
    Script body;
    auto top=save(word(add(p,lower),2),body);
    auto exponent=temp("exp"),hi=temp("high"),lo=temp("low"),k=temp("j");
    bool dd=parts(f)==2;
    extend(body,{set(exponent,floor_(scratch::div(mod(top,32768),split))),
        set(hi,mod(top,split)),set(k,lower)});
    auto consume=[&](std::string v,unsigned n) {
        if(n)body.push_back(repeat(n,{set(k,sub(var(k),1)),set(v,add(mul(var(v),256),cell(add(p,var(k)))))}));
    };
    consume(hi,std::min(lower,6u));
    if(f==-16) {
        // Split at bit 60, in the middle of byte seven. Keeping the upper
        // 52 fraction bits integral avoids losing a nibble on round trips.
        auto middle=save(cell(p,7),body);
        body.push_back(set(hi,add(mul(var(hi),16),floor_(scratch::div(middle,16)))));
        body.push_back(set(lo,mod(middle,16)));
        body.push_back(set(k,7));
        consume(lo,7);
    }
    Script special;
    auto payload=gt(var(hi),0);
    if(f==-16)payload=lor(payload,gt(var(lo),0));
    special.push_back(iff(payload,{set(hi,quiet_nan())},{set(hi,infinity())}));
    if(dd)special.push_back(set(lo,0));
    Script normal={
        set(hi,scratch::div(var(hi),std::ldexp(1.,std::min(bits,52u)))),
        iff(eq(var(exponent),0),{set(exponent,1)},{set(hi,add(var(hi),1))}),
        set(exponent,sub(var(exponent),bias))};
    if(f==-16) {
        auto tail=save(scratch::div(var(lo),std::ldexp(1.,112)),normal);
        auto sum=save(add(var(hi),tail),normal);
        if(dd)normal.push_back(set(lo,sub(tail,sub(sum,var(hi)))));
        normal.push_back(set(hi,sum));
    }
    Script scale={set(hi,mul(var(hi),pow2(var(exponent))))};
    if(dd)scale.push_back(set(lo,mul(var(lo),pow2(var(exponent)))));
    if(f==-16) {
        Script overflow={set(hi,infinity())},underflow={set(hi,0)};
        if(dd){overflow.push_back(set(lo,0));underflow.push_back(set(lo,0));}
        normal.push_back(iff(gt(var(exponent),1023),overflow,{iff(lt(var(exponent),-1074),underflow,scale)}));
    } else extend(normal,scale);
    body.push_back(iff(eq(var(exponent),2*bias+1),special,normal));
    Script negate={set(hi,mul(var(hi),-1))};
    if(dd)negate.push_back(set(lo,mul(var(lo),-1)));
    extend(body,{iff(land(gt(top,32767),lnot(nan(var(hi)))),negate),put(d,var(hi))});
    if(dd)body.push_back(put(d,var(lo),1));
    return body;
}

Script pack_fp(int f) {
    auto d=arg("D"),p=arg("A");
    unsigned n=width_of(f),bits=fraction_bits(f),lower=n-2;
    int bias=bias_of(f);
    double split=std::ldexp(1.,bits-8*lower);
    Script body;
    if(options.float_mode==NumericMode::Ultra && n<=4) {
        // Round only when observing actual bytes in ultra mode.
        body.push_back(rounded(f,d,cell(p),true));
        p=d;
    }
    auto x=save(cell(p),body),a=save(abs_num(x),body);
    auto e=temp("exp"),frac=temp("frac"),low=temp("low"),k=temp("index");
    extend(body,{set(e,0),set(frac,0)});
    if(f==-16)body.push_back(set(low,0));
    Script normal;
    auto exp=exponent_of(a,normal);
    normal.push_back(set(e,add(exp,bias)));
    unsigned highbits=std::min(bits,52u);
    const double unit=std::ldexp(1.,highbits);
    normal.push_back(iff(lt(var(e),1),
        {set(e,0),set(frac,mul(scratch::div(a,std::ldexp(1.,1-bias)),unit))},
        {set(frac,mul(sub(scratch::div(a,pow2(exp)),1),unit))}));
    if(f==-16) {
        if(parts(f)==2) {
            auto residual=save(mul(scratch::div(cell(p,1),pow2(exp)),sub(1,mul(lt(x,0),2))),normal);
            normal.push_back(set(low,mul(residual,std::ldexp(1.,112))));
            normal.push_back(iff(land(eq(var(frac),0),lt(var(low),0)),{
                set(e,sub(var(e),1)),set(frac,unit),set(low,mul(var(low),2))}));
            // Keep signed corrections separate until byte seven. Adding
            // 2^60 before extracting the low bytes would round them away.
            normal.push_back(set(low,expr("operator_round",{{"NUM",var(low)}})));
        }
    }
    body.push_back(iff(nan(x),{set(e,2*bias+1),set(frac,unit/2)},{
        iff(eq(a,"Infinity"),{set(e,2*bias+1)},{iff(gt(a,0),normal)})}));
    body.push_back(set(k,0));
    auto emit=[&](std::string v,unsigned count) {
        if(count)body.push_back(repeat(count,{put(add(d,var(k)),mod(var(v),256)),
            set(v,floor_(scratch::div(var(v),256))),set(k,add(var(k),1))}));
    };
    if(f==-16) {
        emit(low,7);
        auto middle=save(add(mul(mod(var(frac),16),16),var(low)),body);
        extend(body,{put(d,mod(middle,256),7),set(k,8),
            set(frac,add(floor_(scratch::div(var(frac),16)),floor_(scratch::div(middle,256))))});
    }
    emit(frac,std::min(lower,6u));
    auto top=save(add(add(var(frac),mul(var(e),split)),mul(negative(x),32768)),body);
    split_word(body,add(d,lower),top,2);
    return body;
}

// Error-free sum and Dekker product for finite normal operands. No FMA
// reporter is required. The exponent range remains limited to binary64.
struct Pair { Expr hi,lo; };
Pair two_sum(Expr a,Expr b,Script& body) {
    auto s=save(add(a,b),body),v=save(sub(s,a),body);
    return {s,save(add(sub(a,sub(s,v)),sub(b,v)),body)};
}
Pair two_product(Expr a,Expr b,Script& body) {
    auto p=save(mul(a,b),body);
    auto split=[&](Expr x) {
        auto c=save(mul(134217729,x),body);
        auto h=save(sub(c,sub(c,x)),body);
        return Pair{h,save(sub(x,h),body)};
    };
    auto l=split(a),r=split(b);
    auto error=add(add(sub(mul(l.hi,r.hi),p),mul(l.hi,r.lo)),add(mul(l.lo,r.hi),mul(l.lo,r.lo)));
    return {p,save(error,body)};
}
Pair dd_add(Pair a,Pair b,Script& body) {
    auto s=two_sum(a.hi,b.hi,body);
    return two_sum(s.hi,save(add(s.lo,add(a.lo,b.lo)),body),body);
}
Pair dd_mul(Pair a,Pair b,Script& body) {
    auto p=two_product(a.hi,b.hi,body);
    return two_sum(p.hi,save(add(p.lo,add(mul(a.lo,b.hi),mul(a.hi,b.lo))),body),body);
}
void float_body(const Json& i,Script& body) {
    const auto op=i.at("op").get<std::string>().substr(7);
    const auto& operands=i.at("operands");
    const auto& t=operands[0].at("type");
    auto d=arg("D"),a=arg("a0"),b=arg("a1"),c=arg("a2");
    int f=format(i.at("type")),in=format(t);
    bool dd=in==-16 && parts(in)==2;
    auto x=cell(a),y=cell(b);
    auto u=dd?cell(a,1):Expr(0),v=dd?cell(b,1):Expr(0);
    if(op=="sitofp" || op=="uitofp") {
        auto bits=bits_of(t);
        Expr val=x;
        if(bits<=32) {
            double base=std::ldexp(1.,bits);
            val=op=="sitofp"?signed_num(x,base):mod(x,base);
        } else {
            auto upper=mul(op=="sitofp"?signed_num(cell(a,1),limb):cell(a,1),limb);
            if(parts(f)==2) {
                auto pair=two_sum(upper,x,body);
                extend(body,{put(d,pair.hi),put(d,pair.lo,1)});return;
            }
            val=add(upper,x);
        }
        body.push_back(rounded(f,d,val,true));
        if(parts(f)==2)body.push_back(put(d,0,1));
        return;
    }
    if(op=="fptosi" || op=="fptoui") {
        auto n=save(trunc_num(x),body);
        if(dd) {
            auto residual=save(add(sub(x,n),u),body);
            n=save(add(n,trunc_num(residual)),body);
            n=save(sub(n,mul(sub(gt(x,0),lt(x,0)),lt(mul(x,sub(residual,trunc_num(residual))),0))),body);
        }
        auto bits=bits_of(i.at("type"));
        body.push_back(put(d,mod(n,std::ldexp(1.,std::min(32u,bits)))));
        if(bits==64)body.push_back(put(d,mod(floor_(scratch::div(n,limb)),limb),1));
        return;
    }
    if(op=="fcmp") {
        const std::string pred=i.at("predicate");
        auto un=lor(nan(x),nan(y));
        Expr condition;
        if(pred=="false" || pred=="true"){body.push_back(put(d,pred=="true"?1:0));return;}
        if(pred=="ord" || pred=="uno")condition=pred=="ord"?lnot(un):un;
        else {
            auto cmp=pred.substr(1);
            auto test=[&](Expr l,Expr r) {
                return cmp=="eq" || cmp=="ne"?eq(l,r):cmp=="gt" || cmp=="le"?gt(l,r):lt(l,r);
            };
            condition=test(x,y);
            if(dd)condition=(cmp=="eq" || cmp=="ne")?land(condition,eq(u,v)):lor(condition,land(eq(x,y),test(u,v)));
            if(cmp=="ne" || cmp=="le" || cmp=="ge")condition=lnot(condition);
            condition=pred[0]=='u'?lor(un,condition):land(lnot(un),condition);
        }
        body.push_back(put(d,mul(condition,1)));return;
    }
    if(starts(op,"min") || starts(op,"max")) {
        bool minimum=starts(op,"min"),propagate=op=="minimum" || op=="maximum";
        auto choose=minimum?lt(x,y):gt(x,y);
        auto tie=minimum?negative(x):negative(y);
        if(dd)tie=lor(minimum?lt(u,v):gt(u,v),land(eq(u,v),tie));
        choose=lor(choose,land(eq(x,y),tie));
        choose=lor(nan(propagate?x:y),land(lnot(nan(propagate?y:x)),choose));
        body.push_back(iff(choose,{slot_memory.copy(d,a,parts(f))},{slot_memory.copy(d,b,parts(f))}));return;
    }
    if(op=="fptrunc" || op=="fpext") {
        body.push_back(rounded(f,d,x,op=="fptrunc"));
        if(parts(f)==2)body.push_back(put(d,0,1));
        return;
    }
    Script calc;
    Expr result,tail=0;
    if(dd && (op=="fadd" || op=="fsub" || op=="fmul" || op=="fdiv" || op=="fma" || op=="fmuladd")) {
        Pair r;
        if(op=="fadd" || op=="fsub")r=dd_add({x,u},op=="fsub"?Pair{mul(y,-1),mul(v,-1)}:Pair{y,v},calc);
        else if(op=="fdiv") {
            auto q=save(scratch::div(x,y),calc);
            auto product=dd_mul({q,0},{y,v},calc);
            auto remainder=dd_add({x,u},{mul(product.hi,-1),mul(product.lo,-1)},calc);
            r=two_sum(q,scratch::div(remainder.hi,y),calc);
        } else {
            r=dd_mul({x,u},{y,v},calc);
            if(op!="fmul")r=dd_add(r,{cell(c),cell(c,1)},calc);
        }
        result=r.hi;tail=r.lo;
    } else if(op=="fadd")result=add(x,y);
    else if(op=="fsub")result=sub(x,y);
    else if(op=="fmul")result=mul(x,y);
    else if(op=="fdiv")result=scratch::div(x,y);
    else if(op=="frem") {
        result=mul(mod(abs_num(x),abs_num(y)),sub(1,mul(lt(x,0),2)));
    } else if(op=="fneg"){result=mul(x,-1);tail=mul(u,-1);}
    else if(op=="fabs"){result=abs_num(x);tail=mul(u,sub(1,mul(lt(x,0),2)));}
    else if(op=="sqrt")result=math_fn("sqrt",x);
    else if(op=="floor")result=floor_(x);
    else if(op=="ceil")result=math_fn("ceiling",x);
    else if(op=="trunc")result=mul(floor_(abs_num(x)),sub(1,mul(negative(x),2)));
    else if(op=="fma" && f==-8) {
        auto r=dd_add(two_product(x,y,calc),{cell(c),0},calc);
        result=r.hi;
    }
    else if(op=="fma" || op=="fmuladd")result=add(mul(x,y),cell(c));
    else error("unknown native floating operation "+op);
    if(op=="fneg" || op=="fabs")calc.push_back(put(d,result));
    else calc.push_back(rounded(f,d,result));
    Script special={put(d,quiet_nan())};
    if(dd){calc.push_back(put(d,tail,1));special.push_back(put(d,0,1));}
    auto invalid=nan(x);
    if(operands.size()>1)invalid=lor(invalid,nan(y));
    if(operands.size()>2)invalid=lor(invalid,nan(cell(c)));
    body.push_back(iff(invalid,special,calc));
}
