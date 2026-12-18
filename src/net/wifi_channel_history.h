#pragma once
#include "../core/network_abi.h"
namespace net::wifi {
// Five spare bits in the encrypted v1 row hold ten channel choices
// (including unknown) and three last-loss states. Zero is a legacy row.
struct ChannelHistory {
    static constexpr unsigned channels[]={0,36,40,44,48,149,153,157,161,165};
    static unsigned last5(unsigned history){return channels[history%10];}
    static unsigned dropped(unsigned history){return history/10;}
    static unsigned loss(unsigned history,unsigned channel){
        return history%10+10*(channel>14?WIFI_BAND_5:WIFI_BAND_24);
    }
    static unsigned leased(unsigned history,unsigned channel){
        unsigned band=channel>14?WIFI_BAND_5:WIFI_BAND_24;
        unsigned code=history%10;
        for(unsigned i=1;i<10;++i)if(channels[i]==channel)code=i;
        return code+(dropped(history)==band?0:10*dropped(history));
    }
    template<class Row> static bool matches(const WifiSavedRow& r,const Row& b){
        if(!r.length||r.length>32||r.length!=b.ssid_length)return false;
        for(unsigned i=0;i<r.length;++i)if(r.ssid[i]!=b.ssid[i])return false;
        return true;
    }
    static bool first_choice(const WifiSavedRow& r,const NetworkWifiScanEntry& b){
        return b.security==NET_WIFI_SECURITY_WPA2_CCMP&&!(b.flags&NET_WIFI_BSS_HIDDEN)&&
               matches(r,b)&&b.channel>14&&b.channel==last5(r.history)&&
               dropped(r.history)!=WIFI_BAND_5&&b.signal_dbm>=-67&&b.signal_dbm<0;
    }
    template<class Plan,class Survey>
    static void recovery(Plan& plan,const Survey& survey,const NetworkWifiScanEntry& target,unsigned known5){
        // Use cached data only to order passive listening. Every candidate
        // must still be seen and pass the current firmware and host checks.
        if(known5&&known5!=target.channel)plan.prioritize(known5);
        for(unsigned pass=0;pass<2;++pass)for(unsigned i=0;i<survey.count;++i){
            const auto& row=survey.rows[i];
            if(row.channel==target.channel||row.security!=target.security||
               !(row.flags&NET_WIFI_BSS_INITIAL_JOIN)||row.ssid_length!=target.ssid_length||
               !row.ssid_length||row.ssid_length>32)continue;
            bool strong=row.signal_dbm>=-72&&row.signal_dbm<0;
            if(strong!=(pass==0))continue;
            unsigned j=0;while(j<row.ssid_length&&row.ssid[j]==target.ssid[j])++j;
            if(j==row.ssid_length)plan.prioritize(row.channel);
        }
        plan.prioritize(target.channel);
    }
};
}
