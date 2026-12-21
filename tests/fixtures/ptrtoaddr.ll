; Low address bits must come from each pointer separately.
target datalayout = "e-p:64:64:64:32-i64:64-n8:16:32:64-S128"

@object = global i32 42
@address = global i32 ptrtoaddr (ptr @object to i32)
@source = global ptr @object
@tagged = global <2 x ptr> <ptr inttoptr (i64 8589934591 to ptr), ptr inttoptr (i64 12884901905 to ptr)>

define i32 @main() {
  %p = load volatile ptr, ptr @source
  %address = ptrtoaddr ptr %p to i32
  %expected = load volatile i32, ptr @address
  %same = icmp eq i32 %address, %expected
  %v = load volatile <2 x ptr>, ptr @tagged
  %a = ptrtoaddr <2 x ptr> %v to <2 x i32>
  %low = extractelement <2 x i32> %a, i32 0
  %high = extractelement <2 x i32> %a, i32 1
  %one = icmp eq i32 %low, -1
  %two = icmp eq i32 %high, 17
  %both = and i1 %one, %two
  %ok = and i1 %same, %both
  %result = select i1 %ok, i32 42, i32 0
  ret i32 %result
}
