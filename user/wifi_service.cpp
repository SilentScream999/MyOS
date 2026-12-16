#include "wifi_client.h"

// The kernel embeds this ELF and starts it with a private, one-use stack record.
// There is no filesystem, command-line or public status channel for the key.
extern "C" void _start(){
    using namespace wifi_client;
    Handshake auth;Frames cipher;Passphrase empty;
    handshake=&auth;frames=&cipher;password=&empty;
    persistent_mode=true;
    auto* start=(WifiServiceLaunch*)WIFI_START_ADDRESS;
    const unsigned index=start->index;
    generation=start->generation;
    bool derived=start->length==0;
    bool valid=start->version==1&&generation&&index<32&&(derived||(start->length>=8&&start->length<=63));
    if(valid&&derived)for(unsigned i=0;i<32;++i)cached_pmk[i]=start->secret[i];
    if(valid&&!derived)for(unsigned i=0;i<start->length;++i)
        if(!empty.key(start->secret[i],0)){valid=false;break;}
    erase(start,sizeof(*start));
    NetworkWifiScanQuery query{};query.version=1;query.generation=generation;query.index=index;
    if(valid&&(crypto_ready=psa_crypto_init()==PSA_SUCCESS)&&
       call(NET_WIFI_SCAN_GET,&query,sizeof(query))==0&&query.state==NET_WIFI_SCAN_READY&&
       index<query.count&&query.entry.ssid_length&&query.entry.ssid_length<=32&&
       (query.entry.flags&NET_WIFI_BSS_INITIAL_JOIN)){
        rows[index]=query.entry;group_count=1;groups[0].connection_candidate=index;
        cached_length=query.entry.ssid_length;
        for(unsigned i=0;i<cached_length;++i)cached_ssid[i]=query.entry.ssid[i];
        reconnecting=derived;stage=Selecting;start_check();
        while(keep_background()){step();native_call(35,poll_delay_ms());}
    }
    if(valid)call(NET_WIFI_STOP);
    clear_private();forget();erase(rows,sizeof(rows));erase(&query,sizeof(query));
    native_call(60,0);for(;;){}
}
