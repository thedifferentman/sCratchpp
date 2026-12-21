#pragma once
#include "protocol.hpp"
#ifndef SCRPP_HOST_STRING_LIMIT
#define SCRPP_HOST_STRING_LIMIT 8192
#endif
#include <iomanip>
#include <istream>
#include <ostream>
#include <string>
#include <string_view>
#include <cstdint>
#include <cstring>
#include <type_traits>

// All protocol pointers are guest byte addresses. The player snapshots
// outgoing bytes before the next Scratch block can reuse a stack slot.
namespace scrpp_wire {
struct Reply { int state, result; };

__attribute__((noinline)) inline Reply call(int fd, Op op, const void* ptr, int bytes,
                                            int n, int arg, bool wait) {
    asm volatile(
        "data_setvariableto VARIABLE=\"__scrpp_io_fd\" VALUE=%0;"
        "data_setvariableto VARIABLE=\"__scrpp_io_ptr\" VALUE=%1;"
        "data_setvariableto VARIABLE=\"__scrpp_io_bytes\" VALUE=%2;"
        "data_setvariableto VARIABLE=\"__scrpp_io_n\" VALUE=%3;"
        "data_setvariableto VARIABLE=\"__scrpp_io_arg\" VALUE=%4;"
        "data_setvariableto VARIABLE=\"__scrpp_io_wait\" VALUE=%5;"
        "data_setvariableto VARIABLE=\"__scrpp_io_pending\" VALUE=2;"
        "data_setvariableto VARIABLE=\"__scrpp_io_op\" VALUE=%6"
        :: "r"(fd),"r"(int(uintptr_t(ptr))),"r"(bytes),"r"(n),"r"(arg),"r"(int(wait)),"r"(int(op)) : "memory");
    int pending;
    for (;;) {
        asm volatile("data_variable VARIABLE=\"__scrpp_io_pending\"" : "=r"(pending) :: "memory");
        if (pending != 1) break;
        asm volatile("looks_thinkforsecs MESSAGE=\"\" SECS=0" ::: "memory");
    }
    if (pending) return {1,-1}; // missing or disconnected host
    if (!wait) return {0,0};
    int status, result;
    asm volatile("data_variable VARIABLE=\"__scrpp_io_state\"" : "=r"(status) :: "memory");
    asm volatile("data_variable VARIABLE=\"__scrpp_io_result\"" : "=r"(result) :: "memory");
    return {status,result};
}
template<class T> constexpr Op kind() {
    if constexpr (std::is_same_v<T,bool>) return boolean;
    if constexpr (std::is_floating_point_v<T>) return sizeof(T)==4 ? f32 : f64;
    if constexpr (std::is_pointer_v<T>) return pointer;
    if constexpr (sizeof(T)==1) return character;
    if constexpr (sizeof(T)==2) return std::is_signed_v<T> ? i16 : u16;
    if constexpr (sizeof(T)==4) return std::is_signed_v<T> ? i32 : u32;
    static_assert(sizeof(T)<=8);
    return std::is_signed_v<T> ? i64 : u64;
}
inline int size(std::streamsize n) {return n<0 ? 0 : n>200000 ? 200000 : int(n);}
inline int quote(char d,char e) {return (unsigned char)d + 256*(unsigned char)e;}
}

