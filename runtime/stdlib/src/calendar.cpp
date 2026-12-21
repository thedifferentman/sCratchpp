#include <time.h>
#include <limits.h>
#include <errno.h>

namespace {
constexpr int month_days[]={31,28,31,30,31,30,31,31,30,31,30,31};
constexpr const char* months[]={"January","February","March","April","May","June",
                                "July","August","September","October","November","December"};
constexpr const char* weekdays[]={"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
long floor_div(long x,long d) { return x/d - (x%d<0); }
bool leap(long y) { return y%4==0 && (y%100!=0 || y%400==0); }
int length(long y,int m) { return month_days[m]+(m==1 && leap(y)); }
long jan1(long year) {
    long y=year-1;
    return 365*y + floor_div(y,4) - floor_div(y,100) + floor_div(y,400) - 719162;
}
int weekday(long day) { return ((day+4)%7+7)%7; }

bool split(time_t seconds,tm& result) {
    long days=floor_div(seconds,86400);
    int s=seconds%86400;
    if (s<0) s+=86400;
    // A Gregorian cycle contains exactly 146097 days. The mean-year
    // estimate is at most one year off even for dates before 1970.
    long year=1970+floor_div(days*400,146097);
    if (days<jan1(year)) --year;
    else if (days>=jan1(year+1)) ++year;
    if (year-1900<INT_MIN || year-1900>INT_MAX) { errno=EOVERFLOW; return false; }
    int yday=days-jan1(year),day=yday,month=0;
    while (day>=length(year,month)) { day-=length(year,month); ++month; }
    result={s%60,s/60%60,s/3600,day+1,month,int(year-1900),weekday(days),yday,0};
    return true;
}

struct Writer {
    char* out;
    size_t room;
    void put(char c) { if (room) { *out++=c; --room; } }
    void text(const char* p,int limit=INT_MAX) { while (*p && limit-->0) put(*p++); }
    void number(long n,int width,char pad='0') {
        if (n<0) { put('-'); n=-n; --width; }
        char digits[20]; int used=0;
        do { digits[used++]=char('0'+n%10); n/=10; } while (n);
        while (width-->used) put(pad);
        while (used) put(digits[--used]);
    }
    void format(const char* p,const tm& t) {
        long year=t.tm_year+1900L;
        for (; *p && room; ++p) {
            if (*p!='%') { put(*p); continue; }
            ++p;
            if (*p=='E' || *p=='O') ++p;
            switch (*p) {
            case '%': put('%'); break;
            case 'n': put('\n'); break;
            case 't': put('\t'); break;
            case 'a': case 'A':
                if (unsigned(t.tm_wday)>6) { room=0; return; }
                text(weekdays[t.tm_wday],*p=='a'?3:INT_MAX); break;
            case 'b': case 'B': case 'h':
                if (unsigned(t.tm_mon)>11) { room=0; return; }
                text(months[t.tm_mon],*p=='B'?INT_MAX:3); break;
            case 'Y': number(year,4); break;
            case 'y': number((year%100+100)%100,2); break;
            case 'C': number(floor_div(year,100),2); break;
            case 'm': number(t.tm_mon+1,2); break;
            case 'd': case 'e': number(t.tm_mday,2,*p=='e'?' ':'0'); break;
            case 'j': number(t.tm_yday+1,3); break;
            case 'w': number(t.tm_wday,1); break;
            case 'u': number(t.tm_wday?t.tm_wday:7,1); break;
            case 'U': number((t.tm_yday+7-t.tm_wday)/7,2); break;
            case 'W': number((t.tm_yday+7-(t.tm_wday+6)%7)/7,2); break;
            case 'V': case 'g': case 'G': {
                // The Thursday of an ISO week determines its week-year.
                long thursday=jan1(year)+t.tm_yday+3-(t.tm_wday+6)%7;
                long y=year+(thursday>=jan1(year+1))-(thursday<jan1(year));
                if (*p=='V') number((thursday-jan1(y))/7+1,2);
                else if (*p=='G') number(y,4);
                else number((y%100+100)%100,2);
                break;
            }
            case 'H': number(t.tm_hour,2); break;
            case 'I': number((t.tm_hour+11)%12+1,2); break;
            case 'M': number(t.tm_min,2); break;
            case 'S': number(t.tm_sec,2); break;
            case 'p': text(t.tm_hour<12?"AM":"PM"); break;
            case 'z': text("+0000"); break;
            case 'Z': text("UTC"); break;
            case 'F': format("%Y-%m-%d",t); break;
            case 'x': case 'D': format("%m/%d/%y",t); break;
            case 'X': case 'T': format("%H:%M:%S",t); break;
            case 'c': format("%a %b %e %T %Y",t); break;
            case 'r': format("%I:%M:%S %p",t); break;
            case 'R': format("%H:%M",t); break;
            default: room=0; return;
            }
        }
    }
};
}
extern "C" {
double difftime(time_t a,time_t b) {
    return a>=b ? double((unsigned long)a-b) : -double((unsigned long)b-a);
}
tm* gmtime(const time_t* value) {
    static tm result;
    return split(*value,result)?&result:nullptr;
}
tm* localtime(const time_t* value) { return gmtime(value); }
time_t mktime(tm* t) {
    long carry=floor_div(t->tm_mon,12), year=t->tm_year+1900L+carry;
    int month=t->tm_mon-12*carry;
    long days=jan1(year)+t->tm_mday-1;
    for (int m=0;m<month;++m) days+=length(year,m);
    long seconds=((days*24+t->tm_hour)*60+t->tm_min)*60+t->tm_sec;
    return split(seconds,*t) ? seconds : -1;
}
size_t strftime(char* dst,size_t capacity,const char* fmt,const tm* t) {
    Writer w{dst,capacity};
    w.format(fmt,*t);
    if (!w.room) return 0;
    *w.out=0;
    return capacity-w.room;
}
size_t strftime_l(char* dst,size_t capacity,const char* fmt,const tm* t,locale_t) {
    return strftime(dst,capacity,fmt,t);
}
char* asctime(const tm* t) {
    static char buffer[26];
    if (!strftime(buffer,sizeof buffer,"%a %b %e %T %Y\n",t)) { errno=EOVERFLOW; return nullptr; }
    return buffer;
}
char* ctime(const time_t* value) {
    tm* calendar=localtime(value);
    return calendar?asctime(calendar):nullptr;
}
}
