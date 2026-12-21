; Dynamic lane addressing, independent SSA slots, and a wide per-lane product.
target datalayout = "e-p:64:64-i64:64-n8:16:32:64-S128"
@idx = global i64 2
@v = global <4 x i64> <i64 1, i64 2, i64 3, i64 4>
define i32 @main() {
  %i = load volatile i64, ptr @idx
  %x = load volatile <4 x i64>, ptr @v
  %a = insertelement <4 x i64> %x, i64 -7, i64 %i
  %b = mul <4 x i64> %a, %a
  %c = sub <4 x i64> %b, %x
  %d = extractelement <4 x i64> %c, i64 %i
  %e = extractelement <4 x i64> %c, i32 3
  %f = add i64 %d, %e
  %bad = insertelement <4 x i64> %a, i64 0, i64 -1
  %unused = extractelement <4 x i64> %bad, i64 %i
  %ok = icmp ult i64 %i, 4
  %value = select i1 %ok, i64 %f, i64 %unused
  %r = trunc i64 %value to i32
  ret i32 %r
}
