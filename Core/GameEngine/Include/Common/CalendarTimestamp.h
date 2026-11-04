// Self-contained: does not rely on PreRTS.h or any prior include.
#ifndef CALENDAR_TIMESTAMP_H
#define CALENDAR_TIMESTAMP_H
#include <stddef.h> // offsetof
#include <time.h>   // clock_gettime, gmtime_r, localtime_r
#include <stdlib.h> // abort
#ifdef _WIN32
#include <windows.h> // SYSTEMTIME, GetSystemTime, GetLocalTime
// Honest alias preserves Win32 formatting APIs and the historical replay ABI.
typedef SYSTEMTIME CalendarTimestamp;
#else
struct CalendarTimestamp {
    unsigned short wYear, wMonth, wDayOfWeek, wDay;
    unsigned short wHour, wMinute, wSecond, wMilliseconds;
};
#endif
typedef char CalendarTimestampLayout[(sizeof(CalendarTimestamp)==16 && sizeof(unsigned short)==2 && offsetof(CalendarTimestamp,wDay)==6 && offsetof(CalendarTimestamp,wMilliseconds)==14)?1:-1];
inline bool validCalendarTimestamp(const CalendarTimestamp &v) {
    if(v.wYear<1 || v.wYear>9999 || v.wMonth<1 || v.wMonth>12 || v.wDayOfWeek>6 || v.wHour>23 || v.wMinute>59 || v.wSecond>59 || v.wMilliseconds>999) return false;
    const unsigned short days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    unsigned n=days[v.wMonth-1];
    if(v.wMonth==2 && v.wYear%4==0 && (v.wYear%100!=0 || v.wYear%400==0)) ++n;
    return v.wDay>=1 && v.wDay<=n;
}
// No timezone conversion of stored wall time: UTC and local acquisition are explicit.
// Failure leaves output untouched. Required acquisition aborts rather than writing a bogus date.
inline bool readCalendarTimestamp(CalendarTimestamp &out, bool utc) {
#ifdef _WIN32
    CalendarTimestamp value;
    if(utc) GetSystemTime(&value); else GetLocalTime(&value);
#else
    struct timespec now;
    if(clock_gettime(CLOCK_REALTIME,&now)!=0) return false;
    struct tm parts;
    if(!(utc ? gmtime_r(&now.tv_sec,&parts) : localtime_r(&now.tv_sec,&parts))) return false;
    if(parts.tm_year < -1899 || parts.tm_year > 8099) return false;
    CalendarTimestamp value;
    value.wYear=(unsigned short)(parts.tm_year+1900);
    value.wMonth=(unsigned short)(parts.tm_mon+1);
    value.wDayOfWeek=(unsigned short)parts.tm_wday; value.wDay=(unsigned short)parts.tm_mday;
    value.wHour=(unsigned short)parts.tm_hour; value.wMinute=(unsigned short)parts.tm_min;
    value.wSecond=(unsigned short)parts.tm_sec; value.wMilliseconds=(unsigned short)(now.tv_nsec/1000000);
#endif
    if(!validCalendarTimestamp(value)) return false;
    out=value; return true;
}
// Non-fatal local acquisition for display paths; false leaves *out untouched.
inline bool tryReadLocalCalendarTimestamp(CalendarTimestamp *out) {
    return out && readCalendarTimestamp(*out,false);
}
// Fatal local acquisition for persisted data (replay and save headers).
inline void requireLocalCalendarTimestamp(CalendarTimestamp *out) {
    if(!tryReadLocalCalendarTimestamp(out)) abort();
}
#endif
