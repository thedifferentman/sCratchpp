#include "scratch/float_lower.hpp"
#include <algorithm>
#include <cstdint>
#include <set>
#include <utility>

namespace scratch {
namespace {

Json int_type(unsigned bits) {
    unsigned bytes = (bits + 7) / 8;
    unsigned align = 1;
    while (align < bytes && align < 8) align *= 2;
    return {{"kind", "int"}, {"bits", bits}, {"size", bytes},
            {"alloc_size", ((bytes + align - 1) / align) * align}, {"align", align}};
}

Json constant(unsigned bits, uint64_t value) {
    Json bytes = Json::array();
    for (unsigned i = 0; i < (bits + 7) / 8; ++i)
        bytes.push_back(static_cast<unsigned>((value >> (i * 8)) & 255));
    return {{"kind", "bytes"}, {"type", int_type(bits)}, {"bytes", bytes}};
}

std::string operation(const Json& instruction) {
    const std::string opcode = instruction.value("op", "");
    static const std::set<std::string> direct = {
        "fadd", "fsub", "fmul", "fdiv", "frem", "fneg", "fcmp",
        "sitofp", "uitofp", "fptosi", "fptoui", "fptrunc", "fpext"};
    if (direct.count(opcode)) return opcode;
    if (opcode == "atomicrmw") return instruction.value("fp_op", "");
    if (opcode != "call" || !instruction.contains("callee")) return {};
    const auto& callee = instruction.at("callee");
    if (callee.value("kind", "") != "symbol") return {};
    const auto name = callee.value("name", "");
    const std::string reduction = "llvm.vector.reduce.";
    if (name.rfind(reduction + "f", 0) == 0)
        return name.substr(5, name.find('.', reduction.size()) - 5);
    static const std::vector<std::string> intrinsic = {
        "fptosi.sat", "fptoui.sat", "lround", "llround", "lrint", "llrint", "sincos", "frexp", "modf",
        "fma", "fmuladd", "sqrt", "fabs", "copysign", "minnum", "maxnum",
        "minimum", "maximum", "minimumnum", "maximumnum",
        "ceil", "floor", "trunc", "round", "roundeven", "rint", "nearbyint", "is.fpclass"};
    for (const auto& kind : intrinsic)
        if (name.rfind("llvm." + kind + ".", 0) == 0) return kind;
    const auto kind = name.substr(0, name.find('.', 5));
    static const std::set<std::string> math = {
        "llvm.sin", "llvm.cos", "llvm.tan", "llvm.asin", "llvm.acos", "llvm.atan",
        "llvm.atan2", "llvm.sinh", "llvm.cosh", "llvm.tanh", "llvm.exp", "llvm.exp2",
        "llvm.exp10", "llvm.log", "llvm.log2", "llvm.log10", "llvm.pow", "llvm.powi", "llvm.ldexp"};
    if (math.count(kind)) return "math." + kind.substr(5);
    return {};
}

class FloatLowering {
    Json module_;
    bool native_;
    std::set<std::string> observed_bits_;
    Json* output_ = nullptr;
    Json pointer_;
    std::set<std::string> used_ids_;
    std::set<std::string> dependencies_;
    uint64_t serial_ = 0;
    std::string function_, block_, instruction_;

    [[noreturn]] void fail(const std::string& message) const {
        throw Error("function '" + function_ + "', block '" + block_ +
                    "', instruction '" + instruction_ + "': " + message);
    }

    std::string fresh() {
        std::string name;
        do { name = "__fp" + std::to_string(serial_++); } while (used_ids_.count(name));
        used_ids_.insert(name);
        return name;
    }

    Json emit(const std::string& op, const Json& type, const Json& operands,
              Json extra = Json::object(), std::string id = {}) {
        if (id.empty()) id = fresh();
        Json inst = {{"id", id}, {"op", op}, {"type", type}, {"operands", operands}};
        for (auto it = extra.begin(); it != extra.end(); ++it) inst[it.key()] = it.value();
        output_->push_back(std::move(inst));
        return {{"kind", "ref"}, {"id", id}, {"type", type}};
    }

