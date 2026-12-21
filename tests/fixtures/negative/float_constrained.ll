target datalayout = "e-m:e-p:64:64-i64:64-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

declare float @llvm.experimental.constrained.fadd.f32(float, float, metadata, metadata)
define i32 @main() {
  %x = call float @llvm.experimental.constrained.fadd.f32(float 1.0, float 2.0, metadata !"round.dynamic", metadata !"fpexcept.strict")
  %i = fptosi float %x to i32
  ret i32 %i
}
