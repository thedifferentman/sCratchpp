; Each result checks the previous write as well as the returned old value.
target datalayout = "e-p:64:64-i64:64-i128:128-n8:16:32:64-S128"
@word = global i64 9223372036854775807, align 8
@limit = global i64 9223372036854775808
@byte = global i8 255
@wide = global i128 18446744073709551616, align 16

define i32 @main() {
  %limit = load volatile i64, ptr @limit
  %a = atomicrmw volatile uinc_wrap ptr @word, i64 %limit seq_cst
  %b = atomicrmw uinc_wrap ptr @word, i64 %limit monotonic
  %c = atomicrmw udec_wrap ptr @word, i64 %limit acquire
  %d = atomicrmw udec_wrap ptr @word, i64 %limit release
  %e = atomicrmw udec_wrap ptr @word, i64 17 acq_rel
  %f = atomicrmw usub_cond ptr @word, i64 -1 monotonic
  %g = atomicrmw usub_cond ptr @word, i64 5 monotonic
  %h = atomicrmw usub_sat ptr @word, i64 3 monotonic
  %i = atomicrmw usub_sat ptr @word, i64 10 monotonic
  %j = load atomic i64, ptr @word seq_cst, align 8
  %k = atomicrmw uinc_wrap ptr @byte, i8 1 monotonic
  %l = load volatile i8, ptr @byte
  %m = atomicrmw usub_cond ptr @wide, i128 18446744073709551616 monotonic
  %n = load volatile i128, ptr @wide
  %ca = icmp eq i64 %a, 9223372036854775807
  %cb = icmp eq i64 %b, %limit
  %cc = icmp eq i64 %c, 0
  %cd = icmp eq i64 %d, %limit
  %ce = icmp eq i64 %e, 9223372036854775807
  %cf = icmp eq i64 %f, 17
  %cg = icmp eq i64 %g, 17
  %ch = icmp eq i64 %h, 12
  %ci = icmp eq i64 %i, 9
  %cj = icmp eq i64 %j, 0
  %ck = icmp eq i8 %k, 255
  %cl = icmp eq i8 %l, 0
  %cm = icmp eq i128 %m, 18446744073709551616
  %cn = icmp eq i128 %n, 0
  %ab = and i1 %ca, %cb
  %cd1 = and i1 %cc, %cd
  %ef = and i1 %ce, %cf
  %gh = and i1 %cg, %ch
  %ij = and i1 %ci, %cj
  %kl = and i1 %ck, %cl
  %mn = and i1 %cm, %cn
  %abcd = and i1 %ab, %cd1
  %efgh = and i1 %ef, %gh
  %ijkl = and i1 %ij, %kl
  %first = and i1 %abcd, %efgh
  %last = and i1 %ijkl, %mn
  %ok = and i1 %first, %last
  %result = select i1 %ok, i32 42, i32 0
  ret i32 %result
}
