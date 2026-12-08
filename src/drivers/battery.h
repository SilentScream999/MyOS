#ifndef WYZAR_BATTERY_H
#define WYZAR_BATTERY_H
#include <stdint.h>
#include <stddef.h>

// Backend-neutral readings. A future SSAM provider publishes the same data.
namespace battery {
constexpr uint32_t unknown=0xffffffffu;
constexpr unsigned max_packs=8;
struct Pack {
    bool detected=false,presence_known=false,present=false;
    uint32_t units=unknown,full=unknown,remaining=unknown,rate=unknown;
    uint32_t voltage=unknown,state=unknown;
};
struct Snapshot {
    unsigned detected=0,present=0;
    int percent=-1,minutes=-1;
    bool ac_known=false,ac=false,status_known=false,charging=false,discharging=false,critical=false;
};
struct InfoCache {
    uint32_t units=unknown,full=unknown,voltage=unknown;
    uint64_t next=0;
    bool valid=false;
    bool due(uint64_t now) const {return now>=next;}
    void store(uint64_t now,bool success,uint32_t unit=unknown,uint32_t capacity=unknown,uint32_t mv=unknown){
        success=success&&unit<=1&&capacity!=unknown&&capacity!=0&&
            (unit==0||(mv!=unknown&&mv>0&&mv<=1000000));
        valid=success;units=unit;full=capacity;voltage=mv;
        next=now+(success?300000:30000);
    }
    void absent(){*this={};}
};
static Snapshot summarize(const Pack* packs,unsigned count,bool ac_known,bool ac) {
    Snapshot s{};s.ac_known=ac_known;s.ac=ac;
    uint64_t full=0,remaining=0,rate=0;
    bool capacity_ok=true,rate_ok=true,status_ok=true;
    if(count>max_packs)count=max_packs;
    for(unsigned i=0;i<count;++i){
        const Pack& p=packs[i];if(!p.detected)continue;
        ++s.detected;
        if(!p.presence_known){capacity_ok=status_ok=rate_ok=false;continue;}
        if(!p.present)continue;
        ++s.present;
        if(p.state==unknown||(p.state&~7u)||(p.state&3u)==3u)status_ok=false;
        else {
            bool charging=p.state&2,discharging=p.state&1;
            // Some firmware leaves the discharge bit set above its recharge
            // threshold. Confirmed AC + zero rate is idle, not battery drain.
            if(discharging&&ac_known&&ac&&p.rate==0)discharging=false;
            if(charging&&p.rate==0&&p.full!=unknown&&p.full&&p.remaining!=unknown&&p.remaining>=p.full)charging=false;
            s.charging|=charging;s.discharging|=discharging;s.critical|=p.state&4;
        }
        // Convert mAh/mA to mWh/mW before adding packs of different units.
        // Use the same voltage for numerator and denominator; never average percentages.
        uint64_t scale=1000;
        if(p.units==1){if(p.voltage==unknown||!p.voltage||p.voltage>1000000)capacity_ok=rate_ok=false;else scale=p.voltage;}
        else if(p.units!=0)capacity_ok=rate_ok=false;
        if(p.full==unknown||!p.full||p.remaining==unknown)capacity_ok=false;
        else {full+=uint64_t(p.full)*scale;remaining+=uint64_t(p.remaining>p.full?p.full:p.remaining)*scale;}
        if(p.rate==unknown||!p.rate)rate_ok=false;else rate+=uint64_t(p.rate)*scale;
    }
    s.status_known=s.present&&status_ok;
    if(capacity_ok&&s.present&&full)s.percent=int(remaining*100/full);
    // Rate estimates are intentionally conservative and hidden when packs disagree.
    if(s.status_known&&capacity_ok&&rate_ok&&rate&&s.discharging&&!s.charging){
        uint64_t minutes=remaining*60/rate;if(minutes<=7*24*60)s.minutes=int(minutes);
    }
    return s;
}
static const char* status_text(const Snapshot& s){
    if(!s.status_known)return "Status unavailable";
    if(s.charging&&s.discharging)return "Mixed battery activity";
    if(s.charging)return "Charging";
    if(s.discharging)return "Discharging";
    return s.ac_known&&s.ac?"Not charging":"Idle";
}
struct Warning {
    unsigned level=0;
    unsigned update(const Snapshot& s){
        if(!s.present||(s.ac_known&&s.ac)||(s.percent>=20)){level=0;return 0;}
        if(!s.status_known||!s.discharging||s.charging)return 0;
        unsigned next=s.critical||(s.percent>=0&&s.percent<=5)?2:s.percent>=0&&s.percent<=15?1:0;
        if(next>level){level=next;return next;}return 0;
    }
};
static bool equal(const Snapshot& a,const Snapshot& b){
    return a.detected==b.detected&&a.present==b.present&&a.percent==b.percent&&a.minutes==b.minutes&&
        a.ac_known==b.ac_known&&a.ac==b.ac&&a.status_known==b.status_known&&a.charging==b.charging&&
        a.discharging==b.discharging&&a.critical==b.critical;
}
static Snapshot value{};
static uint64_t revision=0;
static unsigned warning=0;
static unsigned alert=0;
}
#endif
