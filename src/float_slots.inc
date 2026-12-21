// Included inside Compiler. Vector temporaries occupy one scalar slot per
// operand, even for packed i1 masks and non-byte-aligned integers.
void float_lane(bool insert,const Json& vector,Expr scalar,Expr index,Script& out) {
    const auto width=bits_of(vector.at("type").at("element"));
    auto base=operand_slot(vector,out);
    if(width%8) {
        if(!insert)out.push_back(slot_memory.fill(scalar,0,(width+7)/8));
        packed_element(insert,base,scalar,index,width,out);
    } else {
        auto element=add(base,mul(index,width/8));
        if(insert)slot_copy(element,scalar,width/8,out);
        else slot_copy(scalar,element,width/8,out);
    }
}

// An integer of arbitrary length never passes through a Scratch number.
// One native register holds at most the 53 significant bits of a double.
// "split" is the place of the lowest exponent bit in the top two bytes.
Script integer_to_float() {
    const auto k=temp(),low=temp(),negative=temp(),byte=temp(),bit=temp();
    const auto length=temp(),mantissa=temp(),guard=temp(),sticky=temp(),exponent=temp();
    auto src=arg("A"),dest=arg("D"),bytes=arg("n"),bias=arg("bias"),unit=arg("unit");
    auto digit=item(MEMORY,add(src,var(k)));
    Script body={
        set(negative,0),set(low,0),
        iff(land(eq(arg("signed"),1),gt(item(MEMORY,sub(add(src,bytes),1)),sub(arg("sign"),1))),{
            set(negative,1),
            // The sign bit guarantees a nonzero byte. In the magnitude,
            // negate that first byte, complement higher bytes, leave lower zeros.
            until(lnot(eq(item(MEMORY,add(src,var(low))),0)),{set(low,add(var(low),1))})
        }),
        set(k,bytes),set(length,0),set(mantissa,0),set(guard,0),set(sticky,0)
    };
    Script consume={
        set(bit,floor_(scratch::div(var(byte),128))),
        set(byte,mod(mul(var(byte),2),256)),
        iff(lor(gt(var(length),0),eq(var(bit),1)),{
            set(length,add(var(length),1)),
            iff(lt(var(mantissa),unit),
                {set(mantissa,add(mul(var(mantissa),2),var(bit)))},
                {iff(eq(var(length),add(arg("precision"),1)),
                    {set(guard,var(bit))},{iff(eq(var(bit),1),{set(sticky,1)})})})
        })
    };
    body.push_back(repeat(bytes,{
        set(k,sub(var(k),1)),set(byte,digit),
        iff(eq(var(negative),1),{
            iff(gt(var(k),var(low)),{set(byte,sub(255,var(byte)))},
                {set(byte,mod(sub(0,var(byte)),256))})
        }),
        iff(eq(var(k),sub(bytes,1)),{set(byte,mod(var(byte),mul(arg("sign"),2)))}),
        iff(lor(gt(var(length),0),gt(var(byte),0)),{repeat(8,consume)})
    }));
    extend(body,{
        set(exponent,0),
        iff(gt(var(length),0),{
            set(exponent,add(sub(var(length),1),bias)),
            until(lnot(lt(var(mantissa),unit)),{set(mantissa,mul(var(mantissa),2))}),
            iff(land(eq(var(guard),1),lor(eq(var(sticky),1),eq(mod(var(mantissa),2),1))),
                {set(mantissa,add(var(mantissa),1))}),
            iff(eq(var(mantissa),mul(unit,2)),{set(exponent,add(var(exponent),1))}),
            set(mantissa,mod(var(mantissa),unit)),
            iff(gt(var(exponent),mul(bias,2)),{
                set(exponent,add(mul(bias,2),1)),set(mantissa,0)})
        }),
        set(k,0),
        repeat(arg("lower"),{
            replace(MEMORY,add(dest,var(k)),mod(var(mantissa),256)),
            set(mantissa,floor_(scratch::div(var(mantissa),256))),set(k,add(var(k),1))
        }),
        set(byte,add(var(mantissa),mul(var(exponent),arg("split")))),
        replace(MEMORY,add(dest,var(k)),mod(var(byte),256)),
        replace(MEMORY,add(add(dest,var(k)),1),add(floor_(scratch::div(var(byte),256)),mul(var(negative),128)))
    });
    return body;
}

