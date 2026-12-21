target datalayout = "e-m:e-p:64:64-i64:64-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"

@a = global float 2.0

define i32 @main() {
entry:
  %one = atomicrmw volatile fadd ptr @a, float 3.0 seq_cst
  %two = atomicrmw fsub ptr @a, float 6.0 monotonic
  %three = atomicrmw fmax ptr @a, float 0x7FF8000000000000 acquire
  %four = atomicrmw fmin ptr @a, float -3.0 release
  %five = atomicrmw fmaximum ptr @a, float 0.0 acq_rel
  %six = atomicrmw fminimum ptr @a, float 0x7FF8000000000000 seq_cst
  %end = load atomic float, ptr @a seq_cst, align 4
  %ok1 = fcmp oeq float %one, 2.0
  %e1 = select i1 %ok1, i32 0, i32 1
  %ok2 = fcmp oeq float %two, 5.0
  %e2 = select i1 %ok2, i32 %e1, i32 2
  %ok3 = fcmp oeq float %three, -1.0
  %e3 = select i1 %ok3, i32 %e2, i32 3
  %ok4 = fcmp oeq float %four, -1.0
  %e4 = select i1 %ok4, i32 %e3, i32 4
  %ok5 = fcmp oeq float %five, -3.0
  %e5 = select i1 %ok5, i32 %e4, i32 5
  %ok6 = fcmp oeq float %six, 0.0
  %e6 = select i1 %ok6, i32 %e5, i32 6
  %ok7 = fcmp uno float %end, %end
  %e7 = select i1 %ok7, i32 %e6, i32 7
  ret i32 %e7
}
