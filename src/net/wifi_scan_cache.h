#ifndef WYZAR_WIFI_SCAN_CACHE_H
#define WYZAR_WIFI_SCAN_CACHE_H
#include "wifi_scan.h"
#include "../core/network_abi.h"
namespace net::wifi {
// The caller serializes access. Worker writes occur only while state is BUSY;
// Pure scan jobs release results after verified shutdown. A managed trial may
// publish a frozen snapshot for private selection while firmware is running.
struct ScanCache {
    ScanTable table;
    uint32_t owner=0,generation=1,state=NET_WIFI_SCAN_IDLE;
    void begin(uint32_t pid){table.clear();owner=pid;state=NET_WIFI_SCAN_BUSY;if(!++generation)++generation;}
    void finish(bool good){if(!good)table.clear();state=good?NET_WIFI_SCAN_READY:NET_WIFI_SCAN_FAILED;}
    void release(){table.clear();owner=0;state=NET_WIFI_SCAN_IDLE;if(!++generation)++generation;}
    int query(uint32_t pid,NetworkWifiScanQuery& request)const{
        if(request.version!=NET_WIFI_SCAN_VERSION||request.reserved)return -1;
        if(!owner||state==NET_WIFI_SCAN_IDLE)return -3;
        if(owner!=pid||state==NET_WIFI_SCAN_BUSY)return -2;
        if(request.generation&&request.generation!=generation)return -6;
        if(request.index>=(table.count?table.count:1))return -1;
        NetworkWifiScanQuery response{};response.version=NET_WIFI_SCAN_VERSION;response.index=request.index;
        response.generation=generation;response.count=table.count;response.state=state;
        if(table.count){
            const Bss& bss=table.entries[request.index];
            for(unsigned i=0;i<32;++i)response.entry.ssid[i]=bss.ssid[i];
            for(unsigned i=0;i<6;++i)response.entry.bssid[i]=bss.bssid[i];
            response.entry.ssid_length=bss.ssid_length;response.entry.security=(uint8_t)bss.security;
            response.entry.channel=bss.channel;response.entry.signal_dbm=bss.signal_dbm;
            response.entry.flags=(bss.hidden?NET_WIFI_BSS_HIDDEN:0)|(bss.initial_join_allowed?NET_WIFI_BSS_INITIAL_JOIN:0);
        }
        request=response;return 0;
    }
};
static_assert(sizeof(NetworkWifiScanEntry)==52&&sizeof(NetworkWifiScanQuery)==76);
static_assert((unsigned)Security::wpa2_ccmp==NET_WIFI_SECURITY_WPA2_CCMP);
}
#endif
