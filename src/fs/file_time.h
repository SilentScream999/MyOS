#ifndef WYZAR_FILE_TIME_H
#define WYZAR_FILE_TIME_H
#include "fileinfo.h"
#ifdef STORAGE_HOST_TEST
#ifndef RTC_NO_HW
#define RTC_NO_HW
#endif
#endif
#include "../arch/rtc.h"

// Minutes added to the RAW hardware clock to obtain UTC. Independent of the
// tray's display adjustment: a UTC RTC uses 0; an RTC on UTC-7 uses +420.
#ifndef RTC_UTC_OFFSET_MIN
#define RTC_UTC_OFFSET_MIN 0
#endif
#ifdef STORAGE_HOST_TEST
static bool (*file_time_source)(RtcTime*) = nullptr;
#endif
static uint64_t file_time_encode(const RtcTime& t) {
    if (t.year < 1970 || t.year > 2446 || t.month < 1 || t.month > 12 ||
        !t.day || t.hour > 23 || t.minute > 59 || t.second > 59) return 0;
    static constexpr unsigned days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    unsigned limit = days[t.month-1];
    if (t.month == 2 && !(t.year%4) && (t.year%100 || !(t.year%400))) ++limit;
    if (t.day > limit) return 0;
    int64_t seconds = rtc_days_from_civil(t.year,t.month,t.day)*86400 +
        (int64_t)t.hour*3600 + t.minute*60 + t.second;
    // ext4's signed seconds plus its two epoch bits. Zero denotes unknown.
    return seconds > 0 && seconds <= 0x37fffffffll ? (uint64_t)seconds : 0;
}
static uint64_t file_time_now() {
    RtcTime t{};
#ifdef STORAGE_HOST_TEST
    if (!file_time_source || !file_time_source(&t)) return 0;
#else
    if (!rtc_read_time(&t)) return 0;
#endif
    // rtc_read_time already applied the display offset. Validate before date
    // arithmetic so an invalid clock never becomes a plausible date.
    if (!file_time_encode(t)) return 0;
    rtc_add_minutes(&t,RTC_UTC_OFFSET_MIN-CLOCK_UTC_OFFSET_MIN);
    return file_time_encode(t);
}
static file_datetime file_time_decode(uint64_t seconds) {
    if (!seconds || seconds > 0x37fffffffull) return {};
    int64_t year;unsigned month,day;
    rtc_civil_from_days((int64_t)(seconds/86400),&year,&month,&day);
    unsigned rest=(unsigned)(seconds%86400);
    RtcTime t{(uint16_t)year,(uint8_t)month,(uint8_t)day,
        (uint8_t)(rest/3600),(uint8_t)(rest/60%60),(uint8_t)(rest%60)};
    rtc_add_minutes(&t,CLOCK_UTC_OFFSET_MIN-RTC_UTC_OFFSET_MIN);
    return {t.year,t.month,t.day,t.hour,t.minute,t.second,0};
}
#endif