    Json runtime_call(const std::string& name, const Json& result, const Json& args) {
        dependencies_.insert(name);
        Json attributes = Json::array();
        for (size_t i = 0; i < args.size(); ++i) attributes.push_back(Json::object());
        return emit("call", result, args,
                    {{"callee", {{"kind", "symbol"}, {"name", name},
                                 {"symbol_kind", "function"}, {"addend", 0}, {"type", pointer_}}},
                     {"arg_attrs", attributes}, {"attrs", Json::object()},
                     {"return_attrs", Json::object()}, {"tail_kind", "none"},
                     {"tail", false}, {"vararg", false}, {"calling_convention", 0}});
    }

    Json call(const std::string& name, unsigned bits, const Json& args) {
        return runtime_call(name, int_type(bits), args);
    }

    static bool bfloat(const Json& type) { return type.value("format", "") == "bfloat"; }

    unsigned float_bits(const Json& type) const {
        const auto bits = type.value("bits", 0u);
        if (type.value("kind", "") != "float" ||
            !(bits == 32 || bits == 64 || (bits == 16 && (bfloat(type) || type.value("format", "") == "half"))))
            fail("unsupported floating format '" + type.value("format", type.value("kind", "")) +
                 "'; supported formats are half, bfloat, float and double");
        return bits;
    }

    Json bit_pattern(const Json& operand) {
        unsigned bits = float_bits(operand.at("type"));
        // Constants already carry exact bytes; retyping them is a constant
        // bitcast and avoids a redundant runtime instruction.
        if (operand.value("kind", "") == "bytes" || operand.value("kind", "") == "zero" ||
            operand.value("kind", "") == "undef" || operand.value("kind", "") == "poison") {
            Json result = operand;
            result["type"] = int_type(bits);
            return result;
        }
        return emit("bitcast", int_type(bits), Json::array({operand}));
    }

    Json binary(const std::string& op, const Json& a, const Json& b) {
        return emit(op, a.at("type"), Json::array({a, b}));
    }

    Json negate_bool(const Json& a) { return binary("xor", a, constant(1, 1)); }

    Json boolean_call(const std::string& name, const Json& args) {
        auto result = call(name, 32, args);
        return emit("trunc", int_type(1), Json::array({result}));
    }

    Json choose(const Json& condition, const Json& yes, const Json& no) {
        return emit("select", yes.at("type"), Json::array({condition, yes, no}));
    }

    Json comparison(const std::string& predicate, unsigned bits, const Json& a, const Json& b) {
        auto cmp = [&](const std::string& op, bool reverse = false) {
            return boolean_call("__sclr_f" + std::to_string(bits) + "_" + op,
                                reverse ? Json::array({b, a}) : Json::array({a, b}));
        };
        auto unordered = [&] {
            const auto name = "__sclr_f" + std::to_string(bits) + "_isnan";
            auto aa = boolean_call(name, Json::array({a}));
            auto bb = boolean_call(name, Json::array({b}));
            return binary("or", aa, bb);
        };
        if (predicate == "false") return constant(1, 0);
        if (predicate == "true") return constant(1, 1);
        if (predicate == "oeq") return cmp("eq");
        if (predicate == "olt") return cmp("lt");
        if (predicate == "ole") return cmp("le");
        if (predicate == "ogt") return cmp("lt", true);
        if (predicate == "oge") return cmp("le", true);
        if (predicate == "uno") return unordered();
        if (predicate == "ord") return negate_bool(unordered());
        if (predicate == "une") return negate_bool(cmp("eq"));
        if (predicate == "ugt") return negate_bool(cmp("le"));
        if (predicate == "uge") return negate_bool(cmp("lt"));
        if (predicate == "ult") return negate_bool(cmp("le", true));
        if (predicate == "ule") return negate_bool(cmp("lt", true));
        if (predicate == "ueq") {
            auto equal = cmp("eq");
            return binary("or", equal, unordered());
        }
        if (predicate == "one") {
            auto different = negate_bool(cmp("eq"));
            return binary("and", different, negate_bool(unordered()));
        }
        fail("unknown fcmp predicate '" + predicate + "'");
    }

