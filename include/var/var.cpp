#include <var/var.hpp>
namespace scratch::var_detail {
void assign_double(unsigned destination, const double& source) {
    asm volatile(
        "data_setvariableto VARIABLE=\"__scl_var_bridge_high\" VALUE=(data_itemoflist LIST=\"__scl_memory\" INDEX=(operator_add NUM1=%1 NUM2=7));"
        "data_setvariableto VARIABLE=\"__scl_var_bridge_low\" VALUE=(data_itemoflist LIST=\"__scl_memory\" INDEX=(operator_add NUM1=%1 NUM2=6));"
        "data_setvariableto VARIABLE=\"__scl_var_bridge_sign\" VALUE=(operator_mathop OPERATOR=\"floor\" NUM=(operator_divide NUM1=(data_variable VARIABLE=\"__scl_var_bridge_high\") NUM2=128));"
        "data_setvariableto VARIABLE=\"__scl_var_bridge_exponent\" VALUE=(operator_add NUM1=(operator_multiply NUM1=(operator_mod NUM1=(data_variable VARIABLE=\"__scl_var_bridge_high\") NUM2=128) NUM2=16) NUM2=(operator_mathop OPERATOR=\"floor\" NUM=(operator_divide NUM1=(data_variable VARIABLE=\"__scl_var_bridge_low\") NUM2=16)));"
        "data_setvariableto VARIABLE=\"__scl_var_bridge_fraction\" VALUE=(operator_mod NUM1=(data_variable VARIABLE=\"__scl_var_bridge_low\") NUM2=16);"
        "data_setvariableto VARIABLE=\"__scl_var_bridge_fraction\" VALUE=(operator_add NUM1=(operator_multiply NUM1=(data_variable VARIABLE=\"__scl_var_bridge_fraction\") NUM2=256) NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=(operator_add NUM1=%1 NUM2=5)));"
        "data_setvariableto VARIABLE=\"__scl_var_bridge_fraction\" VALUE=(operator_add NUM1=(operator_multiply NUM1=(data_variable VARIABLE=\"__scl_var_bridge_fraction\") NUM2=256) NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=(operator_add NUM1=%1 NUM2=4)));"
        "data_setvariableto VARIABLE=\"__scl_var_bridge_fraction\" VALUE=(operator_add NUM1=(operator_multiply NUM1=(data_variable VARIABLE=\"__scl_var_bridge_fraction\") NUM2=256) NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=(operator_add NUM1=%1 NUM2=3)));"
        "data_setvariableto VARIABLE=\"__scl_var_bridge_fraction\" VALUE=(operator_add NUM1=(operator_multiply NUM1=(data_variable VARIABLE=\"__scl_var_bridge_fraction\") NUM2=256) NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=(operator_add NUM1=%1 NUM2=2)));"
        "data_setvariableto VARIABLE=\"__scl_var_bridge_fraction\" VALUE=(operator_add NUM1=(operator_multiply NUM1=(data_variable VARIABLE=\"__scl_var_bridge_fraction\") NUM2=256) NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=(operator_add NUM1=%1 NUM2=1)));"
        "data_setvariableto VARIABLE=\"__scl_var_bridge_fraction\" VALUE=(operator_add NUM1=(operator_multiply NUM1=(data_variable VARIABLE=\"__scl_var_bridge_fraction\") NUM2=256) NUM2=(data_itemoflist LIST=\"__scl_memory\" INDEX=(operator_add NUM1=%1 NUM2=0)));"
        "control_if_else CONDITION=(operator_equals OPERAND1=(data_variable VARIABLE=\"__scl_var_bridge_exponent\") OPERAND2=2047) SUBSTACK %{control_if_else CONDITION=(operator_equals OPERAND1=(data_variable VARIABLE=\"__scl_var_bridge_fraction\") OPERAND2=0) SUBSTACK %{data_setvariableto VARIABLE=\"__scl_var_bridge_value\" VALUE=(operator_divide NUM1=1 NUM2=0);"
        "%} SUBSTACK2 %{data_setvariableto VARIABLE=\"__scl_var_bridge_value\" VALUE=(operator_divide NUM1=0 NUM2=0);"
        "%};"
        "%} SUBSTACK2 %{data_setvariableto VARIABLE=\"__scl_var_bridge_value\" VALUE=(operator_divide NUM1=(data_variable VARIABLE=\"__scl_var_bridge_fraction\") NUM2=4503599627370496);"
        "control_if_else CONDITION=(operator_equals OPERAND1=(data_variable VARIABLE=\"__scl_var_bridge_exponent\") OPERAND2=0) SUBSTACK %{data_setvariableto VARIABLE=\"__scl_var_bridge_exponent\" VALUE=-1022;"
        "%} SUBSTACK2 %{data_setvariableto VARIABLE=\"__scl_var_bridge_value\" VALUE=(operator_add NUM1=(data_variable VARIABLE=\"__scl_var_bridge_value\") NUM2=1);"
        "data_setvariableto VARIABLE=\"__scl_var_bridge_exponent\" VALUE=(operator_subtract NUM1=(data_variable VARIABLE=\"__scl_var_bridge_exponent\") NUM2=1023);"
        "%};"
        "control_if_else CONDITION=(operator_lt OPERAND1=(data_variable VARIABLE=\"__scl_var_bridge_exponent\") OPERAND2=0) SUBSTACK %{ control_repeat TIMES=(operator_subtract NUM1=0 NUM2=(data_variable VARIABLE=\"__scl_var_bridge_exponent\")) SUBSTACK %{data_setvariableto VARIABLE=\"__scl_var_bridge_value\" VALUE=(operator_divide NUM1=(data_variable VARIABLE=\"__scl_var_bridge_value\") NUM2=2);"
        "%};"
        " %} SUBSTACK2 %{ control_repeat TIMES=(data_variable VARIABLE=\"__scl_var_bridge_exponent\") SUBSTACK %{data_setvariableto VARIABLE=\"__scl_var_bridge_value\" VALUE=(operator_multiply NUM1=(data_variable VARIABLE=\"__scl_var_bridge_value\") NUM2=2);"
        "%};"
        " %};"
        " %};"
        "control_if CONDITION=(operator_equals OPERAND1=(data_variable VARIABLE=\"__scl_var_bridge_sign\") OPERAND2=1) SUBSTACK %{data_setvariableto VARIABLE=\"__scl_var_bridge_value\" VALUE=(operator_multiply NUM1=(data_variable VARIABLE=\"__scl_var_bridge_value\") NUM2=-1);"
        "%};"
        "data_replaceitemoflist LIST=\"__scl_memory\" INDEX=%0 ITEM=(data_variable VARIABLE=\"__scl_var_bridge_value\")"
        : : "r"(destination), "r"(static_cast<unsigned>(reinterpret_cast<std::uintptr_t>(&source))) : "memory");
}
}
