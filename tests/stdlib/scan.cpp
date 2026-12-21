#include <cstdio>
#include <cinttypes>
#include <cstring>
#include <cstdarg>

static int parse(const char* input,const char* fmt,...) {
    va_list args;
    va_start(args,fmt);
    int count=std::vsscanf(input,fmt,args);
    va_end(args);
    return count;
}
int main() {
    int i=0,n=0;
    std::uint64_t u=0;
    char text[12]{},c=0;
    if (std::sscanf(" -0x2a 18446744073709551615 skip abc!","%i %" SCNu64 " %*s %3[a-z]%n%c",
                    &i,&u,text,&n,&c)!=4 || i!=-42 || u!=UINT64_MAX || std::strcmp(text,"abc") ||
                    n!=36 || c!='!') return 1;
    double d; float f; long double ld;
    if (parse("-1.25e+2 0x1.4p+1 3.5","%lf %a %Lf",&d,&f,&ld)!=3 ||
        d!=-125 || f!=2.5f || ld!=3.5L) return 2;
    signed char a; unsigned short b; long long z;
    if (std::sscanf("-7 077 42:xyz","%hhd %ho %lld:%[^!]",&a,&b,&z,text)!=4 ||
        a!=-7 || b!=63 || z!=42 || std::strcmp(text,"xyz")) return 3;
    if (std::sscanf("","%d",&i)!=EOF || std::sscanf("not","%d",&i)!=0 ||
        std::sscanf("23%46","%2d%%%d",&i,&n)!=2 || i!=23 || n!=46) return 4;
    if (std::strtoimax("-42",nullptr,10)!=-42 || std::strtoumax("ff",nullptr,16)!=255 ||
        std::imaxabs(-3)!=3 || std::imaxdiv(23,4).rem!=3) return 5;
    if (std::snprintf(text,sizeof text,"%" PRIdMAX,intmax_t(-123))!=4 || std::strcmp(text,"-123")) return 6;
    return 0;
}