    Json minmax(const std::string& op, unsigned bits, const Json& a, const Json& b) {
        const bool minimum = op.rfind("min", 0) == 0;
        const bool propagate = op == "minimum" || op == "maximum";
        auto less = comparison("olt", bits, a, b);
        auto equal = comparison("oeq", bits, a, b);
        auto unequal = minimum ? choose(less, a, b) : choose(less, b, a);
        // Equal nonzero numbers have identical encodings. For +/-0, OR picks
        // -0 for minimum and AND picks +0 for maximum, in either argument order.
        auto tied = binary(minimum ? "or" : "and", a, b);
        auto numeric = choose(equal, tied, unequal);
        const auto name = "__sclr_f" + std::to_string(bits) + "_isnan";
        auto a_nan = boolean_call(name, Json::array({a}));
        auto b_nan = boolean_call(name, Json::array({b}));
        auto qnan = constant(bits, bits == 16 ? 0x7e00 : bits == 32 ? UINT64_C(0x7fc00000) : UINT64_C(0x7ff8000000000000));
        if (propagate) return choose(binary("or", a_nan, b_nan), qnan, numeric);
        // minnum/maxnum permit treating sNaN as qNaN. minimumnum/maximumnum
        // require that choice. Both-NaN results are explicitly quieted.
        auto when_a_nan = choose(b_nan, qnan, b);
        auto when_a_number = choose(b_nan, a, numeric);
        return choose(a_nan, when_a_nan, when_a_number);
    }

