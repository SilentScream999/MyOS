#ifndef WYZAR_UTC_TIME_H
#define WYZAR_UTC_TIME_H
#include <stdint.h>
#include <stdbool.h>
typedef struct PlatformCivil {uint16_t year;uint8_t month,day,hour,minute,second;} PlatformCivil;
static inline bool platform_civil_valid(PlatformCivil t){
    static const unsigned days[12]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(t.year<1970||t.year>2199||t.month<1||t.month>12||!t.day||t.hour>23||t.minute>59||t.second>59)return false;
    unsigned limit=days[t.month-1];if(t.month==2&&!(t.year%4)&&(t.year%100||!(t.year%400)))++limit;
    return t.day<=limit;
}
static inline uint64_t platform_civil_seconds(PlatformCivil t){
    if(!platform_civil_valid(t))return 0;
    int64_t year=t.year-(t.month<=2),era=year/400;unsigned yoe=(unsigned)(year-era*400);
    unsigned doy=(153u*(t.month>2?t.month-3:t.month+9)+2)/5+t.day-1;
    int64_t days=era*146097+(int64_t)(yoe*365+yoe/4-yoe/100+doy)-719468;
    return (uint64_t)days*86400+t.hour*3600+t.minute*60+t.second;
}
static inline PlatformCivil platform_seconds_civil(uint64_t seconds){
    PlatformCivil result={0,0,0,0,0,0};if(seconds>7258118399ull)return result;
    int64_t z=(int64_t)(seconds/86400)+719468,era=z/146097;unsigned doe=(unsigned)(z-era*146097);
    unsigned yoe=(doe-doe/1460+doe/36524-doe/146096)/365;
    int64_t year=(int64_t)yoe+era*400;unsigned doy=doe-(365*yoe+yoe/4-yoe/100),mp=(5*doy+2)/153;
    result.day=(uint8_t)(doy-(153*mp+2)/5+1);result.month=(uint8_t)(mp<10?mp+3:mp-9);year+=result.month<=2;
    result.year=(uint16_t)year;unsigned rest=(unsigned)(seconds%86400);result.hour=rest/3600;result.minute=rest/60%60;result.second=rest%60;return result;
}
static inline unsigned platform_format_utc(uint64_t seconds,char* output){
    PlatformCivil t=platform_seconds_civil(seconds);if(!platform_civil_valid(t)){output[0]=0;return 0;}
    unsigned values[6]={t.year,t.month,t.day,t.hour,t.minute,t.second},at=0;
    for(unsigned i=0;i<6;++i){unsigned digits=i?2:4,scale=i?10:1000;
        for(unsigned n=0;n<digits;++n){output[at++]=(char)('0'+values[i]/scale%10);scale/=10;}
        if(i<5)output[at++]=i<2?'-':i==2?'T':':';
    }output[at++]='Z';output[at]=0;return at;
}
#endif
