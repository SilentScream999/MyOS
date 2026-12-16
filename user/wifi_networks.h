#ifndef WYZAR_WIFI_NETWORKS_H
#define WYZAR_WIFI_NETWORKS_H
#include "src/core/network_abi.h"
// Display groups only. Every original BSSID remains a separate candidate.
typedef struct WifiNetworkGroup {unsigned representative,members,connection_candidate;} WifiNetworkGroup;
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
        if((rows[i].flags&NET_WIFI_BSS_INITIAL_JOIN)&&(candidate==UINT32_MAX||rows[i].signal_dbm>rows[candidate].signal_dbm))groups[slot].connection_candidate=i;
    }
    return used;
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