    Json scalar(const Json& instruction, const std::string& op, const Json& args, const Json& result_type) {
        if (native_) {
            static const std::set<std::string> arithmetic = {
                "fadd","fsub","fmul","fdiv","fneg","frem","fcmp","fptrunc","fpext",
                "fptosi","fptoui","sitofp","uitofp","sqrt","fabs","floor","ceil","trunc",
                "fma","fmuladd","minnum","maxnum","minimum","maximum","minimumnum","maximumnum"};
            auto supported = [](const Json& t) {
                unsigned n=t.value("bits",0u);
                if(t.at("kind")=="int")return n==1 || n==8 || n==16 || n==32 || n==64;
                return t.at("kind")=="float" && (n==16 || n==32 || n==64 || t.value("format","")=="fp128");
            };
            // Sign changes and integral rounding have payload-preserving
            // byte implementations. Keep them when the bits are observed.
            const bool use_bits=observed_bits_.count(instruction_) && result_type.value("bits",0u)<=64 &&
                (op=="fneg" || op=="fabs" || op=="ceil" || op=="floor" || op=="trunc");
            if (!use_bits && arithmetic.count(op) && supported(result_type) &&
                std::all_of(args.begin(),args.end(),[&](const Json& a){return supported(a.at("type"));}))
                return emit("native."+op,result_type,args,{{"predicate",instruction.value("predicate","")}});
        }
        static const Json f32 = {{"kind","float"},{"format","float"},{"bits",32},{"size",4},{"alloc_size",4},{"align",4}};
        static const Json f64 = {{"kind","float"},{"format","double"},{"bits",64},{"size",8},{"alloc_size",8},{"align",8}};
        auto convert = [&](const Json& value, const Json& type) {
            if (value.at("type").at("bits") == type.at("bits")) return value;
            return scalar(instruction, type == f64 ? "fpext" : "fptrunc", Json::array({value}), type);
        };
        if (op == "lround" || op == "llround" || op == "lrint" || op == "llrint") {
            auto rounded = scalar(instruction, op.find("round") == std::string::npos ? "rint" : "round",
                                  args, args.at(0).at("type"));
            return scalar(instruction, "fptosi", Json::array({rounded}), result_type);
        }
        if (op == "math.exponent") {
            auto e = runtime_call("__sclr_math_exponent", int_type(32), Json::array({convert(args[0], f64)}));
            const unsigned width = result_type.at("bits");
            return width == 32 ? e : emit(width < 32 ? "trunc" : "sext", result_type, Json::array({e}));
        }
        if (op.rfind("math.", 0) == 0) {
            const auto name = op.substr(5);
            const bool exponent = name == "powi" || name == "ldexp";
            const bool binary_math = exponent || name == "atan2" || name == "pow";
            if (args.size() != (binary_math ? 2u : 1u)) fail("invalid argument count for " + name);
            float_bits(result_type);
            Json parameters = Json::array({convert(args[0], f64)});
            if (exponent) {
                const unsigned bits = args.at(1).at("type").at("bits");
                const unsigned expected = name == "powi" ? 64 : 32;
                if (bits > expected) fail(name + " exponent exceeds i" + std::to_string(expected));
                parameters.push_back(bits == expected ? args[1] :
                    emit("sext", int_type(expected), Json::array({args[1]})));
            } else if (binary_math) parameters.push_back(convert(args[1], f64));
            auto value = runtime_call("__sclr_math_" + (name == "ldexp" ? "scalbn" : name), f64, parameters);
            return convert(value, result_type);
        }
        if (op == "sitofp" || op == "uitofp") {
            unsigned bits = float_bits(result_type);
            unsigned source = args.at(0).at("type").at("bits");
            if (args.at(0).at("type").value("kind", "") != "int" || !source)
                fail("integer-to-float conversion requires a nonempty integer");
            if (source > 64 || bfloat(result_type))
                return emit("int.to.fp", result_type, args, {{"signed", op == "sitofp"}});
            unsigned promoted = source <= 32 ? 32 : 64;
            Json argument = args.at(0);
            if (source != promoted)
                argument = emit(op == "sitofp" ? "sext" : "zext", int_type(promoted), Json::array({argument}));
            const std::string prefix = op == "sitofp" ? "i" : "u";
            auto raw = call("__sclr_" + prefix + std::to_string(promoted) + "_to_f" + std::to_string(bits),
                            bits, Json::array({argument}));
            return emit("bitcast", result_type, Json::array({raw}));
        }

        if (args.empty()) fail("floating operation without operands");
        unsigned bits = float_bits(args.at(0).at("type"));
        const bool bf = bfloat(args.at(0).at("type"));
        if (op == "fptosi.sat" || op == "fptoui.sat" ||
            ((op == "fptosi" || op == "fptoui") && result_type.value("bits",0u) > 64))
            return emit("fp.to.int", result_type, args, {{"signed",op.rfind("fptosi",0)==0},
                                                        {"saturate",op.find(".sat")!=std::string::npos}});
        if (bf && op != "is.fpclass" && op != "fabs" && op != "fneg" && op != "copysign" &&
            op != "fadd" && op != "fsub" && op != "fmul" && op != "fdiv" &&
            op != "sqrt" && op != "fma" && op != "fmuladd") {
            Json widened = Json::array();
            for (const auto& arg : args) {
                auto raw = emit("zext", int_type(32), Json::array({bit_pattern(arg)}));
                auto shifted = binary("shl", raw, constant(32, 16));
                widened.push_back(emit("bitcast", f32, Json::array({shifted})));
            }
            if (op == "fpext" && float_bits(result_type) == 32) return widened[0];
            if (!bfloat(result_type)) return scalar(instruction, op, widened, result_type);
            // Remainder, integral rounding and min/max have exact f32 intermediates.
            return convert(scalar(instruction, op, widened, f32), result_type);
        }
        const auto prefix = bf ? std::string("__sclr_bf16_") : "__sclr_f" + std::to_string(bits) + "_";
        auto a = bit_pattern(args.at(0));
        if (op == "is.fpclass") {
            if (args.size() != 2 || result_type != int_type(1))
                fail("is.fpclass requires a float operand, an immediate mask and i1 result");
            const auto& mask_arg = args.at(1);
            uint64_t mask = 0;
            if (mask_arg.value("kind", "") == "bytes") {
                const auto& bytes = mask_arg.at("bytes");
                if (bytes.size() != 4) fail("is.fpclass mask must be i32");
                for (unsigned i = 0; i < 4; ++i) mask |= uint64_t(bytes[i].get<unsigned>()) << (8 * i);
            } else if (mask_arg.value("kind", "") != "zero") {
                fail("is.fpclass mask must be a constant integer");
            }
            if (mask > 1023) fail("is.fpclass mask contains unsupported class bits");
            if (!mask || mask == 1023) return constant(1, mask != 0);
            const unsigned fraction_bits = bf ? 7 : bits == 16 ? 10 : bits == 32 ? 23 : 52;
            const uint64_t fraction_mask = (UINT64_C(1) << fraction_bits) - 1;
            const uint64_t exponent_mask = ((UINT64_C(1) << (bits - 1)) - 1) ^ fraction_mask;
            auto cmp = [&](const std::string& predicate, const Json& left, const Json& right) {
                return emit("icmp", int_type(1), Json::array({left, right}), {{"predicate", predicate}});
            };
            auto exponent = binary("and", a, constant(bits, exponent_mask));
            auto fraction = binary("and", a, constant(bits, fraction_mask));
            auto negative = cmp("slt", a, constant(bits, 0));
            auto exponent_zero = cmp("eq", exponent, constant(bits, 0));
            auto exponent_full = cmp("eq", exponent, constant(bits, exponent_mask));
            auto fraction_zero = cmp("eq", fraction, constant(bits, 0));
            auto nan = binary("and", exponent_full, negate_bool(fraction_zero));
            Json result = constant(1, 0);
            auto append = [&](const Json& condition) { result = binary("or", result, condition); };
            if ((mask & 3) == 3) append(nan);
            else if (mask & 3) {
                auto quiet = cmp("ne", binary("and", a, constant(bits, UINT64_C(1) << (fraction_bits - 1))), constant(bits, 0));
                append(binary("and", nan, (mask & 2) ? quiet : negate_bool(quiet)));
            }
            // IEEE bit tests neither quiet signaling NaNs nor call SoftFloat.
            auto signed_class = [&](unsigned neg_bit, unsigned pos_bit, const Json& condition) {
                if ((mask & neg_bit) && (mask & pos_bit)) append(condition);
                else if (mask & (neg_bit | pos_bit))
                    append(binary("and", condition, (mask & neg_bit) ? negative : negate_bool(negative)));
            };
            if (mask & (4 | 512)) signed_class(4, 512, binary("and", exponent_full, fraction_zero));
            if (mask & (8 | 256)) signed_class(8, 256, negate_bool(binary("or", exponent_zero, exponent_full)));
            if (mask & (16 | 128)) signed_class(16, 128, binary("and", exponent_zero, negate_bool(fraction_zero)));
            if (mask & (32 | 64)) signed_class(32, 64, binary("and", exponent_zero, fraction_zero));
            return result;
        }
        if (op == "fptosi" || op == "fptoui") {
            unsigned destination = result_type.value("bits", 0u);
            if (result_type.value("kind", "") != "int" || !destination)
                fail("float-to-integer conversion requires a nonempty integer result");
            unsigned promoted = destination <= 32 ? 32 : 64;
            auto raw = call("__sclr_f" + std::to_string(bits) + "_to_" + (op == "fptosi" ? "i" : "u") +
                            std::to_string(promoted), promoted, Json::array({a}));
            if (destination != promoted) return emit("trunc", result_type, Json::array({raw}));
            return raw;
        }
        if (op == "fptrunc" || op == "fpext") {
            unsigned destination = float_bits(result_type);
            if ((op == "fptrunc" && destination >= bits) || (op == "fpext" && destination <= bits))
                fail("invalid floating extension/truncation direction");
            auto raw = call(prefix + (bfloat(result_type) ? "to_bf16" : "to_f" + std::to_string(destination)),
                            destination, Json::array({a}));
            return emit("bitcast", result_type, Json::array({raw}));
        }

        if (op == "fneg" || op == "fabs") {
            uint64_t sign = UINT64_C(1) << (bits - 1);
            auto mask = constant(bits, op == "fneg" ? sign : sign - 1);
            auto raw = binary(op == "fneg" ? "xor" : "and", a, mask);
            return emit("bitcast", result_type, Json::array({raw}));
        }

        static const std::set<std::string> unary = {
            "sqrt", "ceil", "floor", "trunc", "round", "roundeven", "rint", "nearbyint"};
        if (unary.count(op)) {
            // Ordinary LLVM rint/nearbyint assume the default floating-point
            // environment: nearest, ties to even; status flags are unobservable.
            // Constrained intrinsics must retain their separate rejection path.
            const auto runtime_op = op == "rint" || op == "nearbyint" ? "roundeven" : op;
            auto raw = call(prefix + runtime_op, bits, Json::array({a}));
            return emit("bitcast", result_type, Json::array({raw}));
        }
        if (args.size() < 2 || float_bits(args.at(1).at("type")) != bits)
            fail("floating binary operation has incompatible operands");
        auto b = bit_pattern(args.at(1));
        if (op == "fcmp") return comparison(instruction.at("predicate"), bits, a, b);

        Json raw;
        if (op == "copysign") {
            uint64_t sign = UINT64_C(1) << (bits - 1);
            auto magnitude = binary("and", a, constant(bits, sign - 1));
            auto sign_bits = binary("and", b, constant(bits, sign));
            raw = binary("or", magnitude, sign_bits);
        } else if (op == "fma" || op == "fmuladd") {
            if (args.size() != 3 || float_bits(args.at(2).at("type")) != bits)
                fail("floating fused operation requires three matching operands");
            auto c = bit_pattern(args.at(2));
            raw = call(prefix + "fma", bits, Json::array({a, b, c}));
        } else if (op == "minnum" || op == "maxnum" || op == "minimum" || op == "maximum" ||
                   op == "minimumnum" || op == "maximumnum") {
            raw = minmax(op, bits, a, b);
        } else {
            static const std::set<std::string> arithmetic = {"fadd", "fsub", "fmul", "fdiv", "frem"};
            if (!arithmetic.count(op)) fail("unsupported floating operation '" + op + "'");
            raw = call(prefix + op.substr(1), bits, Json::array({a, b}));
        }
        return emit("bitcast", result_type, Json::array({raw}));
    }

