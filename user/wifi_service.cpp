#define WYZAR_WIFI_SERVICE
#include "wifi_client.h"

// The kernel embeds this ELF and starts it with a private, one-use stack record.
// There is no filesystem, command-line or public status channel for the key.
extern "C" void _start(){
    using namespace wifi_client;
    Handshake auth;Frames cipher;Passphrase empty;
    handshake=&auth;frames=&cipher;password=&empty;
    persistent_mode=true;
    auto* start=(WifiServiceLaunch*)WIFI_START_ADDRESS;
    if(start->version==3){
        bool valid=start->count&&start->count<=WIFI_PROFILE_LIMIT&&psa_crypto_init()==PSA_SUCCESS;
        if(valid){
            pending_count=start->count;
            for(unsigned i=0;i<pending_count;++i)pending_saved[i]=start->saved[i];
        }
        erase(start,sizeof(*start));
        if(valid){
            crypto_ready=true;scan(0,true);
            while(keep_background()||(stage==Scanning&&pending_count)){
                step();native_call(35,poll_delay_ms());
            }
        }
        erase(pending_saved,sizeof(pending_saved));
        call(NET_WIFI_SESSION_KEY);call(NET_WIFI_STOP);clear_private();forget();erase(rows,sizeof(rows));
        native_call(60,0);for(;;){}
    }
    const unsigned index=start->index;
    generation=start->generation;
    bool derived=start->length==0;
    if(start->version==2){
        bool valid=generation&&start->ssid_length&&start->ssid_length<=32&&
            (derived||(start->length>=8&&start->length<=63))&&psa_crypto_init()==PSA_SUCCESS;
        if(valid){
            cached_length=start->ssid_length;
            for(unsigned i=0;i<cached_length;++i)cached_ssid[i]=start->ssid[i];
            if(derived)for(unsigned i=0;i<32;++i)cached_pmk[i]=start->secret[i];
            else valid=derive_pmk(start->secret,start->length,cached_ssid,cached_length,cached_pmk);
        }
        erase(start,sizeof(*start));
        if(valid){
            crypto_ready=reconnecting=true;
            NetworkWifiConnectRequest request{1,{'C','A'},{0,0},generation,NET_WIFI_CONNECT_AUTO};
            // The driver accepts this token only after the old DMA job stops.
            for(unsigned wait=0;wait<200;++wait){
                int result=call(NET_WIFI_CONNECT,&request,sizeof(request));
                if(!result){stage=Scanning;break;}
                if(result!=-2)break;
                native_call(35,20);
            }
            while(keep_background()){step();native_call(35,poll_delay_ms());}
        }
        call(NET_WIFI_SESSION_KEY);call(NET_WIFI_STOP);clear_private();forget();erase(rows,sizeof(rows));
        native_call(60,0);for(;;){}
    }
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
    call(NET_WIFI_SESSION_KEY);
    if(valid)call(NET_WIFI_STOP);
    clear_private();forget();erase(rows,sizeof(rows));erase(&query,sizeof(query));
    native_call(60,0);for(;;){}
}
