target datalayout = "e-p:64:64:64:13-i64:64-n8:16:32:64-S128"

@tagged = global <2 x ptr> <ptr inttoptr (i64 65535 to ptr), ptr inttoptr (i64 8197 to ptr)>
define i32 @main() {
  %v = load volatile <2 x ptr>, ptr @tagged
  %p = extractelement <2 x ptr> %v, i32 1
  %scalar = ptrtoaddr ptr %p to i13
  %a = ptrtoaddr <2 x ptr> %v to <2 x i13>
  %packed = bitcast <2 x i13> %a to i26
  %one = icmp eq i26 %packed, 49151
  %two = icmp eq i13 %scalar, 5
  %ok = and i1 %one, %two
  %result = select i1 %ok, i32 42, i32 0
  ret i32 %result
}