    void lower(const Json& instruction, const std::string& op) {
        if (instruction.value("tail_kind", "none") == "musttail")
            fail("musttail floating intrinsic requires tail-transfer lowering; cannot silently replace its call contract");
        const auto& type = instruction.at("type");
        const auto& args = instruction.at("operands");
        static const Json none = {{"kind","void"},{"size",0},{"alloc_size",0},{"align",1}};
        if (op == "sincos" || op == "frexp" || op == "modf") {
            Json aggregate = {{"kind","zero"},{"type",type}};
            for (unsigned field = 0; field < 2; ++field) {
                Json part = instruction;
                part["id"] = fresh();
                part["type"] = type.at("fields").at(field);
                const auto component = op == "frexp" ? (field ? "math.exponent" : "math.fraction") :
                                       op == "modf" ? (field ? "math.integral_part" : "math.fractional_part") :
                                                      (field ? "math.cos" : "math.sin");
                lower(part, component);
                Json value = {{"kind","ref"},{"type",part.at("type")},{"id",part.at("id")}};
                aggregate = emit("insertvalue",type,Json::array({aggregate,value}),{{"indices",{field}}});
            }
            finish(instruction, aggregate);
            return;
        }
        if (instruction.at("op") == "atomicrmw") {
            // The guest has a single thread. Keep the original result ID on
            // the read and execute the entire update in the same warp script.
            Json memory = {{"volatile", instruction.at("volatile")}, {"ordering", instruction.at("ordering")}};
            auto old = emit("load", type, Json::array({args[0]}), memory, instruction.at("id"));
            auto next = scalar(instruction, op, Json::array({old, args[1]}), type);
            emit("store", none, Json::array({next, args[0]}), memory);
            return;
        }
        const bool reduction = op.rfind("vector.reduce.", 0) == 0;
        if (!reduction && type.value("kind", "") != "vector") {
            finish(instruction, scalar(instruction, op, args, type));
            return;
        }

        // Bracket a single scalar body. Scratch repeats it in lane order,
        // reusing its temporaries and the same outgoing call area.
        const auto& vector = reduction ? args.back().at("type") : type;
        const unsigned count = vector.at("count");
        const unsigned first = reduction && args.size() == 1 ? 1 : 0;
        const auto initial = reduction ? Json::array({args[0]}) : Json::array();
        auto result = emit("fp.begin", type, initial, {{"count",count},{"first",first}}, instruction.at("id"));
        auto lane = [&](const Json& argument) {
            const auto& input = argument.at("type");
            if (input.value("kind", "") != "vector" || input.at("count") != count)
                fail("floating vector operation requires matching lane counts");
            return emit("fp.read", input.at("element"), Json::array({argument}));
        };
        Json value;
        if (reduction) {
            auto fold = op.substr(std::string("vector.reduce.").size());
            if (fold == "fmax" || fold == "fmin") fold = fold.substr(1) + "num";
            else if (fold == "fmaximum" || fold == "fminimum") fold = fold.substr(1);
            else if (fold != "fadd" && fold != "fmul") fail("unsupported floating reduction " + fold);
            value = scalar(instruction, fold, Json::array({result, lane(args.back())}), type);
        } else {
            Json inputs = Json::array();
            for (const auto& argument : args)
                inputs.push_back(argument.at("type").value("kind","") == "vector" ? lane(argument) : argument);
            value = scalar(instruction, op, inputs, type.at("element"));
        }
        emit("fp.end", none, Json::array({result, value}));
    }

