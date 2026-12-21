#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <limits.h>
#include <ctype.h>
#include <string.h>
#include <errno.h>

namespace {
// Keep just one lookahead byte, which can always be put back on a FILE.
// The string instantiation has no references to console I/O.
template<bool stream> struct Reader {
    FILE* file;
    const unsigned char* text;
    int pending=-2, count=0, remaining=INT_MAX;
    int peek() {
        if (!remaining) return EOF;
        if (pending==-2) {
            if constexpr (stream) pending=fgetc(file);
            else pending=*text ? *text : EOF;
        }
        return pending;
    }
    int take() {
        int c=peek();
        if (c!=EOF) {
            if constexpr (!stream) ++text;
            pending=-2; ++count; --remaining;
        }
        return c;
    }
    void spaces() { while (isspace(peek())) take(); }
    ~Reader() { if constexpr (stream) if (pending>=0) ungetc(pending,file); }
};

enum Length { normal, hh, h, l, ll, big };
void store(void* dst,Length length,uint64_t x) {
    // Signed and unsigned values share a little-endian representation.
    size_t size=length==hh?1:length==h?2:length==normal?4:8;
    memcpy(dst,&x,size);
}

int digit(int c) {
    if (c>='0' && c<='9') return c-'0';
    c=tolower(c);
    return c>='a' && c<='f' ? c-'a'+10 : 16;
}

template<bool stream> bool integer(Reader<stream>& in,int base,uint64_t& n) {
    bool neg=in.peek()=='-';
    if (neg || in.peek()=='+') in.take();
    bool valid=false;
    if (in.peek()=='0' && (!base || base==16)) {
        in.take(); valid=true;
        if (tolower(in.peek())=='x') { in.take(); base=16; valid=false; }
        else if (!base) base=8;
    }
    if (!base) base=10;
    n=0;
    while (digit(in.peek())<base) {
        valid=true;
        n=n*base+digit(in.take());
    }
    if (neg) n=0-n;
    return valid;
}

// Grow only for long floating-point tokens. Reuse the SDK's rounded
// conversions instead of accumulating decimal digits in a binary float.
struct Token {
    char local[48];
    char* data=local;
    size_t used=0,capacity=sizeof local;
    ~Token() { if (data!=local) free(data); }
    bool append(int c) {
        if (used+1==capacity) {
            auto next=(char*)malloc(capacity*2);
            if (!next) return false;
            memcpy(next,data,used);
            if (data!=local) free(data);
            data=next;
            capacity*=2;
        }
        data[used++]=char(c);
        return true;
    }
};

template<bool stream> bool floating(Reader<stream>& in,Length length,void* dst) {
    Token s;
    auto consume=[&]() { return s.append(in.take()); };
    auto word=[&](const char* p) {
        while (*p) if (tolower(in.peek())!=*p++ || !consume()) return false;
        return true;
    };
    if ((in.peek()=='+' || in.peek()=='-') && !consume()) return false;
    if (tolower(in.peek())=='i') {
        if (!word("inf") || (tolower(in.peek())=='i' && !word("inity"))) return false;
    } else if (tolower(in.peek())=='n') {
        if (!word("nan")) return false;
        if (in.peek()=='(') {
            if (!consume()) return false;
            while (isalnum(in.peek()) || in.peek()=='_') if (!consume()) return false;
            if (in.peek()!=')' || !consume()) return false;
        }
    } else {
        bool hex=false,any=false;
        if (in.peek()=='0') {
            if (!consume()) return false;
            if (tolower(in.peek())=='x') { hex=true; if (!consume()) return false; }
            else any=true;
        }
        for (int part=0;part<2;++part) {
            while (digit(in.peek())<(hex?16:10)) { any=true; if (!consume()) return false; }
            if (part || in.peek()!='.') break;
            if (!consume()) return false;
        }
        if (!any) return false;
        if (tolower(in.peek())==(hex?'p':'e')) {
            if (!consume()) return false;
            if ((in.peek()=='+' || in.peek()=='-') && !consume()) return false;
            if (!isdigit(in.peek())) return false;
            while (isdigit(in.peek())) if (!consume()) return false;
        }
    }
    s.data[s.used]=0;
    if (!dst) return true;
    char* end;
    if (length==normal) *static_cast<float*>(dst)=strtof(s.data,&end);
    else if (length==big) *static_cast<long double*>(dst)=strtold(s.data,&end);
    else *static_cast<double*>(dst)=strtod(s.data,&end);
    return end==s.data+s.used;
}

template<bool stream> int scan(Reader<stream>& in,const char* format,va_list args) {
    int assigned=0;
    bool converted=false;
    while (*format) {
        in.remaining=INT_MAX;
        int spec=(unsigned char)*format++;
        if (isspace(spec)) { in.spaces(); continue; }
        if (spec!='%' || *format=='%') {
            if (spec=='%') ++format;
            if (in.peek()==EOF) return converted?assigned:EOF;
            if (spec!=in.peek()) break;
            in.take(); continue;
        }
        bool skip=*format=='*';
        if (skip) ++format;
        int width=0;
        while (isdigit(*format)) {
            int d=*format++-'0';
            width=width>(INT_MAX-d)/10 ? INT_MAX : width*10+d;
        }
        Length length=normal;
        switch (*format) {
        case 'h': ++format; length=h; if (*format=='h') { ++format; length=hh; } break;
        case 'l': ++format; length=l; if (*format=='l') { ++format; length=ll; } break;
        case 'L': ++format; length=big; break;
        case 'j': case 't': case 'z': ++format; length=l; break;
        }
        if (!*format) break;
        spec=*format++;
        if (spec=='n') {
            if (!skip) store(va_arg(args,void*),length,in.count);
            converted=true; continue;
        }
        if (spec!='c' && spec!='[') in.spaces();
        if (in.peek()==EOF) return converted?assigned:EOF;
        in.remaining=width ? width : spec=='c' ? 1 : INT_MAX;
        void* dst=skip?nullptr:va_arg(args,void*);
        if (spec=='s' || spec=='c' || spec=='[') {
            if (length!=normal) { errno=EINVAL; break; }
            unsigned char set[256];
            bool invert=false;
            if (spec=='[') {
                memset(set,0,sizeof set);
                if (*format=='^') { invert=true; ++format; }
                if (*format==']') { set[']']=1; ++format; }
                while (*format && *format!=']') {
                    unsigned a=(unsigned char)*format++;
                    if (*format=='-' && format[1] && format[1]!=']' && a<=(unsigned char)format[1]) {
                        unsigned b=(unsigned char)format[1]; format+=2;
                        for (;a<=b;++a) set[a]=1;
                    } else set[a]=1;
                }
                if (!*format) break;
                ++format;
            }
            int n=0;
            while (in.peek()!=EOF) {
                int c=in.peek();
                if ((spec=='s' && isspace(c)) || (spec=='[' && (bool(set[c])==invert))) break;
                in.take();
                if (dst) static_cast<char*>(dst)[n]=char(c);
                ++n;
            }
            if (!n) break;
            if (spec=='c' && in.remaining) return converted?assigned:EOF;
            if (spec!='c' && dst) static_cast<char*>(dst)[n]=0;
        } else if (strchr("diouxXp",spec)) {
            int base=spec=='i'?0:spec=='o'?8:spec=='d'||spec=='u'?10:16;
            uint64_t value;
            if (!integer(in,base,value)) break;
            if (dst) store(dst,spec=='p'?l:length,value);
        } else if (strchr("aAeEfFgG",spec)) {
            if (!floating(in,length,dst)) break;
        } else { errno=EINVAL; break; }
        converted=true;
        if (!skip) ++assigned;
    }
    return assigned;
}
}
extern "C" {
int vfscanf(FILE* f,const char* fmt,va_list args) {
    Reader<true> input{f,nullptr};
    va_list copy; va_copy(copy,args);
    int n=scan(input,fmt,copy); va_end(copy); return n;
}
int vsscanf(const char* s,const char* fmt,va_list args) {
    Reader<false> input{nullptr,(const unsigned char*)s};
    va_list copy; va_copy(copy,args);
    int n=scan(input,fmt,copy); va_end(copy); return n;
}
int vscanf(const char* fmt,va_list args) { return vfscanf(stdin,fmt,args); }
int fscanf(FILE* f,const char* fmt,...) {
    va_list a; va_start(a,fmt); int n=vfscanf(f,fmt,a); va_end(a); return n;
}
int scanf(const char* fmt,...) {
    va_list a; va_start(a,fmt); int n=vscanf(fmt,a); va_end(a); return n;
}
int sscanf(const char* s,const char* fmt,...) {
    va_list a; va_start(a,fmt); int n=vsscanf(s,fmt,a); va_end(a); return n;
}
}
