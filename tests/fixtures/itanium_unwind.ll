; A miss on a catch-only pad must skip the entire handler. The filter
; then rejects @other, and a resumed exception reaches the outer invoke.
target datalayout = "e-m:e-p:64:64-i64:64-n8:16:32:64-S128"
target triple = "x86_64-unknown-linux-gnu"
@type = global i8 1
@other = global i8 2
@object = global ptr @type
@trace = global i32 0
declare i32 @__gxx_personality_v0(...)
declare void @__scratch_eh_raise(ptr, ptr) noreturn
declare i32 @llvm.eh.typeid.for.p0(ptr)

define void @uncaught(ptr %exception) {
  unreachable
}

; Keep the three unwind boundaries separate even under whole-program Oz.
define void @inner() noinline personality ptr @__gxx_personality_v0 {
entry:
  invoke void @__scratch_eh_raise(ptr @object, ptr @uncaught)
    to label %bad unwind label %miss
bad:
  ret void
miss:
  %ignored = landingpad { ptr, i32 } catch ptr @other
  store volatile i32 7, ptr @trace
  ret void
}

define void @outer() noinline personality ptr @__gxx_personality_v0 {
entry:
  invoke void @inner() to label %bad unwind label %filter
bad:
  ret void
filter:
  %ex = landingpad {ptr, i32} filter [1 x ptr] [ptr @other]
  %id = extractvalue {ptr, i32} %ex, 1
  store volatile i32 %id, ptr @trace
  resume {ptr, i32} %ex
}

define i32 @main() personality ptr @__gxx_personality_v0 {
entry:
  invoke void @outer() to label %bad unwind label %handle
bad:
  ret i32 1
handle:
  %from = phi i32 [43, %entry]
  %caught = landingpad {ptr, i32} catch ptr @type catch ptr null
  %selector = extractvalue {ptr, i32} %caught, 1
  %wanted = call i32 @llvm.eh.typeid.for.p0(ptr @type)
  %ok = icmp eq i32 %selector, %wanted
  %trace = load volatile i32, ptr @trace
  %result = add i32 %trace, %from
  %exit = select i1 %ok, i32 %result, i32 2
  ret i32 %exit
}
