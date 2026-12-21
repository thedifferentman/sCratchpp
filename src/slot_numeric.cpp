#include "scratch/slot_numeric.hpp"

namespace scratch {
namespace {
constexpr const char* memory = "__scl_memory";

unsigned bytes_for(unsigned bits) {
    if (!bits) throw Error("zero-width integer is not supported");
    return (bits - 1) / 8 + 1;
}

Bytes read_slot(Expr address, unsigned bytes) {
    Bytes result;
    for (unsigned i = 0; i < bytes; ++i)
        result.push_back(item(memory, i ? add(address, i) : address));
    return result;
}

void write_slot(Script& code, Expr address, const Bytes& bytes) {
    for (std::size_t i = 0; i < bytes.size(); ++i)
        code.push_back(replace(memory, i ? add(address, i) : address, bytes[i]));
}

std::string operand_parameter(std::size_t index) {
    return "A" + std::to_string(index);
}

// Snapshot pairs of bytes before writing D, which can overlap either input.
// A diagonal has at most 100000 products in the 200000-byte memory model.
// Even with carry, 100000 * 2^32 is below the exact integer limit of 2^53.
Script wide_product(Project& project, unsigned bits) {
    const unsigned bytes = bytes_for(bits);
    const unsigned limbs = (bytes + 1) / 2;
    const char *a = "__slot_mul_a", *b = "__slot_mul_b";
    const char *i = "__slot_mul_i", *j = "__slot_mul_j", *sum = "__slot_mul_sum";
    project.lists[a] = project.lists[b] = Json::array();
    auto pair = [&](const char* base) {
        auto pos = add(arg(base), var(i));
        return add(item(memory, pos), mul(256, item(memory, add(pos, 1))));
    };
    Script body = {clear(a), clear(b), set(i, 0), repeat(bytes / 2, {
        append(a, pair("A0")), append(b, pair("A1")), set(i, add(var(i), 2))
    })};
    if (bytes % 2) {
        body.push_back(append(a, item(memory, add(arg("A0"), bytes - 1))));
        body.push_back(append(b, item(memory, add(arg("A1"), bytes - 1))));
    }
    auto dest = add(arg("D"), mul(var(i), 2));
    auto high = replace(memory, add(dest, 1), mod(floor_(scratch::div(var(sum), 256)), 256));
    Script diagonal = {
        set(j, 1),
        repeat(add(var(i), 1), {
            set(sum, add(var(sum), mul(item(a, var(j)), item(b, sub(add(var(i), 2), var(j)))))),
            set(j, add(var(j), 1))
        }),
        replace(memory, dest, mod(var(sum), 256)),
        bytes % 2 ? iff(lt(var(i), limbs - 1), {high}) : high,
        set(sum, floor_(scratch::div(var(sum), 65536))),
        set(i, add(var(i), 1))
    };
    extend(body, {set(i, 0), set(sum, 0), repeat(limbs, diagonal)});
    if (bits % 8) {
        auto last = add(arg("D"), bytes - 1);
        body.push_back(replace(memory, last, mod(item(memory, last), 1u << (bits % 8))));
    }
    return body;
}

// Compare the most significant byte first. Bias its sign bit so the
// remaining loop can compare unsigned bytes for every predicate.
Script wide_compare(const std::string& predicate, unsigned bits) {
    const unsigned last = bytes_for(bits) - 1, modulus = 1u << ((bits - 1) % 8 + 1);
    const char *index = "__slot_cmp_index", *diff = "__slot_cmp_diff";
    auto top = [&](const char* base) {
        auto byte = item(memory, add(arg(base), last));
        return mod(!predicate.empty() && predicate[0] == 's' ? add(byte, modulus / 2) : byte, modulus);
    };
    Expr test;
    if (predicate == "eq") test = eq(var(diff), 0);
    else if (predicate == "ne") test = lnot(eq(var(diff), 0));
    else if (predicate == "ult" || predicate == "slt") test = lt(var(diff), 0);
    else if (predicate == "ugt" || predicate == "sgt") test = gt(var(diff), 0);
    else if (predicate == "ule" || predicate == "sle") test = lnot(gt(var(diff), 0));
    else if (predicate == "uge" || predicate == "sge") test = lnot(lt(var(diff), 0));
    else throw Error("unsupported integer comparison: " + predicate);
    return {
        set(index, last), set(diff, sub(top("A0"), top("A1"))),
        until(lor(eq(var(index), 0), lnot(eq(var(diff), 0))), {
            set(index, sub(var(index), 1)),
            set(diff, sub(item(memory, add(arg("A0"), var(index))), item(memory, add(arg("A1"), var(index)))))
        }),
        iff(test, {replace(memory, arg("D"), 1)}, {replace(memory, arg("D"), 0)})
    };
}

// All slot helpers run synchronously. Buffer the result until both inputs
// have been read, including when D starts inside one of them.
Script wide_sum(Project& project, unsigned bits, bool subtract) {
    const unsigned n = bytes_for(bits);
    const char *data = "__slot_sum_bytes", *i = "__slot_sum_i", *carry = "__slot_sum_carry";
    project.lists[data] = Json::array();
    auto a = item(memory, add(arg("A0"), var(i)));
    auto b = item(memory, add(arg("A1"), var(i)));
    auto advance = set(i, add(var(i), 1));
    Script code = {clear(data), set(i, 0), set(carry, 0), repeat(n, {
        set(carry, add(var(carry), subtract ? sub(a,b) : add(a,b))),
        append(data, mod(var(carry), 256)),
        set(carry, floor_(scratch::div(var(carry), 256))), advance
    }), set(i, 0), repeat(n, {
        replace(memory, add(arg("D"), var(i)), item(data, add(var(i), 1))), advance
    })};
    if (bits % 8) {
        auto last = add(arg("D"), n - 1);
        code.push_back(replace(memory, last, mod(item(memory, last), 1u << (bits % 8))));
    }
    return code;
}

// Base-256 long division. A doubles as the evolving remainder, with one
// extra high byte. The same procedure handles both signs and both outputs.
Script wide_division(Project& project, unsigned bits) {
    const unsigned n = bytes_for(bits), top = 1u << ((bits - 1) % 8 + 1);
    const char *a = "__div_a", *b = "__div_b", *q = "__div_q";
    const char *i = "__div_i", *j = "__div_j", *len = "__div_len", *t = "__div_t";
    const char *digit = "__div_digit", *carry = "__div_carry", *sign = "__div_sign";
    const char *sa = "__div_sa", *sb = "__div_sb";
    project.lists[a] = project.lists[b] = project.lists[q] = Json::array();
    Script body = {clear(a), clear(b), clear(q), set(len, 0)};
    auto advance = set(i, add(var(i), 1));
    auto normalize = set(carry, floor_(scratch::div(var(carry), 256)));
    auto load = [&](const char* list, const char* base, const char* factor, bool divisor) {
        auto high = mod(item(memory, add(arg(base), n - 1)), top);
        Script step = {set(carry, add(var(carry), mul(var(factor), item(memory, add(arg(base), var(i)))))),
                       append(list, mod(var(carry), 256)), normalize, advance};
        if (!divisor) step.push_back(append(q, 0));
        extend(body, {set(factor, 1), iff(land(eq(arg("signed"), 1), gt(high, top/2-1)), {set(factor, -1)}),
                      set(i, 0), set(carry, 0), repeat(n, step),
                      replace(list, n, mod(item(list, n), top))});
    };
    load(a, "A0", sa, false);
    load(b, "A1", sb, true);
    // Ignore leading zero bytes. For a zero divisor both results are zero.
    extend(body, {append(a, 0), set(len, n),
        until(lor(eq(var(len), 0), lnot(eq(item(b, var(len)), 0))), {set(len, sub(var(len), 1))})});

    // For a multi-byte divisor, use its leading two bytes t and the
    // corresponding three dividend bytes u. floor(u/t) cannot undershoot.
    // Since t >= 256 and the true ratio is < 256, it overshoots by at
    // most one. A negative high byte therefore needs just one add-back.
    auto high = add(var(j), var(len));
    auto pos = add(var(j), var(i));
    auto trial = [&](bool correct) {
        auto d = item(b, add(var(i), 1));
        auto x = item(a, pos);
        return Script{set(i, 0), set(carry, 0), repeat(var(len), {
            set(carry, add(var(carry), correct ? add(x, d) : sub(x, mul(var(digit), d)))),
            replace(a, pos, mod(var(carry), 256)), normalize, advance
        })};
    };
    Script step = {set(t, add(mul(item(a, high), 256), item(a, sub(high, 1)))),
        iff(gt(var(len), 1), {set(t, add(mul(var(t), 256), item(a, sub(high, 2))))}),
        set(digit, floor_(scratch::div(var(t), var("__div_prefix"))))};
    extend(step, trial(false));
    auto correct = trial(true);
    correct.push_back(set(digit, sub(var(digit), 1)));
    extend(step, {iff(lt(add(item(a, high), var(carry)), 0), correct),
                  replace(a, high, 0), replace(q, var(j), var(digit)), set(j, sub(var(j), 1))});
    body.push_back(iff(gt(var(len), 0), {
        set("__div_prefix", item(b, var(len))),
        iff(gt(var(len), 1), {set("__div_prefix", add(mul(var("__div_prefix"), 256), item(b, sub(var(len), 1))))}),
        set(j, sub(n+1, var(len))), repeat(var(j), step)
    }, {set(sa, 0)}));
    extend(body, {set(sign, var(sa)), iff(eq(arg("rem"), 0), {set(sign, mul(var(sa), var(sb)))}),
        set(i, 0), set(carry, 0), repeat(n, {
            iff(eq(arg("rem"), 1), {set(t, item(a, add(var(i), 1)))}, {set(t, item(q, add(var(i), 1)))}),
            set(carry, add(var(carry), mul(var(sign), var(t)))),
            replace(memory, add(arg("D"), var(i)), mod(var(carry), 256)), normalize, advance
        })});
    if (top < 256) {
        auto last = add(arg("D"), n - 1);
        body.push_back(replace(memory, last, mod(item(memory, last), top)));
    }
    return body;
}

// Pad the snapshot on the side from which bits enter. Each output byte
// then uses a two-byte window, including at the ends of the input.
Script wide_shift(Project& project, const std::string& op, unsigned bits, bool dynamic) {
    const unsigned bytes = bytes_for(bits);
    const char *data = "__slot_shift_bytes", *i = "__slot_shift_index";
    auto dest = add(arg("D"), var(i));
    auto advance = set(i, add(var(i), 1));
    project.lists[data] = Json::array();
    const unsigned modulus = 1u << ((bits - 1) % 8 + 1);
    const bool left = op == "shl";
    const char *top = "__slot_shift_top", *fill = "__slot_shift_fill";
    Script body = {clear(data), set(i, 0),
        set(top, mod(item(memory, add(arg("A0"), bytes - 1)), modulus)), set(fill, 0)};
    if (op == "ashr")
        body.push_back(iff(gt(var(top), modulus / 2 - 1), {
            set(top, add(var(top), 256 - modulus)), set(fill, 255)
        }));
    const char *count = "__slot_shift_count", *scale = "__slot_shift_scale";
    Expr pad = dynamic ? add(floor_(scratch::div(var(count), 8)), 1) : arg("pad");
    auto padding = repeat(pad, {append(data, var(fill))});
    if (left) body.push_back(padding);
    body.push_back(repeat(bytes - 1, {append(data, item(memory, add(arg("A0"), var(i)))), advance}));
    body.push_back(append(data, var(top)));
    if (!left) body.push_back(padding);

    Expr start = left ? Expr(1) : pad;
    auto window = add(item(data, add(var(i), start)), mul(256, item(data, add(var(i), add(start, 1)))));
    auto value = mod(floor_(scratch::div(window, dynamic ? var(scale) : arg("factor"))), 256);
    extend(body, {set(i, 0), repeat(bytes, {replace(memory, dest, value), advance})});
    if (modulus != 256) {
        auto last = add(arg("D"), bytes - 1);
        body.push_back(replace(memory, last, mod(item(memory, last), modulus)));
    }
    if (dynamic) {
        auto residual = mod(var(count), 8);
        // Ignore padding in the most significant byte of an iN count.
        bool partial = modulus != 256;
        return {set(i, partial ? bytes - 1 : bytes),
            set(count, partial ? mod(item(memory, add(arg("A1"), bytes - 1)), modulus) : Expr(0)),
            until(lor(eq(var(i), 0), gt(var(count), bits-1)), {
                set(i, sub(var(i), 1)),
                set(count, add(mul(var(count), 256), item(memory, add(arg("A1"), var(i)))))
            }),
            set(scale, 1), repeat(left ? sub(8, residual) : residual, {set(scale, mul(var(scale), 2))}),
            iff(lt(var(count), bits), body, {set(i, 0), repeat(bytes, {replace(memory, dest, 0), advance})})};
    }
    return {iff(eq(arg("factor"),0),{set(i,0),repeat(bytes,{replace(memory,dest,0),advance})},body)};
}

void assign_registers(Script& code, const Bytes& registers, const Bytes& values) {
    if (registers.size() != values.size()) throw Error("numeric division register width mismatch");
    for (std::size_t i = 0; i < registers.size(); ++i)
        code.push_back(set(registers[i].at("fields").at("VARIABLE").at(0).get<std::string>(), values[i]));
}
}

SlotNumeric::SlotNumeric(Project& project) : project_(project) {}

std::string SlotNumeric::temporary(const std::string& hint) {
    return "__slot_numeric_" + hint + "_" + std::to_string(counter_++);
}

Stmt SlotNumeric::operation(const std::string& signature, Expr destination,
        const std::vector<Expr>& source_slots, const std::vector<unsigned>& byte_lengths,
        const std::function<NumericResult(const std::vector<Bytes>&)>& generate) {
    if (source_slots.size() != byte_lengths.size())
        throw Error("slot numeric source and byte-length counts differ");
    std::string key = signature;
    for (unsigned bytes : byte_lengths) {
        if (!bytes) throw Error("slot numeric operand has no bytes");
        key += "|" + std::to_string(bytes);
    }
    auto found = helpers_.find(key);
    if (found == helpers_.end()) {
        auto name = temporary("helper");
        std::vector<std::string> parameters{"D"};
        std::vector<Bytes> operands;
        for (std::size_t i = 0; i < byte_lengths.size(); ++i) {
            auto parameter = operand_parameter(i);
            parameters.push_back(parameter);
            operands.push_back(read_slot(arg(parameter), byte_lengths[i]));
        }
        // Numeric snapshots its input reporters and materializes its result. No
        // memory writes occur until the entire operation has completed, making
        // both same-slot and partially overlapping source/destination safe.
        auto generated = generate(operands);
        write_slot(generated.code, arg("D"), generated.bytes);
        project_.procedure(name, parameters, std::move(generated.code));
        found = helpers_.emplace(std::move(key), std::move(name)).first;
    }
    std::vector<Expr> arguments{std::move(destination)};
    arguments.insert(arguments.end(), source_slots.begin(), source_slots.end());
    return call(found->second, arguments);
}

const SlotNumeric::Division& SlotNumeric::unsigned_division_core(unsigned bits) {
    std::string key = "core|" + std::to_string(bits);
    auto found = divisions_.find(key);
    if (found == divisions_.end()) {
        Division helper;
        helper.name = temporary("udivrem_core");
        unsigned bytes = bytes_for(bits);
        for (unsigned i = 0; i < bytes; ++i) {
            helper.lhs.push_back(var(temporary("division_lhs")));
            helper.rhs.push_back(var(temporary("division_rhs")));
        }
        // These private work registers allow signed and unsigned adapters to
        // reuse one quotient/remainder algorithm without allocating guest memory
        // or packing individual bytes at any LLVM instruction call site.
        auto generated = numeric_.divrem(bits, helper.lhs, helper.rhs);
        helper.quotient.assign(generated.bytes.begin(), generated.bytes.begin() + bytes);
        helper.remainder.assign(generated.bytes.begin() + bytes, generated.bytes.end());
        project_.procedure(helper.name, {}, std::move(generated.code));
        found = divisions_.emplace(std::move(key), std::move(helper)).first;
    }
    return found->second;
}

const SlotNumeric::Division& SlotNumeric::division(unsigned bits, bool signed_op) {
    std::string key = std::string(signed_op ? "s|" : "u|") + std::to_string(bits);
    auto found = divisions_.find(key);
    if (found == divisions_.end()) {
        const auto& core = unsigned_division_core(bits);
        Division helper;
        helper.name = temporary(signed_op ? "sdivrem" : "udivrem");
        helper.quotient = core.quotient;
        helper.remainder = core.remainder;
        unsigned bytes = bytes_for(bits);
        Bytes lhs = read_slot(arg("A"), bytes), rhs = read_slot(arg("B"), bytes);
        Script code;
        Expr lhs_sign = 0, rhs_sign = 0;
        if (signed_op) {
            auto lhs_sign_name = temporary("division_lhs_sign");
            auto rhs_sign_name = temporary("division_rhs_sign");
            unsigned top_bits = (bits - 1) % 8 + 1;
            auto sign = [&](const Bytes& source) {
                return floor_(scratch::div(mod(source.back(), 1u << top_bits), 1u << (top_bits - 1)));
            };
            code.push_back(set(lhs_sign_name, sign(lhs)));
            code.push_back(set(rhs_sign_name, sign(rhs)));
            lhs_sign = var(lhs_sign_name);
            rhs_sign = var(rhs_sign_name);
            auto magnitude_a = numeric_.intrinsic("abs", bits, {lhs});
            auto magnitude_b = numeric_.intrinsic("abs", bits, {rhs});
            extend(code, magnitude_a.code);
            extend(code, magnitude_b.code);
            lhs = std::move(magnitude_a.bytes);
            rhs = std::move(magnitude_b.bytes);
        }
        assign_registers(code, core.lhs, lhs);
        assign_registers(code, core.rhs, rhs);
        code.push_back(call(core.name, {}));
        if (signed_op) {
            auto negate = [&](const Bytes& output) {
                auto generated = numeric_.binary("sub", bits, Bytes(bytes, Expr(0)), output);
                assign_registers(generated.code, output, generated.bytes);
                return generated.code;
            };
            code.push_back(iff(lnot(eq(lhs_sign, rhs_sign)), negate(helper.quotient)));
            code.push_back(iff(eq(lhs_sign, 1), negate(helper.remainder)));
        }
        // Outputs remain live until the public udiv/urem/sdiv/srem adapter
        // commits them to D. No user function can run during this sequence.
        project_.procedure(helper.name, {"A", "B"}, std::move(code));
        found = divisions_.emplace(std::move(key), std::move(helper)).first;
    }
    return found->second;
}

Stmt SlotNumeric::binary(const std::string& op, unsigned bits, Expr destination, Expr lhs, Expr rhs) {
    unsigned bytes = bytes_for(bits);
    if (bytes >= 8 && (op == "udiv" || op == "urem" || op == "sdiv" || op == "srem")) {
        auto& core = helpers_["wide_divrem|" + std::to_string(bits)];
        if (core.empty()) {
            core = temporary("wide_divrem");
            project_.procedure(core, {"D","A0","A1","signed","rem"}, wide_division(project_, bits));
        }
        auto& adapter = helpers_[op + "|" + std::to_string(bits)];
        if (adapter.empty()) {
            adapter = temporary("helper");
            project_.procedure(adapter, {"D","A0","A1"}, {
                call(core, {arg("D"), arg("A0"), arg("A1"), int(op[0]=='s'), int(op[1]=='r')})
            });
        }
        return call(adapter, {destination, lhs, rhs});
    }
    if (bytes >= 8 && (op == "add" || op == "sub" || op == "shl" || op == "lshr" || op == "ashr")) {
        auto& name = helpers_[op + "|" + std::to_string(bits)];
        if (name.empty()) {
            name = temporary("helper");
            auto body = op == "add" || op == "sub" ? wide_sum(project_, bits, op == "sub")
                                                    : wide_shift(project_, op, bits, true);
            project_.procedure(name, {"D", "A0", "A1"}, std::move(body));
        }
        return call(name, {destination, lhs, rhs});
    }
    if (op == "mul" && bytes >= 8) {
        auto& name = helpers_["product|" + std::to_string(bits)];
        if (name.empty()) {
            name = temporary("helper");
            project_.procedure(name, {"D", "A0", "A1"}, wide_product(project_, bits));
        }
        return call(name, {destination, lhs, rhs});
    }
    if (op == "udiv" || op == "urem" || op == "sdiv" || op == "srem") {
        return operation("binary|" + op + "|" + std::to_string(bits),
            std::move(destination), {std::move(lhs), std::move(rhs)}, {bytes, bytes},
            [&](const std::vector<Bytes>&) {
                const auto& helper = division(bits, op[0] == 's');
                return NumericResult{{call(helper.name, {arg("A0"), arg("A1")})},
                    op.substr(1) == "div" ? helper.quotient : helper.remainder};
            });
    }
    return operation("binary|" + op + "|" + std::to_string(bits),
        std::move(destination), {std::move(lhs), std::move(rhs)}, {bytes, bytes},
        [&](const std::vector<Bytes>& a) { return numeric_.binary(op, bits, a[0], a[1]); });
}

Stmt SlotNumeric::shift_constant(const std::string& op, unsigned bits, unsigned amount,
        Expr destination, Expr source) {
    if (op != "shl" && op != "lshr" && op != "ashr")
        throw Error("unsupported constant integer shift: " + op);
    const unsigned bytes = bytes_for(bits);
    // The shift distance is data. All distances for a given direction
    // and width use one procedure, including multiplication by powers of two.
    auto& name = helpers_["shift|" + op + "|" + std::to_string(bits)];
    if (name.empty()) {
        name = temporary("helper");
        Script code;
        if (bits <= 32) {
            // A power-of-two scale changes the exponent only. Even the
            // widest left shift here retains at most 32 significant bits.
            const auto x = temporary("shift_value");
            const uint64_t modulus = uint64_t(1) << bits;
            Expr input = 0;
            for (unsigned i = bytes; i-- > 0;)
                input = add(mul(input, 256), item(memory, add(arg("A0"), i)));
            code.push_back(set(x, bits%8 ? mod(input, modulus) : input));
            if (op == "ashr")
                code.push_back(iff(gt(var(x), modulus/2-1), {set(x, sub(var(x), modulus))}));
            auto result = op == "shl"
                ? mul(var(x), arg("factor"))
                : floor_(scratch::div(var(x), arg("factor")));
            code.push_back(iff(eq(arg("factor"), 0), {set(x, 0)}, {set(x, result)}));
            Bytes output;
            for (unsigned i = 0; i < bytes; ++i)
                output.push_back(mod(floor_(scratch::div(var(x), 1u << (8*i))), i+1==bytes ? 1u<<((bits-1)%8+1) : 256));
            write_slot(code, arg("D"), output);
        } else code = wide_shift(project_, op, bits, false);
        project_.procedure(name, {"D", "A0", "pad", "factor"}, std::move(code));
    }
    const unsigned shift = bits <= 32 ? amount : (op == "shl" ? 8 - amount%8 : amount%8);
    return call(name, {destination, source, amount/8+1, amount >= bits ? 0u : 1u << shift});
}

Stmt SlotNumeric::compare(const std::string& predicate, unsigned bits,
        Expr destination, Expr lhs, Expr rhs) {
    unsigned bytes = bytes_for(bits);
    if (bytes >= 8) {
        auto& name = helpers_["cmp|" + predicate + "|" + std::to_string(bits)];
        if (name.empty()) {
            name = temporary("helper");
            project_.procedure(name, {"D", "A0", "A1"}, wide_compare(predicate, bits));
        }
        return call(name, {destination, lhs, rhs});
    }
    return operation("compare|" + predicate + "|" + std::to_string(bits),
        std::move(destination), {std::move(lhs), std::move(rhs)}, {bytes, bytes},
        [&](const std::vector<Bytes>& a) { return numeric_.compare(predicate, bits, a[0], a[1]); });
}

Stmt SlotNumeric::cast(const std::string& op, unsigned from_bits, unsigned to_bits,
        Expr destination, Expr source) {
    bytes_for(to_bits);
    return operation("cast|" + op + "|" + std::to_string(from_bits) + "|" + std::to_string(to_bits),
        std::move(destination), {std::move(source)}, {bytes_for(from_bits)},
        [&](const std::vector<Bytes>& a) { return numeric_.cast(op, from_bits, to_bits, a[0]); });
}

Stmt SlotNumeric::intrinsic(const std::string& name, unsigned bits, Expr destination,
        const std::vector<Expr>& source_slots, const std::vector<unsigned>& byte_lengths) {
    bytes_for(bits);
    return operation("intrinsic|" + name + "|" + std::to_string(bits),
        std::move(destination), source_slots, byte_lengths,
        [&](const std::vector<Bytes>& a) { return numeric_.intrinsic(name, bits, a); });
}

void SlotNumeric::install(Project& project) const {
    numeric_.install(project);
}

}
