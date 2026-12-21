target datalayout = "e-m:e-p:64:64-i64:64-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

@a = global i128 1267650600228229542234191560705
@b = global i65 -18446744073709551616
@c = global double -3.75

declare i65 @llvm.fptosi.sat.i65.f64(double)
declare i9 @llvm.fptoui.sat.i9.f32(float)

define i32 @main() {
entry:
  ; 2^100 + 2^47 + 1 is just above a binary64 midpoint.
  %a = load volatile i128, ptr @a
  %f = uitofp i128 %a to double
  %x = fptoui double %f to i129
  %b = load volatile i65, ptr @b
  %g = sitofp i65 %b to float
  %y = fptosi float %g to i65
  %c = load volatile double, ptr @c
  %z = fptosi double %c to i257
  %tie = uitofp i128 1267650600228229542234191560704 to double
  %t = fptoui double %tie to i128
  %ov = uitofp i257 -1 to float
  %inf = bitcast float %ov to i32
  %v = sitofp <2 x i65> <i65 -256, i65 1> to <2 x double>
  %w = fptosi <2 x double> %v to <2 x i65>
  %j = extractelement <2 x i65> %w, i32 1
  %k = extractelement <2 x i65> %w, i32 0
  %ok1 = icmp eq i129 %x, 1267650600228229682971679916032
  %e1 = select i1 %ok1, i32 0, i32 1
  %ok2 = icmp eq i65 %y, -18446744073709551616
  %e2 = select i1 %ok2, i32 %e1, i32 2
  %ok3 = icmp eq i257 %z, -3
  %e3 = select i1 %ok3, i32 %e2, i32 3
  %ok4 = icmp eq i128 %t, 1267650600228229401496703205376
  %e4 = select i1 %ok4, i32 %e3, i32 4
  %ok5 = icmp eq i32 %inf, 2139095040
  %e5 = select i1 %ok5, i32 %e4, i32 5
  %ok6 = icmp eq i65 %j, 1
  %e6 = select i1 %ok6, i32 %e5, i32 6
  %ok7 = icmp eq i65 %k, -256
  %e7 = select i1 %ok7, i32 %e6, i32 7
  %sat = call i65 @llvm.fptosi.sat.i65.f64(double 0xFFF0000000000000)
  %nan = call i65 @llvm.fptosi.sat.i65.f64(double 0x7FF8000000000000)
  %high = call i9 @llvm.fptoui.sat.i9.f32(float 1024.0)
  %low = call i9 @llvm.fptoui.sat.i9.f32(float -1.0)
  %ok8 = icmp eq i65 %sat, -18446744073709551616
  %ok9 = icmp eq i65 %nan, 0
  %ok10 = icmp eq i9 %high, 511
  %ok11 = icmp eq i9 %low, 0
  %e8 = select i1 %ok8, i32 %e7, i32 8
  %e9 = select i1 %ok9, i32 %e8, i32 9
  %e10 = select i1 %ok10, i32 %e9, i32 10
  %e11 = select i1 %ok11, i32 %e10, i32 11
  ret i32 %e11
}
