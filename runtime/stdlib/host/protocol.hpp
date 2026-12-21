#pragma once
// Wire IDs shared by the guest header and the native stream process.
// Scalars use the guest's little-endian byte representation (LP64).
namespace scrpp_wire {
enum Op {
    boolean=1, character, i16, u16, i32, u32, i64, u64, f32, f64, pointer,
    text, raw, flush, word, line, get, peek, ignore, putback, unget, ws,
    getbuf, linebuf, count, state, clear, setstate, sync,
    flags, setflags, unsetflags, width, precision, fill, base, copyfmt,
    sized_word, quoted_out, quoted_in, available
};
}
