#include "Common/CalendarTimestamp.h"
#include <assert.h>
#include <string.h>
#ifndef _WIN32
#include <stdlib.h>
#endif
int main() {
    CalendarTimestamp t={2024,2,4,29,23,58,57,999};
    assert(validCalendarTimestamp(t));
    const unsigned char replay[]={0xe8,7,2,0,4,0,29,0,23,0,58,0,57,0,0xe7,3};
    assert(memcmp(&t,replay,16)==0);
    const unsigned short save[]={t.wYear,t.wMonth,t.wDay,t.wDayOfWeek,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds};
    const unsigned char goldenSave[]={0xe8,7,2,0,29,0,4,0,23,0,58,0,57,0,0xe7,3};
    assert(memcmp(save,goldenSave,16)==0);
    t.wYear=1900; assert(!validCalendarTimestamp(t));
    t.wYear=2000; assert(validCalendarTimestamp(t));
    t.wMonth=0; assert(!validCalendarTimestamp(t));
    t.wMonth=13; assert(!validCalendarTimestamp(t));
    t.wMonth=4; t.wDay=31; assert(!validCalendarTimestamp(t));
    t.wDay=30; t.wMilliseconds=1000; assert(!validCalendarTimestamp(t));
    t.wMilliseconds=0; t.wYear=10000; assert(!validCalendarTimestamp(t));
    t.wYear=1; assert(validCalendarTimestamp(t));
    assert(readCalendarTimestamp(t,true)); assert(validCalendarTimestamp(t));
    CalendarTimestamp shown; assert(tryReadLocalCalendarTimestamp(&shown) && validCalendarTimestamp(shown));
    assert(!tryReadLocalCalendarTimestamp(0));
#ifndef _WIN32
    setenv("TZ","UTC0",1); tzset();
    CalendarTimestamp local; assert(readCalendarTimestamp(local,false));
    assert(local.wYear==t.wYear && local.wMonth==t.wMonth);
    setenv("TZ","EST5",1); tzset();
    assert(readCalendarTimestamp(local,false));
    assert((local.wHour+5)%24==t.wHour || (local.wHour+5)%24==(t.wHour+1)%24);
#endif
}
