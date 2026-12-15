#ifndef WYZAR_TIME_SHELL_H
#define WYZAR_TIME_SHELL_H
#include "native_platform.h"
#include "src/core/utc_time.h"
static void time_show(void){
    PlatformClockInfo info;if(native_clock_info(&info)<0){print("Clock service unavailable.\n");return;}
    char stamp[21];
    if(info.flags&PLATFORM_CLOCK_RTC_VALID){platform_format_utc(info.raw_rtc_seconds,stamp);stamp[19]=0;print("RTC civil time: ");print(stamp);print("\n");}
    else print("RTC date/time is invalid or unavailable.\n");
    if(info.flags&PLATFORM_CLOCK_UTC_VALID){platform_format_utc(info.utc_seconds,stamp);print("UTC: ");print(stamp);print("\n");}
    else print("UTC is unconfirmed; secure certificate checks are unavailable.\n");
    if(info.flags&PLATFORM_CLOCK_FAULT)print("The RTC stopped or moved backwards. Check it before confirming UTC again.\n");
    print("RTC-to-UTC correction: ");if(info.offset_minutes<0)print("-");print_dec(info.offset_minutes<0?-(int64_t)info.offset_minutes:info.offset_minutes);print(" minutes\n");
    if(info.flags&PLATFORM_CLOCK_BAD_PROFILE)print("Saved time configuration is invalid.\n");
    print(info.flags&PLATFORM_CLOCK_VOLATILE?"Time settings last for this session.\n":"Time settings use persistent storage.\n");
}
static void time_command(const char* input){
    char text[96];unsigned n=0;while(input[n]&&n+1<sizeof(text)){text[n]=input[n];++n;}text[n]=0;
    if(input[n]){print("Time command is too long.\n");return;}
    char* cursor=text;char* verb=net_word(&cursor);
    if(!verb){time_show();return;}
    int offset=0;unsigned confirmed=0;int valid=1;
    if(net_equal(verb,"clear")){if(net_word(&cursor))valid=0;}
    else if(net_equal(verb,"rtc")){
        char* number=net_word(&cursor);if(!number||net_word(&cursor))valid=0;
        else{int negative=0;if(*number=='-'||*number=='+'){negative=*number=='-';++number;}
            if(!*number)valid=0;
            for(;*number&&valid;++number){if(*number<'0'||*number>'9'||offset>840){valid=0;break;}offset=offset*10+*number-'0';}
            if(offset>840)valid=0;if(negative)offset=-offset;confirmed=1;
        }
    }else valid=0;
    if(!valid){print("time\ntime rtc <minutes added to the RTC to obtain UTC>\ntime clear\nUTC RTC: 0. An RTC holding UTC-7 local time: 420. Range: -840..840.\n");return;}
    int result=native_clock_save(offset,confirmed);
    if(result<0){print(result==-2?"Time settings are busy.\n":"Could not save time settings.\n");return;}
    time_show();
}
#endif
