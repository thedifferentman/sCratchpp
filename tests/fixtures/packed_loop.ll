target datalayout = "e-p:64:64-i64:64-n8:16:32:64-S128"
@packed = global <4 x i13> <i13 1, i13 4000, i13 -2, i13 3>
@idx = global i32 1
@indices = global <2 x i32> <i32 -1, i32 1>
@array = global [3 x i32] [i32 7, i32 10, i32 20]
declare i13 @llvm.vector.reduce.add.v4i13(<4 x i13>)
declare i32 @llvm.vector.reduce.add.v4i32(<4 x i32>)
define i32 @main() {
  %v = load volatile <4 x i13>, ptr @packed
  %k = load volatile i32, ptr @idx
  %edited = insertelement <4 x i13> %v, i13 4095, i32 %k
  %twice = add <4 x i13> %edited, %edited
  %x = extractelement <4 x i13> %twice, i32 %k
  %ok0 = icmp eq i13 %x, -2
  %sum = call i13 @llvm.vector.reduce.add.v4i13(<4 x i13> %twice)
  %ok1 = icmp eq i13 %sum, 2
  %extended = sext <4 x i13> %twice to <4 x i32>
  %total = call i32 @llvm.vector.reduce.add.v4i32(<4 x i32> %extended)
  %ok2 = icmp eq i32 %total, 2
  %indices = load volatile <2 x i32>, ptr @indices
  %ptrs = getelementptr i32, ptr getelementptr (i32, ptr @array, i32 1), <2 x i32> %indices
  %p = extractelement <2 x ptr> %ptrs, i32 0
  %q = extractelement <2 x ptr> %ptrs, i32 1
  %a = load i32, ptr %p
  %b = load i32, ptr %q
  %diff = sub i32 %b, %a
  %ok3 = icmp eq i32 %diff, 13
  %left = and i1 %ok0, %ok1
  %right = and i1 %ok2, %ok3
  %ok = and i1 %left, %right
  %r = zext i1 %ok to i32
  ret i32 %r
}
