target datalayout = "e-m:e-p:64:64-i64:64-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

@a = global <4 x float> <float 0x4170000000000000, float 1.0, float 0xC170000000000000, float 2.0>
declare float @llvm.vector.reduce.fadd.v4f32(float, <4 x float>)
declare double @llvm.vector.reduce.fmul.v2f64(double, <2 x double>)
declare float @llvm.vector.reduce.fmin.v2f32(<2 x float>)
declare float @llvm.vector.reduce.fmax.v2f32(<2 x float>)
declare float @llvm.vector.reduce.fminimum.v2f32(<2 x float>)
declare float @llvm.vector.reduce.fmaximum.v2f32(<2 x float>)

define i32 @main() {
entry:
  %v = load volatile <4 x float>, ptr @a
  %sum = call float @llvm.vector.reduce.fadd.v4f32(float 0.0, <4 x float> %v)
  %prod = call double @llvm.vector.reduce.fmul.v2f64(double -2.0, <2 x double> <double 3.0, double 4.0>)
  %min = call float @llvm.vector.reduce.fmin.v2f32(<2 x float> <float 0x7FF8000000000000, float 3.0>)
  %max = call float @llvm.vector.reduce.fmax.v2f32(<2 x float> <float -0.0, float 0.0>)
  %positive = bitcast float %max to i32
  %minus = call float @llvm.vector.reduce.fminimum.v2f32(<2 x float> <float 0.0, float -0.0>)
  %negative = bitcast float %minus to i32
  %nan = call float @llvm.vector.reduce.fmaximum.v2f32(<2 x float> <float 0.0, float 0x7FF8000000000000>)
  %ok1 = fcmp oeq float %sum, 2.0
  %e1 = select i1 %ok1, i32 0, i32 1
  %ok2 = fcmp oeq double %prod, -24.0
  %e2 = select i1 %ok2, i32 %e1, i32 2
  %ok3 = fcmp oeq float %min, 3.0
  %e3 = select i1 %ok3, i32 %e2, i32 3
  %ok4 = icmp eq i32 %positive, 0
  %e4 = select i1 %ok4, i32 %e3, i32 4
  %ok5 = icmp eq i32 %negative, -2147483648
  %e5 = select i1 %ok5, i32 %e4, i32 5
  %ok6 = fcmp uno float %nan, %nan
  %e6 = select i1 %ok6, i32 %e5, i32 6
  ret i32 %e6
}