_LIBCPP_BEGIN_NAMESPACE_STD
namespace __scrpp {
namespace wire = ::scrpp_wire;

// Separate type and symbol names keep existing string streams and the
// SDK's native console objects available in the same bitcode archive.
class stream {
    int fd_;
    mutable int state_=0;
    stream* tie_=nullptr;
#if _LIBCPP_HAS_EXCEPTIONS
    ios_base::iostate mask_=0;
#endif
    int request(wire::Op op, const void* p=nullptr, int bytes=0, int n=0, int arg=0, bool wait=true) const {
#if _LIBCPP_HAS_EXCEPTIONS
        if(mask_) wait=true;
#endif
        auto reply=wire::call(fd_,op,p,bytes,n,arg,wait);
        if(wait || reply.state) state_=reply.state;
#if _LIBCPP_HAS_EXCEPTIONS
        if(op!=wire::state && (state_&mask_)) throw ios_base::failure("host stream");
#endif
        return reply.result;
    }
    stream& send(wire::Op op,const void* p,int len,int arg=0) {
        request(op,p,len,0,arg,false);
        return *this;
    }
    int setting(wire::Op op,int value,int mask=1,bool wait=true) {
        return request(op,nullptr,0,mask,value,wait);
    }
    stream& receive(wire::Op op,void* p,int n,int delim=0) {
        request(op,p,0,n,delim);
        return *this;
    }
    stream& string_in(string& s,wire::Op op,int arg=0) {
        // Bound a single extraction to the SDK heap budget.
        int len=request(op,nullptr,0,SCRPP_HOST_STRING_LIMIT,arg);
        if(len>=0 && !(state_ & ios_base::badbit)) {
            s.resize(len);
            if(len) asm volatile("data_setvariableto VARIABLE=\"__scrpp_io_copy\" VALUE=%0"
                                  :: "r"(int(uintptr_t(s.data()))) : "memory");
        }
        return *this;
    }
    using manip = stream& (*)(stream&);
public:
    using char_type=char;
    using int_type=int;
    using traits_type=char_traits<char>;
    constexpr explicit stream(int fd,stream* tie=nullptr) : fd_(fd),tie_(tie) {}
    stream(const stream&)=delete;
    stream& operator=(const stream&)=delete;
    stream* tie() const {return tie_;}
    stream* tie(stream* p) {auto old=tie_; tie_=p;return old;}
    ios_base::iostate rdstate() const {
        if(fd_) request(wire::state);
        return state_;
    }
    explicit operator bool() const {return !fail();}
    bool operator!() const {return fail();}
    bool good() const {return !rdstate();}
    bool eof() const {return rdstate() & ios_base::eofbit;}
    bool fail() const {return rdstate() & (ios_base::failbit|ios_base::badbit);}
    bool bad() const {return rdstate() & ios_base::badbit;}
#if _LIBCPP_HAS_EXCEPTIONS
    ios_base::iostate exceptions() const {return mask_;}
    void exceptions(ios_base::iostate bits) {
        mask_=bits;
        if(rdstate()&bits)throw ios_base::failure("host stream");
    }
#endif
    void clear(ios_base::iostate bits=ios_base::goodbit) {setting(wire::clear,bits);}
    void setstate(ios_base::iostate bits) {setting(wire::setstate,bits);}
    ios_base::fmtflags flags() const {return request(wire::flags);}
    ios_base::fmtflags flags(ios_base::fmtflags v) {return setting(wire::flags,v);}
    ios_base::fmtflags setf(ios_base::fmtflags v) {return setf(v,v);}
    ios_base::fmtflags setf(ios_base::fmtflags v,ios_base::fmtflags mask) {return setting(wire::setflags,v,mask&32767);}
    void unsetf(ios_base::fmtflags v) {setting(wire::unsetflags,v,0,false);}
    streamsize width() const {return request(wire::width);}
    streamsize width(streamsize n) {return setting(wire::width,wire::size(n));}
    streamsize precision() const {return request(wire::precision);}
    streamsize precision(streamsize n) {return setting(wire::precision,wire::size(n));}
    char fill() const {return char(request(wire::fill));}
    char fill(char c) {return char(setting(wire::fill,c));}
    stream& copyfmt(const stream& s) {setting(wire::copyfmt,s.fd_);tie_=s.tie_;return *this;}
    stream& format(ios_base::fmtflags v,ios_base::fmtflags mask) {
        setting(wire::setflags,v,mask,false);return *this;
    }
    stream& operator<<(manip f) {return f(*this);}
    stream& operator>>(manip f) {return f(*this);}
    // Pinned libc++ manipulators contain a single trivially copyable field.
    stream& operator<<(const __iom_t1& m) {unsetf(__builtin_bit_cast(unsigned,m));return *this;}
    stream& operator<<(const __iom_t2& m) {auto v=__builtin_bit_cast(unsigned,m);return format(v,v);}
    stream& operator<<(const __iom_t3& m) {setting(wire::base,__builtin_bit_cast(int,m),0,false);return *this;}
    stream& operator<<(const __iom_t4<char>& m) {setting(wire::fill,__builtin_bit_cast(char,m),1,false);return *this;}
    stream& operator<<(const __iom_t5& m) {setting(wire::precision,__builtin_bit_cast(int,m),1,false);return *this;}
    stream& operator<<(const __iom_t6& m) {setting(wire::width,__builtin_bit_cast(int,m),1,false);return *this;}
    stream& operator>>(const __iom_t1& m) {return *this<<m;}
    stream& operator>>(const __iom_t2& m) {return *this<<m;}
    stream& operator>>(const __iom_t3& m) {return *this<<m;}
    stream& operator>>(const __iom_t5& m) {return *this<<m;}
    stream& operator>>(const __iom_t6& m) {return *this<<m;}
    template<class T,enable_if_t<is_arithmetic_v<T>,int> =0>
    stream& operator<<(T v) {return send(wire::kind<T>(),&v,sizeof v);}
    template<class T,enable_if_t<is_enum_v<T> && is_convertible_v<T,int>,int> =0>
    stream& operator<<(T v) {return *this<<+v;}
    stream& operator<<(const void* p) {return send(wire::pointer,&p,sizeof p);}
    stream& operator<<(nullptr_t) {return *this<<"nullptr";}
    stream& operator<<(const char* p) {
        if(!p) {setstate(ios_base::badbit);return *this;}
        return send(wire::text,p,int(strlen(p)));
    }
    stream& operator<<(const unsigned char* p) {return *this<<reinterpret_cast<const char*>(p);}
    stream& operator<<(const signed char* p) {return *this<<reinterpret_cast<const char*>(p);}
    stream& operator<<(string_view s) {return send(wire::text,s.data(),int(s.size()));}
    stream& operator<<(const string& s) {return *this<<string_view(s);}
    template<class T> stream& operator<<(const __quoted_output_proxy<char,T>& v) {
        return send(wire::quoted_out,v.__first_,int(v.__last_-v.__first_),wire::quote(v.__delim_,v.__escape_));
    }
    using quoted_string=__quoted_proxy<char,char_traits<char>,allocator<char>>;
    stream& operator<<(const quoted_string& v) {
        return send(wire::quoted_out,v.__string_.data(),int(v.__string_.size()),wire::quote(v.__delim_,v.__escape_));
    }
    stream& operator>>(const quoted_string& v) {
        return string_in(v.__string_,wire::quoted_in,wire::quote(v.__delim_,v.__escape_));
    }
    stream& put(char c) {return send(wire::raw,&c,1);}
    stream& write(const char* s,streamsize n) {return send(wire::raw,s,wire::size(n));}
    stream& flush() {request(wire::flush);return *this;}
    template<class T,enable_if_t<is_arithmetic_v<T>||is_same_v<T,void*>,int> =0>
    stream& operator>>(T& v) {request(wire::kind<T>(),&v,sizeof v);return *this;}
    stream& operator>>(string& s) {return string_in(s,wire::word);}
    template<size_t N> stream& operator>>(char (&s)[N]) {return receive(wire::sized_word,s,N);}
    stream& getline(string& s,char d='\n') {return string_in(s,wire::line,(unsigned char)d);}
    stream& getline(char* s,streamsize n,char d='\n') {return receive(wire::linebuf,s,wire::size(n),(unsigned char)d);}
    stream& get(char* s,streamsize n,char d='\n') {return receive(wire::getbuf,s,wire::size(n),(unsigned char)d);}
    int get() {return request(wire::get);}
    stream& get(char& c) {int v=get(); if(v>=0)c=char(v);return *this;}
    int peek() {return request(wire::peek);}
    stream& ignore(streamsize n=1,int d=traits_type::eof()) {return receive(wire::ignore,nullptr,wire::size(n),d);}
    stream& read(char* s,streamsize n) {return receive(wire::raw,s,wire::size(n));}
    streamsize readsome(char* s,streamsize n) {return request(wire::available,s,0,wire::size(n));}
    stream& unget() {return receive(wire::unget,nullptr,0);}
    stream& putback(char c) {return receive(wire::putback,nullptr,0,(unsigned char)c);}
    streamsize gcount() const {return request(wire::count);}
    int sync() {return request(wire::sync);}
    stream& whitespace() {return receive(wire::ws,nullptr,0);}
};
} // namespace __scrpp

