; Check the same generic kernels with different offsets, strides, plans
; and case values whose low 64 bits are identical.
target datalayout = "e-p:64:64-i64:64-n8:16:32:64-S128"
@source = global <4 x i32> <i32 11, i32 12, i32 13, i32 14>
@base = global ptr inttoptr (i64 4294967296 to ptr)
@idx = global i8 -2

define i32 @choose(i65 %key, i32 %value) {
entry:
  switch i65 %key, label %other [
    i65 3, label %low
    i65 18446744073709551619, label %join
  ]
low:
  br label %join
other:
  br label %join
join:
  %n = phi i32 [ %value, %entry ], [ 2, %low ], [ 5, %other ]
  ret i32 %n
}
define i32 @main() {
  %p = load volatile ptr, ptr @base
  %idx = load volatile i8, ptr @idx
  %q = getelementptr i8, ptr %p, i64 -7
  %r = getelementptr [4 x i32], ptr %p, i8 %idx, i64 3
  %s = getelementptr [4 x i32], ptr %p, i8 %idx, i8 %idx
  %a = icmp eq ptr %q, inttoptr (i64 4294967289 to ptr)
  %b = icmp eq ptr %r, inttoptr (i64 4294967276 to ptr)
  %c = icmp eq ptr %s, inttoptr (i64 4294967256 to ptr)
  %ab = and i1 %a, %b
  %abc = and i1 %ab, %c
  %x = load volatile <4 x i32>, ptr @source
  %sh = shufflevector <4 x i32> %x, <4 x i32> <i32 6, i32 7, i32 8, i32 9>, <4 x i32> <i32 3, i32 6, i32 poison, i32 0>
  %first = extractelement <4 x i32> %sh, i32 0
  %second = extractelement <4 x i32> %sh, i32 1
  %last = extractelement <4 x i32> %sh, i32 3
  %v = add i32 %first, %second
  %n = add i32 %v, %last
  %lo = call i32 @choose(i65 3, i32 %n)
  %hi = call i32 @choose(i65 18446744073709551619, i32 %n)
  %other = call i32 @choose(i65 9, i32 %n)
  %sum = add i32 %lo, %hi
  %total = add i32 %sum, %other
  %out = select i1 %abc, i32 %total, i32 0
  ret i32 %out
}
