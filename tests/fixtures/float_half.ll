target datalayout = "e-m:e-p:64:64-i64:64-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

@h = global half 0xH3C00
@b = global bfloat 0xR4000
@d = global double 0x3FF0100000000001
declare i1 @llvm.is.fpclass.bf16(bfloat, i32 immarg)
declare half @llvm.sqrt.f16(half)
declare bfloat @llvm.fma.bf16(bfloat, bfloat, bfloat)

define i32 @main() {
entry:
  %h = load volatile half, ptr @h
  %b = load volatile bfloat, ptr @b
  %d = load volatile double, ptr @d
  %sum = fadd half %h, 0xH4000
  %i = fptosi half %sum to i32
  %s = call half @llvm.sqrt.f16(half 0xH4400)
  %f = fpext half %s to float
  %a = call bfloat @llvm.fma.bf16(bfloat %b, bfloat %b, bfloat 0xRBF80)
  %q = fdiv bfloat %a, %b
  %j = bitcast bfloat %q to i16
  %n = fptrunc double %d to bfloat
  %m = bitcast bfloat %n to i16
  %t = sitofp i32 -257 to bfloat
  %u = fptosi bfloat %t to i32
  %class = call i1 @llvm.is.fpclass.bf16(bfloat 0xR0001, i32 128)
  %v = fadd <2 x bfloat> <bfloat 0xR4000, bfloat 0xR4000>, <bfloat 0xR4040, bfloat 0xR4080>
  %wide = fpext <2 x bfloat> %v to <2 x double>
  %six = extractelement <2 x double> %wide, i32 1
  %ok1 = icmp eq i32 %i, 3
  %e1 = select i1 %ok1, i32 0, i32 1
  %ok2 = fcmp oeq float %f, 2.0
  %e2 = select i1 %ok2, i32 %e1, i32 2
  %ok3 = icmp eq i16 %j, 16320
  %e3 = select i1 %ok3, i32 %e2, i32 3
  %ok4 = icmp eq i16 %m, 16257
  %e4 = select i1 %ok4, i32 %e3, i32 4
  %ok5 = icmp eq i32 %u, -256
  %e5 = select i1 %ok5, i32 %e4, i32 5
  %ok6 = icmp eq i1 %class, true
  %e6 = select i1 %ok6, i32 %e5, i32 6
  %ok7 = fcmp oeq double %six, 6.0
  %e7 = select i1 %ok7, i32 %e6, i32 7
  ret i32 %e7
}