Script float_to_integer() {
    auto k=temp(),mantissa=temp(),shift=temp(),pad=temp();
    auto src=arg("A"),dest=arg("D"),bytes=arg("n"),upper=add(src,arg("lower"));
    Script body;
    auto top=save(add(item(MEMORY,upper),mul(item(MEMORY,add(upper,1)),256)),body);
    auto exp=save(sub(floor_(scratch::div(mod(top,32768),arg("split"))),arg("bias")),body);
    auto limit=sub(arg("bits"),arg("signed"));
    auto last=sub(add(dest,bytes),1);
    auto negative=gt(top,32767);
    // For saturating conversions, NaN maps to zero. An exponent at the
    // signed boundary includes the one exact negative minimum.
    auto fraction=temp();
    extend(body,{
        set(mantissa,0),set(pad,0),set(fraction,0),
        iff(lnot(lt(exp,0)),{
            set(k,arg("lower")),set(mantissa,mod(top,arg("split"))),
            repeat(arg("lower"),{
                set(k,sub(var(k),1)),
                set(mantissa,add(mul(var(mantissa),256),item(MEMORY,add(src,var(k)))))
            }),
            set(fraction,var(mantissa)),
            set(mantissa,add(var(mantissa),arg("unit"))),
            set(shift,sub(add(exp,1),arg("precision"))),
            // Drop fractional bits before applying the sign (toward zero).
            // Positive shifts become byte padding and at most seven doublings.
            iff(lt(var(shift),0),{
                repeat(sub(0,var(shift)),{set(mantissa,floor_(scratch::div(var(mantissa),2)))})
            },{
                set(pad,floor_(scratch::div(var(shift),8))),
                repeat(mod(var(shift),8),{set(mantissa,mul(var(mantissa),2))})
            }),
            iff(land(eq(arg("signed"),1),gt(top,32767)),{set(mantissa,sub(0,var(mantissa)))})
        }),
        set(k,0),
        repeat(bytes,{
            iff(lt(var(k),var(pad)),{replace(MEMORY,add(dest,var(k)),0)},{
                replace(MEMORY,add(dest,var(k)),mod(var(mantissa),256)),
                set(mantissa,floor_(scratch::div(var(mantissa),256)))
            }),
            set(k,add(var(k),1))
        }),
        replace(MEMORY,last,mod(item(MEMORY,last),mul(arg("sign"),2))),
        iff(eq(arg("sat"),1),{
            iff(lor(land(negative,eq(arg("signed"),0)),
                    land(gt(exp,arg("bias")),lnot(eq(var(fraction),0)))),
                {slot_memory.fill(dest,0,bytes)},{
                    iff(lor(gt(exp,arg("bias")),lnot(lt(exp,limit))),{
                        iff(negative,{
                            slot_memory.fill(dest,0,bytes),replace(MEMORY,last,arg("sign"))
                        },{
                            slot_memory.fill(dest,255,bytes),
                            replace(MEMORY,last,sub(mul(arg("sign"),sub(2,arg("signed"))),1))
                        })
                    })
                })
        })
    });
    return body;
}

void float_conversion(const Json& i,Script& out) {
    const bool to_fp=i.at("op")=="int.to.fp";
    const auto& input=i.at("operands")[0];
    const auto& fp=to_fp?i.at("type"):input.at("type");
    const auto& integer=to_fp?input.at("type"):i.at("type");
    const unsigned width=bits_of(fp),bits=bits_of(integer);
    const unsigned fraction=width==64?52:width==32?23:fp.value("format","")=="bfloat"?7:10;
    const unsigned bias=(1u<<(width-fraction-2))-1;
    const std::string name=to_fp?"__scl_int_to_fp":"__scl_fp_to_int";
    std::vector<std::string> parameters={"D","A","n","signed","sign","precision","unit","bias","lower","split"};
    std::vector<Expr> args={address_of(i.at("id")),operand_slot(input,out),size_of(integer),
        i.at("signed").get<bool>()?1:0,1u<<((bits-1)%8),fraction+1,std::ldexp(1.0,fraction),
        bias,width/8-2,1u<<(fraction-(width/8-2)*8)};
    if(!to_fp) {
        parameters.insert(parameters.end(),{"sat","bits"});
        args.insert(args.end(),{i.value("saturate",false)?1:0,bits});
    }
    if(kernels.insert(name).second)
        project.procedure(name,parameters,to_fp?integer_to_float():float_to_integer());
    out.push_back(call(name,args));
}
