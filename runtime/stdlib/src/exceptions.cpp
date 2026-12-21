// Itanium entry points for the single-threaded Scratch guest. The payload
// follows a private header. Only its first field is read by the backend.
#if __has_feature(cxx_exceptions)
#include <exception>
#include <new>
#include <stdexcept>
#include <typeinfo>
#include <string>
#include <stdlib.h>
#include <string.h>

namespace {
struct alignas(16) Exception {
    void *type;
    void (*destroy)(void *);
    unsigned references;
};
struct Catch { Exception *exception; Catch *previous; };
Catch *caught;
int unwinding;

// Throwing bad_alloc must still work when the guest heap is full.
alignas(16) unsigned char emergency[sizeof(Exception) + 128];
bool emergency_used;
Catch emergency_catch;
void dispose(Exception *e) noexcept {
    if (static_cast<void *>(e) == emergency) emergency_used = false;
    else free(e);
}
void retain(Exception *e) noexcept { if (e) ++e->references; }
void release(Exception *e) noexcept {
    if (e && !--e->references) {
        if (e->destroy) e->destroy(e + 1);
        dispose(e);
    }
}
extern "C" [[noreturn]] void __scratch_eh_raise(Exception *, void (*)(Exception *));
extern "C" bool __scratch_eh_is_pointer(void *) noexcept;
[[noreturn]] void uncaught(Exception *e);
[[noreturn]] void raise_exception(Exception *e) {
    if (!e) std::terminate();
    retain(e);
    ++unwinding;
    __scratch_eh_raise(e, uncaught);
}
}

extern "C" {
void *__cxa_allocate_exception(size_t n) noexcept {
    if (n > size_t(-1) - sizeof(Exception)) std::terminate();
    void *storage = malloc(sizeof(Exception) + n);
    if (!storage) {
        if (emergency_used || n > sizeof(emergency) - sizeof(Exception)) std::terminate();
        emergency_used = true;
        storage = emergency;
    }
    return new (storage) Exception{} + 1;
}
void __cxa_free_exception(void *payload) noexcept {
    dispose(static_cast<Exception *>(payload) - 1);
}
[[noreturn]] void __cxa_throw(void *payload, void *type, void (*destroy)(void *)) {
    auto *e = static_cast<Exception *>(payload) - 1;
    e->type = type;
    e->destroy = destroy;
    raise_exception(e);
}
void *__cxa_get_exception_ptr(void *header) noexcept {
    auto *e = static_cast<Exception *>(header);
    void *payload = e + 1;
    if (__scratch_eh_is_pointer(e->type)) memcpy(&payload, e + 1, sizeof(payload));
    return payload;
}
void *__cxa_begin_catch(void *header) noexcept {
    auto *e = static_cast<Exception *>(header);
    auto *node = static_cast<Catch *>(malloc(sizeof(Catch)));
    if (!node) {
        if (emergency_catch.exception) std::terminate();
        node = &emergency_catch;
    }
    caught = new (node) Catch{e, caught};
    --unwinding;
    return __cxa_get_exception_ptr(e);
}
void __cxa_end_catch() {
    auto *node = caught;
    if (!node) std::terminate();
    caught = node->previous;
    auto *e = node->exception;
    if (node == &emergency_catch) node->exception = nullptr;
    else free(node);
    release(e);
}
[[noreturn]] void __cxa_rethrow() {
    // Clang emits end_catch while leaving the original handler. Give the
    // new propagation its own reference, even for nested rethrows.
    raise_exception(caught ? caught->exception : nullptr);
}
[[noreturn]] void __cxa_throw_bad_array_new_length() { throw std::bad_array_new_length(); }
}

namespace {
[[noreturn]] void uncaught(Exception *e) {
    __cxa_begin_catch(e);
    std::terminate();
}
size_t *references(const char *s) {
    return reinterpret_cast<size_t *>(const_cast<char *>(s)) - 1;
}
void drop_message(const char *s) {
    if (!--*references(s)) ::operator delete(references(s));
}
}

