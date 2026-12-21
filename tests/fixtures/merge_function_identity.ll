target datalayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

@functions = global [2 x ptr] [ptr @first, ptr @second]

; Identical bodies, but their addresses must remain distinguishable.
define i32 @first(i32 %x) noinline {
  %r = add i32 %x, 7
  ret i32 %r
}
define i32 @second(i32 %x) noinline {
  %r = add i32 %x, 7
  ret i32 %r
}
define i32 @main() {
  %p = load volatile ptr, ptr @functions
  %q = load volatile ptr, ptr getelementptr ([2 x ptr], ptr @functions, i64 0, i64 1)
  %same = icmp eq ptr %p, %q
  %a = call i32 %p(i32 13)
  %b = call i32 %q(i32 15)
  %sum = add i32 %a, %b
  %result = select i1 %same, i32 99, i32 %sum
  ret i32 %result
}
