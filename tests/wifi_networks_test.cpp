#include <cassert>
#include <cstdio>
#include <cstring>
#include "user/wifi_networks.h"
int main(){
    NetworkWifiScanEntry rows[32]{};WifiNetworkGroup groups[32]{};
    for(unsigned i=0;i<32;++i){memcpy(rows[i].ssid,"SyntheticMesh",13);rows[i].ssid_length=13;rows[i].security=NET_WIFI_SECURITY_WPA2_CCMP;rows[i].signal_dbm=-80+i;rows[i].bssid[0]=2;rows[i].bssid[5]=i;}
    assert(wifi_network_groups(rows,32,groups,32)==1&&groups[0].members==32&&groups[0].representative==31);
    rows[5].flags=NET_WIFI_BSS_INITIAL_JOIN;rows[7].flags=NET_WIFI_BSS_INITIAL_JOIN;
    assert(wifi_network_groups(rows,32,groups,32)==1&&groups[0].representative==31&&groups[0].connection_candidate==7);
    assert(wifi_indoor_only(40)&&!wifi_indoor_only(149)&&!wifi_indoor_only(6));
    assert(strstr(wifi_link_label(40),"ch 40"));
    rows[5].channel=40;rows[7].channel=6;
    rows[5].signal_dbm=-65;rows[7].signal_dbm=-59;
    assert(wifi_network_groups(rows,32,groups,32)==1&&wifi_display_index(groups)==5);
    assert(wifi_retry_candidate(rows,32,5,rows[5].bssid)==7);
    rows[7].ssid[1]='X';
    assert(wifi_retry_candidate(rows,32,5,rows[5].bssid)==5);
    rows[7].ssid[1]=rows[5].ssid[1];
    rows[5].signal_dbm=-68;rows[7].signal_dbm=-66;
    assert(wifi_network_groups(rows,32,groups,32)==1&&wifi_display_index(groups)==7);
    rows[5].signal_dbm=-48;rows[5].flags=0;
    assert(wifi_network_groups(rows,32,groups,32)==1&&wifi_display_index(groups)==7);
    rows[5].flags=rows[7].flags=0;
    rows[1].security=NET_WIFI_SECURITY_OPEN;rows[2].security=NET_WIFI_SECURITY_OTHER_RSN;
    rows[3].flags=NET_WIFI_BSS_HIDDEN;rows[4].ssid_length=0;rows[5].ssid[0]='s';
    assert(wifi_network_groups(rows,6,groups,32)==6);
    assert(wifi_visible_groups(rows,groups,6)==4&&groups[3].representative==5);
    rows[5].ssid_length=1;rows[5].ssid[0]=' ';
    assert(wifi_visible_groups(rows,groups,4)==3);
    rows[1]=rows[0];rows[1].signal_dbm=-10;rows[0].ssid[4]=0;rows[1].ssid[4]=0;
    assert(wifi_network_groups(rows,2,groups,32)==1&&groups[0].representative==1);
    rows[1].ssid[5]='X';assert(wifi_network_groups(rows,2,groups,32)==2);
    assert(!wifi_network_groups(rows,33,groups,32)&&!wifi_network_groups(rows,2,groups,1));
    rows[0].ssid_length=33;assert(!wifi_network_groups(rows,1,groups,32));
    assert(!wifi_network_groups(nullptr,0,groups,32)&&!wifi_network_groups(rows,0,nullptr,32));
    puts("PASS: exact SSID/security display groups, strongest candidate, hidden/unsupported separation, binary names and bounds; all identities synthetic");
}