    void finish(const Json& instruction, const Json& value) {
        // Reuse the final result slot where possible rather than introducing
        // an extra whole-value copy. It has not yet escaped this expansion.
        if (!output_->empty() && value.value("kind", "") == "ref" &&
            output_->back().at("id") == value.at("id") &&
            output_->back().at("type") == instruction.at("type")) {
            output_->back()["id"] = instruction.at("id");
        } else {
            emit("bitcast", instruction.at("type"), Json::array({value}), Json::object(), instruction.at("id"));
        }
    }

public:
    FloatLowering(Json module, bool native) : module_(std::move(module)), native_(native) {
        unsigned bytes = module_.value("pointer_bytes", 8u);
        pointer_ = {{"kind", "pointer"}, {"bits", bytes * 8}, {"size", bytes},
                    {"alloc_size", bytes}, {"align", bytes}, {"address_space", 0},
                    {"index_bits", module_.value("pointer_index_bits", bytes * 8)}};
        // The guest SDK also calls the private libm directly. Its declarations
        // have already been pruned to the ones reachable from this program.
        for (const auto& declaration : module_.at("declarations")) {
            const std::string name = declaration.at("name");
            if (name.rfind("__sclr_math_", 0) == 0) dependencies_.insert(name);
        }
        for (const auto& function : module_.at("functions")) {
            for (const auto& argument : function.at("args")) used_ids_.insert(argument.at("id"));
            for (const auto& block : function.at("blocks"))
                for (const auto& instruction : block.at("instructions")) used_ids_.insert(instruction.at("id"));
        }
    }

