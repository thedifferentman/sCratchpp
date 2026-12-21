#include <ctime>
#include <cstring>
int main() {
    std::time_t t=-1;
    if (std::strcmp(std::ctime(&t),"Wed Dec 31 23:59:59 1969\n")) return 1;
    std::tm d{0,0,0,29,1,100};
    if (std::mktime(&d)!=951782400 || d.tm_yday!=59 || d.tm_wday!=2) return 2;
    char buffer[64];
    if (!std::strftime(buffer,sizeof buffer,"%F %T %a %j %z %Z",&d) ||
        std::strcmp(buffer,"2000-02-29 00:00:00 Tue 060 +0000 UTC")) return 3;
    if (std::strftime(buffer,4,"%F",&d)) return 4;
    d={0,-1,0,1,12,120};
    t=std::mktime(&d);
    if (t!=1609459140 || std::difftime(1609459200,t)!=60) return 5;
    if (!std::strftime(buffer,sizeof buffer,"%G-W%V-%u",std::localtime(&t)) ||
        std::strcmp(buffer,"2020-W53-4")) return 6;
    std::time_t old=-2203891200;
    auto cal=*std::gmtime(&old);
    if (cal.tm_mon!=2 || cal.tm_mday!=1 || std::mktime(&cal)!=old) return 7;
    return 0;
}
