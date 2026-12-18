#ifndef WYZAR_WIFI_NETWORKS_H
#define WYZAR_WIFI_NETWORKS_H
#include "src/core/network_abi.h"
// Channel labels describe the selected AP, never the laptop's location.
static inline int wifi_indoor_only(unsigned channel){
    return channel>=36&&channel<=48&&channel%4==0;
}
static inline const char* wifi_band_label(unsigned channel){
    return channel>14?"5 GHz":"2.4 GHz";
}
static inline const char* wifi_link_label(unsigned channel){
    switch(channel){
        case 36:return "5 GHz, ch 36 (indoor only)";
        case 40:return "5 GHz, ch 40 (indoor only)";
        case 44:return "5 GHz, ch 44 (indoor only)";
        case 48:return "5 GHz, ch 48 (indoor only)";
        default:return wifi_band_label(channel);
    }
}
// Display groups only. Every original BSSID remains a separate candidate.
typedef struct WifiNetworkGroup {unsigned representative,members,connection_candidate;} WifiNetworkGroup;
// Scores are in half-dB steps. A remembered band shifts the transition
// thresholds without overriding current signal, eligibility or failures.
static inline int wifi_candidate_score(const NetworkWifiScanEntry* row){
    int dbm=row->signal_dbm;
    if(dbm>=0||dbm< -127)return -262144;
    // Above -57 dBm, extra 2.4 GHz strength should not outweigh a good
    // 5 GHz signal. Keep fine ordering within each band.
    int score=2*dbm;
    if(row->channel<=14&&dbm> -57)score=-114;
    if(row->channel>14){
        int keep=(row->flags&(NET_WIFI_BSS_LAST_5|NET_WIFI_BSS_RECENT))!=0;
        int enter=(row->flags&NET_WIFI_BSS_LAST_24)!=0;
        if(dbm>=(keep?-71:enter?-65:-67))score+=keep?27:enter?17:21;
        else if(enter)score-=6;
    }
    if((row->flags&NET_WIFI_BSS_RECENT)&&dbm>=-72&&(row->channel>14||dbm< -58))score+=2;
    if(row->flags&NET_WIFI_BSS_DECLINED)score-=300;
    if(row->flags&NET_WIFI_BSS_DROPPED_BAND)score-=40;
    if(row->flags&NET_WIFI_BSS_BAND_COOLDOWN)score-=600;
    return score*128+dbm;
}
static inline unsigned wifi_display_index(const WifiNetworkGroup* group){
    return group->connection_candidate==UINT32_MAX?group->representative:group->connection_candidate;
}
static inline unsigned wifi_network_groups(const NetworkWifiScanEntry* rows,unsigned count,WifiNetworkGroup* groups,unsigned capacity){
    if(!rows||!groups||count>32||capacity<count)return 0;
    unsigned used=0;
    for(unsigned i=0;i<count;++i){
        if(rows[i].ssid_length>32)return 0;
        unsigned slot=used;
        // Unsupported/hidden networks retain separate rows. Never collapse a
        // different security class, SSID byte string, or unknown hidden name.
        if(rows[i].security==NET_WIFI_SECURITY_WPA2_CCMP&&rows[i].ssid_length&&!(rows[i].flags&NET_WIFI_BSS_HIDDEN)){
            for(unsigned j=0;j<used;++j){const NetworkWifiScanEntry* other=&rows[groups[j].representative];
                if(other->security!=rows[i].security||other->ssid_length!=rows[i].ssid_length||(other->flags&NET_WIFI_BSS_HIDDEN))continue;
                unsigned k=0;while(k<rows[i].ssid_length&&other->ssid[k]==rows[i].ssid[k])++k;
                if(k==rows[i].ssid_length){slot=j;break;}
            }
        }
        if(slot==used){groups[used].representative=i;groups[used].members=1;groups[used].connection_candidate=(rows[i].flags&NET_WIFI_BSS_INITIAL_JOIN)?i:UINT32_MAX;++used;}
        else{++groups[slot].members;if(rows[i].signal_dbm>rows[groups[slot].representative].signal_dbm)groups[slot].representative=i;}
        unsigned candidate=groups[slot].connection_candidate;
        if((rows[i].flags&NET_WIFI_BSS_INITIAL_JOIN)&&(candidate==UINT32_MAX||wifi_candidate_score(&rows[i])>wifi_candidate_score(&rows[candidate])))groups[slot].connection_candidate=i;
    }
    return used;
}
// A transient transmit failure gets one opportunity on another BSSID.
// Indices cannot be reused across surveys, so match the exact SSID and suite.
static inline unsigned wifi_retry_on_band(const NetworkWifiScanEntry* rows,unsigned count,
                                         unsigned chosen,const uint8_t* previous,int require_other,unsigned band){
    if(chosen>=count||count>32)return UINT32_MAX;
    const NetworkWifiScanEntry* target=&rows[chosen];
    if(target->ssid_length>32||!target->ssid_length||target->security!=NET_WIFI_SECURITY_WPA2_CCMP)return UINT32_MAX;
    unsigned best=UINT32_MAX;
    for(unsigned i=0;i<count;++i){
        const NetworkWifiScanEntry* row=&rows[i];
        if(band&&((row->channel>14?WIFI_BAND_5:WIFI_BAND_24)!=band||
           row->signal_dbm< -76||row->signal_dbm>=0||
           (row->flags&(NET_WIFI_BSS_BAND_COOLDOWN|NET_WIFI_BSS_DECLINED))))continue;
        if(!(row->flags&NET_WIFI_BSS_INITIAL_JOIN)||(row->flags&NET_WIFI_BSS_HIDDEN)||
           row->security!=target->security||row->ssid_length!=target->ssid_length)continue;
        unsigned j=0;
        while(j<row->ssid_length&&row->ssid[j]==target->ssid[j])++j;
        if(j!=row->ssid_length)continue;
        j=0;
        while(j<6&&row->bssid[j]==previous[j])++j;
        if(j==6)continue;
        if(best==UINT32_MAX||wifi_candidate_score(row)>wifi_candidate_score(&rows[best]))best=i;
    }
    return best==UINT32_MAX&&!require_other&&!band?chosen:best;
}
static inline unsigned wifi_retry_candidate(const NetworkWifiScanEntry* rows,unsigned count,
                                             unsigned chosen,const uint8_t* previous,int require_other){
    return wifi_retry_on_band(rows,count,chosen,previous,require_other,0);
}
// Compact the presentation only. Group indices still address the original scan.
static inline unsigned wifi_visible_groups(const NetworkWifiScanEntry* rows,WifiNetworkGroup* groups,unsigned count){
    unsigned shown=0;
    for(unsigned i=0;i<count;++i){
        const NetworkWifiScanEntry* row=&rows[groups[i].representative];
        if(row->flags&NET_WIFI_BSS_HIDDEN)continue;
        unsigned j=0;
        while(j<row->ssid_length&&row->ssid[j]==' ')++j;
        if(j<row->ssid_length)groups[shown++]=groups[i];
    }
    return shown;
}
#endif