    Json run() {
        for (auto& function : module_.at("functions")) {
            function_ = function.at("name");
            observed_bits_.clear();
            if(native_)for(const auto& b:function.at("blocks"))for(const auto& i:b.at("instructions"))
                if(i.at("op")=="bitcast" && i.at("operands")[0].value("kind","")=="ref")
                    observed_bits_.insert(i.at("operands")[0].at("id"));
            for (auto& block : function.at("blocks")) {
                block_ = block.at("id");
                Json output = Json::array();
                output_ = &output;
                for (const auto& instruction : block.at("instructions")) {
                    instruction_ = instruction.at("id");
                    const auto op = operation(instruction);
                    if (op.empty()) output.push_back(instruction);
                    else {
                        const auto first = output.size();
                        lower(instruction, op);
                        // A lowered float instruction is one source operation.
                        // Stop before its expansion, not halfway through a
                        // SoftFloat call or its final result copy.
                        if (output.size() > first) {
                            if (instruction.contains("debug")) output[first]["debug"] = instruction.at("debug");
                            if (function.contains("debug_variables")) {
                                for (auto& variable : function["debug_variables"])
                                    for (auto& location : variable["locations"])
                                        if (location.value("block", "") == block_ &&
                                            location.value("before", "") == instruction_)
                                            location["before"] = output[first].at("id");
                            }
                        }
                    }
                }
                block["instructions"] = std::move(output);
            }
        }
        return std::move(module_);
    }

    std::vector<std::string> dependencies() const { return {dependencies_.begin(), dependencies_.end()}; }
};

} // namespace

std::vector<std::string> floating_dependencies(const Json& module, bool native) {
    FloatLowering lower(module, native);
    lower.run();
    return lower.dependencies();
}

Json lower_floating(Json module, bool native) { return FloatLowering(std::move(module), native).run(); }

} // namespace scratch
