target datalayout = "e-p:64:64-i64:64-n8:16:32:64-S128"

declare void @llvm.prefetch.p0(ptr, i32 immarg, i32 immarg, i32 immarg)
declare ptr @llvm.launder.invariant.group.p0(ptr)
declare ptr @llvm.strip.invariant.group.p0(ptr)

@data = global i32 0
@source = global ptr @data
@bad = global ptr inttoptr (i64 -1 to ptr)

define i32 @main() {
  %invalid = load volatile ptr, ptr @bad
  call void @llvm.prefetch.p0(ptr %invalid, i32 0, i32 3, i32 1)
  %p = load volatile ptr, ptr @source
  %fresh = call ptr @llvm.launder.invariant.group.p0(ptr %p)
  call void @llvm.prefetch.p0(ptr %fresh, i32 1, i32 1, i32 1)
  store volatile i32 42, ptr %fresh
  %raw = call ptr @llvm.strip.invariant.group.p0(ptr %fresh)
  %addr = ptrtoaddr ptr %raw to i64
  %orig = ptrtoint ptr @data to i64
  %same = icmp eq i64 %addr, %orig
  %n = load volatile i32, ptr %raw
  %result = select i1 %same, i32 %n, i32 0
  ret i32 %result
}
