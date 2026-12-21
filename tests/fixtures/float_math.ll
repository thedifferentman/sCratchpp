target datalayout = "e-m:e-p:64:64-i64:64-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

@x = global double 1.0
declare {double, double} @llvm.sincos.f64(double)
declare double @llvm.log2.f64(double)
declare double @llvm.exp2.f64(double)
declare double @llvm.pow.f64(double,double)
declare float @llvm.powi.f32.i32(float,i32)
declare float @llvm.ldexp.f32.i32(float,i32)

define i32 @main() {
entry:
  %x = load volatile double, ptr @x
  %sc = call {double, double} @llvm.sincos.f64(double %x)
  %s = extractvalue {double, double} %sc, 0
  %c = extractvalue {double, double} %sc, 1
  %y = call double @llvm.exp2.f64(double %x)
  %z = call double @llvm.log2.f64(double %y)
  %p = call double @llvm.pow.f64(double %y, double 3.0)
  %i = call float @llvm.powi.f32.i32(float 2.0, i32 -3)
  %l = call float @llvm.ldexp.f32.i32(float %i, i32 5)
  %ok1 = fcmp ogt double %s, 0.84147098480
  %e1 = select i1 %ok1, i32 0, i32 1
  %ok2 = fcmp olt double %s, 0.84147098481
  %e2 = select i1 %ok2, i32 %e1, i32 2
  %ok3 = fcmp ogt double %c, 0.54030230586
  %e3 = select i1 %ok3, i32 %e2, i32 3
  %ok4 = fcmp olt double %c, 0.54030230587
  %e4 = select i1 %ok4, i32 %e3, i32 4
  %ok5 = fcmp oeq double %z, 1.0
  %e5 = select i1 %ok5, i32 %e4, i32 5
  %ok6 = fcmp oeq double %p, 8.0
  %e6 = select i1 %ok6, i32 %e5, i32 6
  %ok7 = fcmp oeq float %l, 4.0
  %e7 = select i1 %ok7, i32 %e6, i32 7
  ret i32 %e7
}