inline __scrpp::stream cout __asm__("__scrpp_cout") {1};
inline __scrpp::stream cin __asm__("__scrpp_cin") {0,&cout};
inline __scrpp::stream cerr __asm__("__scrpp_cerr") {2,&cout};
inline __scrpp::stream clog __asm__("__scrpp_clog") {3};
inline __scrpp::stream& getline(__scrpp::stream& in,string& s,char d='\n') {return in.getline(s,d);}
inline __scrpp::stream& endl(__scrpp::stream& out) {return out.put('\n').flush();}
inline __scrpp::stream& ends(__scrpp::stream& out) {return out.put('\0');}
inline __scrpp::stream& flush(__scrpp::stream& out) {return out.flush();}
inline __scrpp::stream& ws(__scrpp::stream& in) {return in.whitespace();}
#define SCRPP_MANIP(name,v,mask) \
    inline __scrpp::stream& name(__scrpp::stream& s) {return s.format(v,ios_base::mask);}
#define SCRPP_FLAG(name) SCRPP_MANIP(name,ios_base::name,name) SCRPP_MANIP(no##name,0,name)
SCRPP_FLAG(boolalpha)
SCRPP_FLAG(showbase)
SCRPP_FLAG(showpoint)
SCRPP_FLAG(showpos)
SCRPP_FLAG(skipws)
SCRPP_FLAG(unitbuf)
SCRPP_FLAG(uppercase)
SCRPP_MANIP(dec,ios_base::dec,basefield)
SCRPP_MANIP(oct,ios_base::oct,basefield)
SCRPP_MANIP(hex,ios_base::hex,basefield)
SCRPP_MANIP(left,ios_base::left,adjustfield)
SCRPP_MANIP(right,ios_base::right,adjustfield)
SCRPP_MANIP(internal,ios_base::internal,adjustfield)
SCRPP_MANIP(fixed,ios_base::fixed,floatfield)
SCRPP_MANIP(scientific,ios_base::scientific,floatfield)
SCRPP_MANIP(hexfloat,ios_base::floatfield,floatfield)
SCRPP_MANIP(defaultfloat,0,floatfield)
#undef SCRPP_FLAG
#undef SCRPP_MANIP
_LIBCPP_END_NAMESPACE_STD
