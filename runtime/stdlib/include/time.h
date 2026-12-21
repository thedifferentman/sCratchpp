#ifndef SCRATCH_TIME_H
#define SCRATCH_TIME_H
/* Calendar operations use UTC and the fixed C locale. */
#include <stddef.h>
#include <locale.h>
typedef long time_t;
typedef long clock_t;
struct tm { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; };
struct timespec { time_t tv_sec; long tv_nsec; };
#define CLOCKS_PER_SEC 1000000L
#define TIME_UTC 1
#ifdef __cplusplus
extern "C" {
#endif
clock_t clock(void);
time_t time(time_t*);
double difftime(time_t,time_t);
int timespec_get(struct timespec*,int);
struct tm *gmtime(const time_t*);
struct tm *localtime(const time_t*);
time_t mktime(struct tm*);
char *asctime(const struct tm*);
char *ctime(const time_t*);
size_t strftime(char*,size_t,const char*,const struct tm*);
size_t strftime_l(char*,size_t,const char*,const struct tm*,locale_t);
#ifdef __cplusplus
}
#endif
#endif
