target datalayout = "e-m:e-p:64:64-i64:64-n8:16:32:64-S128"
declare i32 @custom_personality(...)
define i32 @main() personality ptr @custom_personality {
  ret i32 0
}
