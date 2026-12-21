target datalayout = "e-m:e-p:64:64-i64:64-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

@x = global <2 x double> <double -2.25, double 0.125>
declare {<2 x double>, <2 x i32>} @llvm.frexp.v2f64.v2i32(<2 x double>)
declare {<2 x double>, <2 x double>} @llvm.modf.v2f64(<2 x double>)

define i32 @main() {
  %x = load volatile <2 x double>, ptr @x
  %fx = call {<2 x double>, <2 x i32>} @llvm.frexp.v2f64.v2i32(<2 x double> %x)
  %m = extractvalue {<2 x double>, <2 x i32>} %fx, 0
  %e = extractvalue {<2 x double>, <2 x i32>} %fx, 1
  %mx = call {<2 x double>, <2 x double>} @llvm.modf.v2f64(<2 x double> %x)
  %f = extractvalue {<2 x double>, <2 x double>} %mx, 0
  %n = extractvalue {<2 x double>, <2 x double>} %mx, 1
  %a = fcmp oeq <2 x double> %m, <double -0.5625, double 0.5>
  %b = icmp eq <2 x i32> %e, <i32 2, i32 -2>
  %c = fcmp oeq <2 x double> %f, <double -0.25, double 0.125>
  %d = fcmp oeq <2 x double> %n, <double -2.0, double 0.0>
  %ab = and <2 x i1> %a, %b
  %cd = and <2 x i1> %c, %d
  %both = and <2 x i1> %ab, %cd
  %mask = bitcast <2 x i1> %both to i2
  %pass = icmp eq i2 %mask, 3
  %result = select i1 %pass, i32 42, i32 0
  ret i32 %result
}
