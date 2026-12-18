#ifndef WYZAR_WIFI_SCAN_CACHE_H
#define WYZAR_WIFI_SCAN_CACHE_H
#include "wifi_scan.h"
#include "../core/network_abi.h"
namespace net::wifi {
// One RAM-only mesh preference, refreshed while the managed link has a lease.
// Never retain survey indices across scans or store credentials here.
struct RecentAp {
    static constexpr uint64_t lifetime_ms=10*60*1000;
    uint8_t ssid[32]{},bssid[6]{};
    unsigned length=0,channel=0;
    uint64_t last_bound=0;
    void clear(){*this={};}
    bool same_network(const Bss& b)const{
        if(!length||b.hidden||b.security!=Security::wpa2_ccmp||b.ssid_length!=length)return false;
        for(unsigned i=0;i<length;++i)if(b.ssid[i]!=ssid[i])return false;
        return true;
    }
    bool matches(const Bss& b)const{
        if(!same_network(b))return false;
        for(unsigned i=0;i<6;++i)if(b.bssid[i]!=bssid[i])return false;
        return true;
    }
    void remember(const Bss& b,uint64_t now){
        if(!b.initial_join_allowed||b.hidden||b.security!=Security::wpa2_ccmp||
           !b.ssid_length||b.ssid_length>32)return;
        if(!matches(b)){
            clear();length=b.ssid_length;
            for(unsigned i=0;i<length;++i)ssid[i]=b.ssid[i];
            for(unsigned i=0;i<6;++i)bssid[i]=b.bssid[i];
        }
        channel=b.channel;last_bound=now;
    }
    void expire(uint64_t now){if(length&&now-last_bound>=lifetime_ms)clear();}
    unsigned candidate(const ScanTable& table,uint64_t now){
        expire(now);
        unsigned recent=UINT32_MAX;
        int strongest=-128,strongest5=-128;
        for(unsigned i=0;length&&i<table.count;++i){
            const auto& b=table.entries[i];
            if(!b.initial_join_allowed||!same_network(b)||b.signal_dbm>=0||b.signal_dbm< -127)continue;
            if(b.signal_dbm>strongest)strongest=b.signal_dbm;
            if(b.channel>14&&b.signal_dbm>strongest5)strongest5=b.signal_dbm;
            if(matches(b)&&b.signal_dbm>=-72)recent=i;
        }
        if(recent==UINT32_MAX)return recent;
        const auto& ap=table.entries[recent];
        // Do not pin a previous 2.4 GHz fallback over a strong dual-band peer.
        if(ap.channel<=14&&strongest5>=-67&&strongest5>=strongest-6)return UINT32_MAX;
        int margin=ap.channel>14&&ap.signal_dbm>=-70?9:4;
        return ap.signal_dbm>=strongest-margin?recent:UINT32_MAX;
    }
};
// Count failures across mesh peers on the same band. Two failures within
// one minute lower that band's rank for one minute from the latest failure.
struct LinkedSurvey;
struct BandFailures {
    struct Entry {RecentAp peer{};unsigned count=0;};
    Entry slots[8]{};
    static constexpr uint64_t lifetime=60000;
    static bool same_band(const Entry& e,const Bss& b){
        return e.peer.same_network(b)&&(e.peer.channel>14)==(b.channel>14);
    }
    void record(const Bss& b,uint64_t now){
        if(!b.initial_join_allowed||b.hidden||b.security!=Security::wpa2_ccmp||!b.ssid_length||b.ssid_length>32)return;
        Entry* slot=&slots[0];
        for(auto& e:slots){
            if(same_band(e,b)){slot=&e;break;}
            if(!e.count||e.peer.last_bound<slot->peer.last_bound)slot=&e;
        }
        slot->count=same_band(*slot,b)&&now-slot->peer.last_bound<lifetime?2:1;
        slot->peer.remember(b,now);
    }
    void success(const Bss& b){for(auto& e:slots)if(same_band(e,b))e={};}
    void expire(uint64_t now){for(auto& e:slots)if(now-e.peer.last_bound>=lifetime)e={};}
    bool cooling(const Bss& b)const{
        for(const auto& e:slots)if(e.count>=2&&same_band(e,b))return true;
        return false;
    }
    unsigned fallback(const Bss& b,const LinkedSurvey& survey)const;
};
// Only numeric counts survive the retry. The peer identity is private to
// the driver and expires independently of the successful AP preference.
struct DeclineReport {
    unsigned attempt=0,alternatives=0,retry=0,seen=0,eligible=0,channel=0;
};
struct DeclinedAp {
    RecentAp peer{};
    static constexpr uint64_t lifetime_ms=60000;
    void expire(uint64_t now){if(now-peer.last_bound>=lifetime_ms)peer.clear();}
    void record(const Bss& b,uint64_t now){peer.clear();peer.remember(b,now);}
    void count(const ScanTable& table,unsigned& seen,unsigned& eligible)const{
        seen=eligible=0;
        for(unsigned i=0;i<table.count;++i){
            const auto& b=table.entries[i];
            if(!peer.same_network(b)||peer.matches(b))continue;
            ++seen;
            if(b.initial_join_allowed)++eligible;
        }
    }
};
// The caller serializes access. Worker writes occur only while state is BUSY;
// Pure scan jobs release results after verified shutdown. A managed trial may
// publish a frozen snapshot for private selection while firmware is running.
struct ScanCache {
    ScanTable table;
    uint32_t owner=0,generation=1,state=NET_WIFI_SCAN_IDLE;
    NetworkWifiScanEntry preview[ScanTable::maximum]{};
    unsigned preview_count=0;
    uint8_t preferred[32]{},preferred_length=0;
    void prefer(const NetworkWifiScanEntry& row){
        if(state!=NET_WIFI_SCAN_BUSY||row.security!=NET_WIFI_SECURITY_WPA2_CCMP||
           !row.ssid_length||row.ssid_length>32)return;
        preferred_length=row.ssid_length;
        for(unsigned i=0;i<preferred_length;++i)preferred[i]=row.ssid[i];
    }
    bool matches(const Bss& b)const{
        if(!preferred_length||preferred_length!=b.ssid_length||b.security!=Security::wpa2_ccmp)return false;
        for(unsigned i=0;i<preferred_length;++i)if(preferred[i]!=b.ssid[i])return false;
        return true;
    }
    static void describe(const Bss& bss,NetworkWifiScanEntry& entry){
        for(unsigned i=0;i<32;++i)entry.ssid[i]=bss.ssid[i];
        for(unsigned i=0;i<6;++i)entry.bssid[i]=bss.bssid[i];
        entry.ssid_length=bss.ssid_length;entry.security=(uint8_t)bss.security;
        entry.channel=bss.channel;entry.signal_dbm=bss.signal_dbm;
        entry.flags=(bss.hidden?NET_WIFI_BSS_HIDDEN:0)|(bss.initial_join_allowed?NET_WIFI_BSS_INITIAL_JOIN:0);
    }
    // Called by the worker between passes while it owns the mutable table.
    void snapshot(){
        if(state!=NET_WIFI_SCAN_BUSY||preview_count)return;
        for(unsigned i=0;i<table.count;++i){
            describe(table.entries[i],preview[i]);
            preview[i].flags&=~NET_WIFI_BSS_INITIAL_JOIN;
        }
        preview_count=table.count;
    }
    void clear_preview(){
        for(auto& c:preferred)c=0;
        preferred_length=0;
        for(unsigned i=0;i<preview_count;++i)preview[i]={};
        preview_count=0;
    }
    void begin(uint32_t pid){clear_preview();table.clear();owner=pid;state=NET_WIFI_SCAN_BUSY;if(!++generation)++generation;}
    void finish(bool good){clear_preview();if(!good)table.clear();state=good?NET_WIFI_SCAN_READY:NET_WIFI_SCAN_FAILED;}
    void release(){clear_preview();table.clear();owner=0;state=NET_WIFI_SCAN_IDLE;if(!++generation)++generation;}
    int query(uint32_t pid,NetworkWifiScanQuery& request)const{
        bool early=request.version==NET_WIFI_SCAN_PREVIEW_VERSION;
        if((request.version!=NET_WIFI_SCAN_VERSION&&!early)||request.reserved)return -1;
        if(!owner||state==NET_WIFI_SCAN_IDLE)return -3;
        bool scanning=state==NET_WIFI_SCAN_BUSY;
        if(owner!=pid||(scanning&&(!early||!preview_count)))return -2;
        if(request.generation&&request.generation!=generation)return -6;
        unsigned count=scanning?preview_count:table.count;
        if(request.index>=(count?count:1))return -1;
        NetworkWifiScanQuery response{};response.version=request.version;response.index=request.index;
        response.generation=generation;response.count=count;response.state=state;
        if(scanning)response.entry=preview[request.index];
        else if(count)describe(table.entries[request.index],response.entry);
        request=response;return 0;
    }
};
static_assert(sizeof(NetworkWifiScanEntry)==52&&sizeof(NetworkWifiScanQuery)==76);
static_assert((unsigned)Security::wpa2_ccmp==NET_WIFI_SECURITY_WPA2_CCMP);
// Cached rows are display and channel hints only. Never use their indices
// to authenticate. The new owner selects from a fresh firmware survey.
struct LinkedSurvey {
    NetworkWifiScanEntry rows[ScanTable::maximum]{};
    unsigned count=0;
    // Passive listening hints only. No country or TX permission is cached.
    static constexpr unsigned hint_count=8;
    unsigned beacon_channels[hint_count]{};
    void learn_channels(const ScanTable& table){
        unsigned used=0;
        while(used<hint_count){
            unsigned best=0,score=0;
            for(unsigned i=0;i<table.count;++i){
                const auto& b=table.entries[i];
                if(!b.channel||b.advertised_country!=0x4341)continue;
                bool duplicate=false;
                for(unsigned j=0;j<used;++j)if(beacon_channels[j]==b.channel)duplicate=true;
                if(duplicate)continue;
                unsigned weight=0;
                for(unsigned j=0;j<table.count;++j){
                    const auto& peer=table.entries[j];
                    if(peer.channel==b.channel&&peer.advertised_country==0x4341)
                        weight+=peer.signal_dbm>=-70?2:1;
                }
                if(weight>score){score=weight;best=b.channel;}
            }
            if(!best)break;
            beacon_channels[used++]=best;
        }
    }
    void add(const NetworkWifiScanEntry& row){
        if(!row.ssid_length||row.ssid_length>32||(row.flags&NET_WIFI_BSS_HIDDEN))return;
        for(unsigned i=0;i<count;++i){
            unsigned j=0;while(j<6&&rows[i].bssid[j]==row.bssid[j])++j;
            if(j==6)return;
        }
        if(count<ScanTable::maximum)rows[count++]=row;
    }
    void update(const ScanTable& table,unsigned active,bool partial){
        if(active>=table.count)return;
        LinkedSurvey next{};
        if(partial)for(unsigned i=0;i<hint_count;++i)next.beacon_channels[i]=beacon_channels[i];
        else next.learn_channels(table);
        NetworkWifiScanEntry row{};
        ScanCache::describe(table.entries[active],row);next.add(row);
        for(unsigned i=0;i<table.count;++i){
            ScanCache::describe(table.entries[i],row);next.add(row);
        }
        if(partial)for(unsigned i=0;i<count;++i)next.add(rows[i]);
        *this=next;
    }
    bool can_switch(unsigned i)const{
        if(!i||i>=count||rows[i].security!=NET_WIFI_SECURITY_WPA2_CCMP||
           !(rows[i].flags&NET_WIFI_BSS_INITIAL_JOIN))return false;
        if(rows[i].ssid_length!=rows[0].ssid_length)return true;
        for(unsigned k=0;k<rows[i].ssid_length;++k)if(rows[i].ssid[k]!=rows[0].ssid[k])return true;
        return false;
    }
};
// Keep one successful peer per network, but track individual failures.
// Slots hold only in-memory hints. Every candidate needs a fresh survey.
struct PeerHistory {
    RecentAp slots[4]{};
    void record(const Bss& b,uint64_t now,bool success){
        RecentAp* oldest=&slots[0];
        for(auto& p:slots){
            if(success?p.same_network(b):p.matches(b)){oldest=&p;break;}
            if(!p.length||p.last_bound<oldest->last_bound)oldest=&p;
        }
        oldest->remember(b,now);
    }
    void expire(uint64_t now,uint64_t ttl){
        for(auto& p:slots)if(p.length&&now-p.last_bound>=ttl)p.clear();
    }
    bool matches(const Bss& b)const{
        for(auto& p:slots)if(p.matches(b))return true;
        return false;
    }
    void forget(const Bss& b){for(auto& p:slots)if(p.matches(b))p.clear();}
    unsigned candidates(const ScanTable& table,uint64_t now){
        static_assert(ScanTable::maximum<=32);
        unsigned mask=0;
        for(auto& p:slots){
            unsigned i=p.candidate(table,now);
            if(i<table.count)mask|=1u<<i;
        }
        return mask;
    }
};
inline unsigned BandFailures::fallback(const Bss& b,const LinkedSurvey& survey)const{
    if(!cooling(b))return 0;
    for(unsigned i=0;i<survey.count;++i){
        const auto& row=survey.rows[i];
        if(!(row.flags&NET_WIFI_BSS_INITIAL_JOIN)||row.security!=NET_WIFI_SECURITY_WPA2_CCMP||
           row.ssid_length!=b.ssid_length||(row.channel>14)==(b.channel>14)||
           row.signal_dbm>=0||row.signal_dbm< -76)continue;
        unsigned j=0;while(j<row.ssid_length&&row.ssid[j]==b.ssid[j])++j;
        if(j==row.ssid_length)return row.channel>14?WIFI_BAND_5:WIFI_BAND_24;
    }
    return 0;
}
// One exception to the transient peer penalty for the final pre-lease
// survey. Keep the original failure history intact for later connections.
struct SplitRetry {
    RecentAp first{};
    bool ready=false;
    void start(const Bss& b,uint64_t now){
        *this={};
        if(b.signal_dbm>=-72&&b.signal_dbm<0)first.remember(b,now);
    }
    unsigned after_m2(const Bss& b,uint64_t now){
        ready=first.same_network(b)&&!first.matches(b)&&
              (first.channel>14)!=(b.channel>14)&&now-first.last_bound<BandFailures::lifetime;
        return ready?(first.channel>14?WIFI_BAND_5:WIFI_BAND_24):0;
    }
    bool permits(const Bss& b,unsigned retries,const BandFailures& bands)const{
        return ready&&retries==2&&first.matches(b)&&first.channel==b.channel&&
               b.initial_join_allowed&&b.signal_dbm>=-72&&b.signal_dbm<0&&!bands.cooling(b);
    }
};
struct Recovery {
    unsigned retries=0,from=0,to=0;
    uint64_t since=0,bound=0;
    void stopped(unsigned channel,uint64_t now){
        if(!since||bound){*this={};since=now;from=channel;}
    }
    void begin(bool retry,unsigned channel,uint64_t now){
        if(!retry){*this={};return;}
        stopped(channel,now);++retries;to=0;
    }
    void leased(uint64_t now){if(retries&&!bound)bound=now;}
};
struct ConnectionTimes {
    uint64_t started=0,scan=0,chosen=0,associated=0,keys=0,bound=0,ack=0;
    static unsigned elapsed(uint64_t a,uint64_t b){return b>=a&&b-a<UINT32_MAX?(unsigned)(b-a):0;}
};
}
#endif