_LIBCPP_BEGIN_NAMESPACE_STD
__libcpp_refstring::__libcpp_refstring(const char *s) {
    size_t n = strlen(s) + 1;
    auto *p = new (::operator new(sizeof(size_t) + n)) size_t(1);
    __imp_ = static_cast<char *>(memcpy(p + 1, s, n));
}
__libcpp_refstring::__libcpp_refstring(const __libcpp_refstring& s) noexcept : __imp_(s.__imp_) {
    ++*references(__imp_);
}
__libcpp_refstring& __libcpp_refstring::operator=(const __libcpp_refstring& s) noexcept {
    ++*references(s.__imp_);
    drop_message(__imp_);
    __imp_ = s.__imp_;
    return *this;
}
__libcpp_refstring::~__libcpp_refstring() { drop_message(__imp_); }
_LIBCPP_END_NAMESPACE_STD

_LIBCPP_BEGIN_UNVERSIONED_NAMESPACE_STD
bool uncaught_exception() noexcept { return unwinding != 0; }
int uncaught_exceptions() noexcept { return unwinding; }

exception_ptr::exception_ptr(const exception_ptr& other) noexcept : __ptr_(other.__ptr_) {
    retain(static_cast<Exception *>(__ptr_));
}
exception_ptr& exception_ptr::operator=(const exception_ptr& other) noexcept {
    exception_ptr copy(other);
    swap(*this, copy);
    return *this;
}
exception_ptr::~exception_ptr() noexcept { release(static_cast<Exception *>(__ptr_)); }
exception_ptr current_exception() noexcept {
    exception_ptr result;
    if (caught) {
        retain(caught->exception);
        result.__ptr_ = caught->exception;
    }
    return result;
}
void rethrow_exception(exception_ptr p) { raise_exception(static_cast<Exception *>(p.__ptr_)); }
nested_exception::nested_exception() noexcept : __ptr_(current_exception()) {}
nested_exception::~nested_exception() noexcept = default;
void nested_exception::rethrow_nested() const {
    if (!__ptr_) terminate();
    rethrow_exception(__ptr_);
    __builtin_unreachable();
}

bad_cast::bad_cast() noexcept = default;
bad_cast::~bad_cast() noexcept = default;
const char *bad_cast::what() const noexcept { return "std::bad_cast"; }
bad_typeid::bad_typeid() noexcept = default;
bad_typeid::~bad_typeid() noexcept = default;
const char *bad_typeid::what() const noexcept { return "std::bad_typeid"; }

logic_error::logic_error(const string& s) : __imp_(s.c_str()) {}
logic_error::logic_error(const char *s) : __imp_(s) {}
logic_error::logic_error(const logic_error&) noexcept = default;
logic_error& logic_error::operator=(const logic_error&) noexcept = default;
logic_error::~logic_error() noexcept = default;
const char *logic_error::what() const noexcept { return __imp_.c_str(); }
runtime_error::runtime_error(const string& s) : __imp_(s.c_str()) {}
runtime_error::runtime_error(const char *s) : __imp_(s) {}
runtime_error::runtime_error(const runtime_error&) noexcept = default;
runtime_error& runtime_error::operator=(const runtime_error&) noexcept = default;
runtime_error::~runtime_error() noexcept = default;
const char *runtime_error::what() const noexcept { return __imp_.c_str(); }
domain_error::~domain_error() noexcept = default;
invalid_argument::~invalid_argument() noexcept = default;
length_error::~length_error() noexcept = default;
out_of_range::~out_of_range() noexcept = default;
range_error::~range_error() noexcept = default;
overflow_error::~overflow_error() noexcept = default;
underflow_error::~underflow_error() noexcept = default;
_LIBCPP_END_UNVERSIONED_NAMESPACE_STD
#endif
