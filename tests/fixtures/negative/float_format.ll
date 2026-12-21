target datalayout = "e-m:e-p:64:64-i64:64-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

@g = global fp128 zeroinitializer
define i32 @main() {
  %x = load volatile fp128, ptr @g
  %i = fptosi fp128 %x to i32
  ret i32 %i
}
