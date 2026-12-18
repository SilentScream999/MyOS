#ifndef WYZAR_WIFI_CLIENT_H
#define WYZAR_WIFI_CLIENT_H
#include "native_tools.h"
#include "native_platform.h"
#include "src/net/dhcp.h"
#include "wifi_networks.h"
#include "wifi/handshake.h"
#include "wifi/frames.h"
#include "wifi/passphrase.h"

namespace wifi_client {
using namespace native_wifi;
static NativeSurface surface;
static uint64_t window;
static Handshake* handshake;
static Frames* frames;
static Passphrase* password;
static NativeTextInput password_view;
static NetworkWifiScanEntry rows[32];static WifiNetworkGroup groups[32];
static NetworkWifiSessionInfo info;static NetworkWifiEapol packet;
static NetworkWifiData air_pending,plain_pending;static bool encrypted_check=false;
static unsigned group_count=0,selected=0,page=0,generation=0,focus=0,frame=0,m4_ack=0;
static bool persistent_mode=false,ever_connected=false,reconnecting=false;
static bool delegated=false,try_other_ap=false,declined=false,decline_retry_used=false;
static uint8_t last_peer[6]{};
static unsigned fallback_band=0;
#ifdef WYZAR_WIFI_UI
static bool awaiting_result=false,refreshing=false,preview=false;
static unsigned connect_policy=0;
#endif
static uint8_t cached_pmk[32]{},cached_ssid[32]{};static unsigned cached_length=0,retries=0;static uint64_t retry_at=0,stable_after=0;
static bool dirty=true,exiting=false,keyboard_focus=false,crypto_ready=false,pending_reply=false,keys_ready=false,done_sent=false;
enum Stage {Idle,Scanning,Selecting,Checking,Stopping,Finished,Failed,Linked};static Stage stage=Idle;
static const char* message="Find nearby networks to check WPA2 and encrypted network access.";
static int call(unsigned action,void* p=nullptr,unsigned bytes=0){return (int)(int64_t)native_call(SYS_NETWORK,action,(uint64_t)p,bytes);}
static uint64_t now(){return native_monotonic_ms();}
static unsigned idle_polls=0;
static unsigned poll_delay_ms(){
    if(stage!=Checking)return 16;
    if(!encrypted_check||pending_reply||air_pending.length||plain_pending.length)return 1;
    return idle_polls>=8?8:1;
}
static void clear_private(){stable_after=0;password->clear();handshake->clear();frames->clear();erase(&packet,sizeof(packet));erase(&info,sizeof(info));erase(&air_pending,sizeof(air_pending));erase(&plain_pending,sizeof(plain_pending));pending_reply=keys_ready=done_sent=false;m4_ack=0;}
static void forget(){fallback_band=0;decline_retry_used=declined=try_other_ap=false;erase(last_peer,6);erase(cached_pmk,32);erase(cached_ssid,32);cached_length=0;retry_at=0;reconnecting=false;ever_connected=false;}
static void cancel(){call(NET_WIFI_STOP);clear_private();forget();stage=Failed;message=persistent_mode?"Wi-Fi connection cancelled.":"Check cancelled. Restart before another check.";dirty=true;}
static void fail(const char* reason){call(NET_WIFI_STOP);clear_private();forget();stage=Failed;message=reason;dirty=true;}
static void scan(unsigned refresh_epoch=0,bool saved_start=false){
    delegated=false;
    if(!crypto_ready){message="Secure randomness is unavailable. Restart after checking hardware support.";dirty=true;return;}
    NetworkWifiRuntimeRequest request{1,{'C','A'},{0,0}};int result;
    if(persistent_mode){NetworkWifiConnectRequest connect{1,{'C','A'},{0,0},reconnecting?generation:refresh_epoch,reconnecting?NET_WIFI_CONNECT_AUTO:refresh_epoch?NET_WIFI_CONNECT_REFRESH:saved_start?NET_WIFI_CONNECT_SAVED:0};result=call(NET_WIFI_CONNECT,&connect,sizeof(connect));}
    else result=call(NET_WIFI_NETWORK_TRIAL,&request,sizeof(request));
    if(result==-6&&persistent_mode){clear_private();forget();stage=Idle;message="Another Wi-Fi connection was selected.";dirty=true;return;}
    if(result<0){
        if(persistent_mode&&reconnecting&&result==-2&&retries<3){++retries;retry_at=now()+1000;stage=Idle;return;}
        clear_private();forget();
        message=result==-7?"Wi-Fi shutdown could not be verified. Restart the computer.":result==-2?(persistent_mode?"Wi-Fi is busy. Wait for the current connection to stop.":"Restart before another Wi-Fi check."):"The wireless adapter is unavailable.";stage=Failed;dirty=true;return;}
    if(persistent_mode){NetworkWifiStatus status{};status.version=1;if(call(NET_WIFI_STATUS,&status,sizeof(status))==0)generation=status.generation;}
#ifdef WYZAR_WIFI_UI
    preview=false;
#endif
    stage=Scanning;encrypted_check=false;message="Finding networks...";dirty=true;
}
#ifdef WYZAR_WIFI_UI
// Poll only while the initiating page is visible. The cached Settings
// snapshot can still describe the previous scan just after handoff.
static void check_handoff(){
    NetworkWifiStatus state{};state.version=1;
    if(!awaiting_result||call(NET_WIFI_STATUS,&state,sizeof(state))<0)return;
    if(!state.selected&&!state.sleeping&&state.state!=NET_WIFI_SESSION_DISABLED&&state.busy)return;
    awaiting_result=false;dirty=true;
    if(!state.selected&&!state.sleeping&&state.state==NET_WIFI_SESSION_FAILED){
        declined=state.error==NET_WIFI_ERROR_AUTH_DECLINED;
        scan(generation);
        refreshing=stage==Scanning;
        if(refreshing)message="Connection failed. Refreshing networks...";
    }
}
#endif
static void handle_renewal(Handshake::Result result){
    if(result==Handshake::Aborted){fail("Wi-Fi key renewal failed. Reconnect to continue.");return;}
    if(result==Handshake::InstallKeys){const auto* keys=handshake->pending_keys();
        if(!keys||!frames->renew(*keys,handshake->group_only())||!handshake->confirm_keys(true)){fail("Wi-Fi key renewal failed. Reconnect to continue.");return;}
        pending_reply=true;
    }else if(result==Handshake::ReplyReady)pending_reply=true;
}
static const char connected_message[]="Wi-Fi connected. Other apps can use this connection.";
#ifdef WYZAR_WIFI_SERVICE
static WifiPrivateProfile pending_saved[WIFI_PROFILE_LIMIT];
static unsigned pending_count,published;
#endif
static void address_progress(const NetworkWifiDataInfo& status){
    const char* next="Wi-Fi linked. Waiting for a DHCP offer...";
    if((status.flags&NET_WIFI_DATA_DHCP_BOUND)||status.dhcp_state==net::DhcpRenewing||status.dhcp_state==net::DhcpRebinding){
        next=connected_message;ever_connected=true;
#ifdef WYZAR_WIFI_SERVICE
        if(cached_length&&cached_length<=32&&published!=generation){
            WifiPrivateProfile key{};key.row.length=cached_length;
            for(unsigned i=0;i<cached_length;++i)key.row.ssid[i]=cached_ssid[i];
            for(unsigned i=0;i<32;++i)key.pmk[i]=cached_pmk[i];
            if(!call(NET_WIFI_SESSION_KEY,&key,sizeof(key)))published=generation;
            erase(&key,sizeof(key));
        }
#endif
        // A short-lived lease must not replenish the reconnect budget.
        if(retries){
            auto t=now();
            if(!stable_after)stable_after=t+30000;
            else if(t>=stable_after){retries=0;decline_retry_used=false;stable_after=0;}
        }
    }else{
        stable_after=0;
        if(status.dhcp_state==net::DhcpBackoff)next="No IP address yet. DHCP will retry automatically.";
        else if(status.dhcp_state==net::DhcpRequesting)next="Wi-Fi linked. Waiting for DHCP confirmation...";
        else if(status.dhcp_state==net::DhcpProbing)next="Wi-Fi linked. Checking for an address conflict...";
    }
    if(message!=next){message=next;dirty=true;}
}
static void data_step(const NetworkWifiDataInfo* snapshot=nullptr){
    if(!frames->active()){fail("Encryption keys are unavailable.");return;}
    if(!encrypted_check){
        if(persistent_mode){NetworkInterfaceRequest request{1,NET_INTERFACE_WIFI,{0,0}};if(call(NET_INTERFACE_SELECT,&request,sizeof(request))<0){fail("Could not select the Wi-Fi connection.");return;}}
        message=persistent_mode?"Connected securely. Requesting an address...":"Checking encrypted DHCP and gateway access...";dirty=true;
    }encrypted_check=true;
    if(persistent_mode){
        if(handshake->state()!=Handshake::Established&&handshake->tick(now())==Handshake::Aborted){fail("Wi-Fi key renewal timed out. Reconnect to continue.");return;}
        NetworkWifiDataInfo status{};status.version=1;status.generation=generation;
        if(snapshot)status=*snapshot;
        if(snapshot||call(NET_WIFI_DATA_INFO,&status,sizeof(status))==0){
            address_progress(status);
            // Avoid copying and clearing three full frame buffers when idle.
            if((status.flags&NET_WIFI_DATA_QUEUE_VALID)&&!(status.flags&NET_WIFI_DATA_QUEUE_PENDING)&&
               !pending_reply&&!air_pending.length&&!plain_pending.length){
                if(idle_polls<8)++idle_polls;
                return;
            }
        }
        packet={};packet.version=1;packet.generation=generation;
        int got=call(NET_WIFI_EAPOL_RECV,&packet,sizeof(packet));
        if(got>0){const auto& peer=rows[groups[selected].connection_candidate];auto result=handshake->receive(peer.bssid,packet.data,packet.length,now());erase(&packet,sizeof(packet));handle_renewal(result);if(stage!=Checking)return;}
    }
    if(air_pending.length){
        int sent=call(NET_WIFI_AIR_SEND,&air_pending,sizeof(air_pending));
        if(sent==-2)return;if(sent<0){fail("Could not send an encrypted frame.");return;}erase(&air_pending,sizeof(air_pending));
    }
    if(plain_pending.length){
        int sent=call(NET_WIFI_ETH_SEND,&plain_pending,sizeof(plain_pending));
        if(sent==-2)return;if(sent<0){fail("Could not deliver an authenticated frame.");return;}erase(&plain_pending,sizeof(plain_pending));
    }
    if(persistent_mode&&pending_reply){
        unsigned length=0;const uint8_t* bytes=handshake->outbound(length);if(!bytes||length>1024){fail("Could not prepare key renewal.");return;}
        plain_pending={};const auto& peer=rows[groups[selected].connection_candidate];
        for(unsigned i=0;i<6;++i){plain_pending.data[i]=peer.bssid[i];plain_pending.data[6+i]=info.local_address[i];}
        plain_pending.data[12]=0x88;plain_pending.data[13]=0x8e;for(unsigned i=0;i<length;++i)plain_pending.data[14+i]=bytes[i];
        air_pending={};air_pending.version=1;air_pending.generation=generation;unsigned written=0;
        bool good=frames->transmit(plain_pending.data,length+14,air_pending.data,sizeof(air_pending.data),written);erase(&plain_pending,sizeof(plain_pending));
        if(!good){fail("Could not encrypt key renewal.");return;}air_pending.length=written;pending_reply=false;return;
    }
    plain_pending={};plain_pending.version=1;plain_pending.generation=generation;
    int result=0;
    if(!persistent_mode||handshake->state()==Handshake::Established)result=call(NET_WIFI_ETH_GET,&plain_pending,sizeof(plain_pending));
    if(result==-2)return;if(result<0){fail("Encrypted network transport is unavailable.");return;}
    if(result){idle_polls=0;unsigned written=0;air_pending={};air_pending.version=1;air_pending.generation=generation;
        if(!frames->transmit(plain_pending.data,plain_pending.length,air_pending.data,sizeof(air_pending.data),written)){fail("Could not encrypt a network frame.");return;}
        air_pending.length=written;erase(&plain_pending,sizeof(plain_pending));return;
    }
    erase(&plain_pending,sizeof(plain_pending));air_pending={};air_pending.version=1;air_pending.generation=generation;
    result=call(NET_WIFI_AIR_GET,&air_pending,sizeof(air_pending));
    if(result==-2)return;if(result<0){fail("Could not receive encrypted network data.");return;}
    if(!result&&idle_polls<8)++idle_polls;
    if(result){idle_polls=0;unsigned written=0;plain_pending={};plain_pending.version=1;plain_pending.generation=generation;
        bool valid=frames->receive(air_pending.data,air_pending.length,plain_pending.data,sizeof(plain_pending.data),written);
        erase(&air_pending,sizeof(air_pending));
        if(valid&&written>=14){unsigned type=be16(plain_pending.data+12);
            if(type==0x888e){
                if(!persistent_mode){fail("The network requested a key update. Restart before another check.");return;}
                const auto& peer=rows[groups[selected].connection_candidate];auto result=handshake->receive(peer.bssid,plain_pending.data+14,written-14,now());
                erase(&plain_pending,sizeof(plain_pending));handle_renewal(result);return;
            }
            if(type==0x0800||type==0x0806)plain_pending.length=written;}
        if(!plain_pending.length)erase(&plain_pending,sizeof(plain_pending));
    }
}
static void start_check(){
    if(stage!=Selecting||!group_count||groups[selected].connection_candidate==UINT32_MAX)return;
    if(!reconnecting&&password->length()<8){message="Enter an 8-63 character WPA2 password.";focus=1;dirty=true;return;}
    unsigned index=groups[selected].connection_candidate;info={};info.version=1;info.index=index;info.generation=generation;
    if(call(NET_WIFI_SESSION_GET,&info,sizeof(info))<0||info.state!=NET_WIFI_SESSION_SELECTING){fail(persistent_mode?"Selection expired. Find networks and try again.":"The selection expired. Restart before another check.");return;}
    uint8_t pmk[32]{};const auto& row=rows[index];
    bool ready=reconnecting;
    if(reconnecting)for(unsigned i=0;i<32;++i)pmk[i]=cached_pmk[i];
    else ready=derive_pmk(password->bytes(),password->length(),row.ssid,row.ssid_length,pmk);password->clear();
#ifdef WYZAR_WIFI_UI
    NetworkWifiStart request{1,index,generation,connect_policy,{}};
    if(ready)for(unsigned i=0;i<32;++i)request.pmk[i]=pmk[i];
    erase(pmk,sizeof(pmk));
    int launched=ready?call(NET_WIFI_START_SERVICE,&request,sizeof(request)):-1;
    erase(&request,sizeof(request));
    if(launched<0){fail("Could not start Wi-Fi service. Find networks and try again.");return;}
    clear_private();forget();delegated=true;awaiting_result=true;stage=Idle;focus=3;dirty=true;
    message="Connecting...";return;
#endif
    if(ready&&persistent_mode&&!reconnecting){forget();for(unsigned i=0;i<32;++i)cached_pmk[i]=pmk[i];cached_length=row.ssid_length;for(unsigned i=0;i<cached_length;++i)cached_ssid[i]=row.ssid[i];}
    if(ready)ready=handshake->begin(pmk,row.bssid,info.local_address,info.rsn_ie,info.rsn_bytes,now(),persistent_mode);erase(pmk,sizeof(pmk));
    if(!ready){fail("Could not prepare secure authentication.");return;}
    NetworkWifiSelection selection{1,index,generation,0};
    if(call(NET_WIFI_CHOOSE,&selection,sizeof(selection))<0){fail(persistent_mode?"Selection expired. Find networks and try again.":"The selection expired. Restart before another check.");return;}
    for(unsigned i=0;i<6;++i)last_peer[i]=row.bssid[i];
    stage=Checking;focus=3;message="Verifying the password...";dirty=true;
}
static bool background_active(){return stage==Scanning||stage==Selecting||stage==Checking||retry_at;}
static bool keep_background(){return stage==Checking||retry_at||(stage==Scanning&&reconnecting&&cached_length);}
static bool retry_discovery(){
    if(declined||!persistent_mode||!ever_connected||!cached_length||retries>=3)return false;
    call(NET_WIFI_STOP);clear_private();stage=Idle;retry_at=now()+(1000u<<retries++);message="Waiting for the previous Wi-Fi network. Retrying...";dirty=true;return true;
}
static void step(){
    if(persistent_mode&&retry_at){
        NetworkWifiStatus state{};state.version=1;if(call(NET_WIFI_STATUS,&state,sizeof(state))<0)return;
        if(state.generation!=generation){clear_private();forget();stage=Idle;message="Another Wi-Fi connection was selected.";dirty=true;return;}
        if(state.sleeping||state.busy)return;
        if(now()<retry_at)return;retry_at=0;reconnecting=true;scan();return;
    }
    if(stage==Scanning){
        NetworkWifiScanQuery query{};query.version=NET_WIFI_SCAN_VERSION;
#ifdef WYZAR_WIFI_UI
        if(!refreshing&&!preview)query.version=NET_WIFI_SCAN_PREVIEW_VERSION;
#endif
        int result=call(NET_WIFI_SCAN_GET,&query,sizeof(query));if(result==-2)return;
#ifdef WYZAR_WIFI_UI
        if(!result&&query.state==NET_WIFI_SCAN_BUSY&&query.count<=32){
            unsigned count=query.count;
            for(unsigned i=0;i<count;++i){
                query.index=i;
                if(call(NET_WIFI_SCAN_GET,&query,sizeof(query))||query.state!=NET_WIFI_SCAN_BUSY||query.count!=count)return;
                rows[i]=query.entry;
            }
            group_count=wifi_network_groups(rows,count,groups,32);
            group_count=wifi_visible_groups(rows,groups,group_count);
            page=0;preview=dirty=true;message="Checking available networks...";return;
        }
        preview=false;
#endif
        if(result<0||query.state!=NET_WIFI_SCAN_READY){
            if(retry_discovery())return;
            NetworkWifiStatus status{};status.version=1;
            bool mismatch=call(NET_WIFI_STATUS,&status,sizeof(status))==0&&status.generation==generation&&
                          status.error==NET_WIFI_ERROR_COUNTRY_MISMATCH;
            fail(mismatch?"Wi-Fi country differs from CA. Transmission blocked.":"Wi-Fi discovery failed. See net wifi for status metadata.");
            return;
        }
        if(!query.count){if(!retry_discovery())fail("No nearby compatible networks were found.");return;}generation=query.generation;
#ifdef WYZAR_WIFI_UI
        NetworkWifiScanEntry previous{};
        if(refreshing&&selected<group_count)previous=rows[groups[selected].representative];
#endif
        for(unsigned i=0;i<query.count&&i<32;++i){query.index=i;if(call(NET_WIFI_SCAN_GET,&query,sizeof(query))<0){fail("Wi-Fi results changed. Restart before another check.");return;}rows[i]=query.entry;}
        group_count=wifi_network_groups(rows,query.count,groups,32);
        if(persistent_mode)group_count=wifi_visible_groups(rows,groups,group_count);
        bool found=false;
        for(unsigned i=0;i<group_count;++i)if(groups[i].connection_candidate!=UINT32_MAX){selected=i;page=i/8;found=true;break;}
        if(!found){if(!retry_discovery())fail("No permitted WPA2-Personal network is available.");return;}
        stage=Selecting;focus=1;
#ifdef WYZAR_WIFI_SERVICE
        if(pending_count){
            for(unsigned k=0;k<pending_count&&!cached_length;++k){
                const auto& p=pending_saved[k];
                if(!p.row.length||p.row.length>32)continue;
                for(unsigned i=0;i<group_count;++i){
                    auto j=groups[i].connection_candidate;
                    if(j>=query.count||j>=32||rows[j].ssid_length!=p.row.length)continue;
                    unsigned n=0;while(n<p.row.length&&p.row.ssid[n]==rows[j].ssid[n])++n;
                    if(n!=p.row.length)continue;
                    cached_length=n;
                    for(unsigned a=0;a<n;++a)cached_ssid[a]=p.row.ssid[a];
                    for(unsigned a=0;a<32;++a)cached_pmk[a]=p.pmk[a];
                    reconnecting=true;break;
                }
            }
            erase(pending_saved,sizeof(pending_saved));pending_count=0;
            if(!cached_length){fail("No saved network in range.");return;}
        }
#endif
#ifdef WYZAR_WIFI_UI
        if(refreshing){
            refreshing=false;focus=0;
            message="Network unavailable. Choose another network.";
            for(unsigned i=0;i<group_count;++i){
                const auto& row=rows[groups[i].representative];
                if(groups[i].connection_candidate==UINT32_MAX||row.security!=previous.security||
                   row.ssid_length!=previous.ssid_length)continue;
                unsigned j=0;
                while(j<row.ssid_length&&row.ssid[j]==previous.ssid[j])++j;
                if(j!=row.ssid_length)continue;
                selected=i;focus=1;
                message=declined?"Access point declined authentication.":"Connection failed. Choose a network to retry.";
                break;
            }
            dirty=true;return;
        }
#endif
        if(persistent_mode&&reconnecting){
            for(unsigned i=0;i<group_count;++i){const auto& row=rows[groups[i].representative];bool same=row.ssid_length==cached_length;
                for(unsigned j=0;j<row.ssid_length&&same;++j)same=row.ssid[j]==cached_ssid[j];
                if(same&&groups[i].connection_candidate!=UINT32_MAX){
                    if(try_other_ap){
                        groups[i].connection_candidate=wifi_retry_on_band(rows,query.count,groups[i].connection_candidate,last_peer,declined,fallback_band);
                        fallback_band=0;
                        try_other_ap=false;
                        if(groups[i].connection_candidate==UINT32_MAX)continue;
                    }
                    declined=false;selected=i;start_check();return;
                }}
            if(declined){fail("Access point declined authentication. No eligible alternative found.");return;}
            if(!retry_discovery())fail("The previous Wi-Fi network is unavailable. Choose a network to reconnect.");return;
        }
        message=persistent_mode?"Choose a network and enter its password to connect.":"Choose your network and enter its password. The check disconnects afterward.";dirty=true;return;
    }
    if(stage==Selecting||stage==Checking||stage==Stopping){
        // A live queue snapshot also validates the owner and session epoch.
        // Keep the local address from the first NETWORKING response for rekeys.
        if(stage==Checking&&persistent_mode&&encrypted_check&&info.state==NET_WIFI_SESSION_NETWORKING){
            NetworkWifiDataInfo queues{};queues.version=1;queues.generation=generation;
            if(call(NET_WIFI_DATA_INFO,&queues,sizeof(queues))==0&&(queues.flags&NET_WIFI_DATA_QUEUE_VALID)){
                data_step(&queues);
                return;
            }
        }
        info={};info.version=1;info.index=group_count?groups[selected].connection_candidate:0;info.generation=generation;
        int status=call(NET_WIFI_SESSION_GET,&info,sizeof(info));
        if(status<0){if(stage==Stopping)return;fail(persistent_mode?"The connection ended. Find networks to reconnect.":"The Wi-Fi session is unavailable. Restart before another check.");return;}
        if(info.state==NET_WIFI_SESSION_FAILED||info.state==NET_WIFI_SESSION_RECONNECTING){
            // One final pre-lease attempt only on a healthy alternative band
            // after two failures. A fresh survey must confirm the target.
            if(persistent_mode&&!ever_connected&&cached_length&&retries==1&&
               info.state==NET_WIFI_SESSION_RECONNECTING&&
               (info.fallback_band==WIFI_BAND_24||info.fallback_band==WIFI_BAND_5)){
                fallback_band=info.fallback_band;try_other_ap=true;
                clear_private();stage=Idle;retry_at=now()+1000;++retries;
                message="Trying the other Wi-Fi band...";dirty=true;return;
            }
            if(info.error==NET_WIFI_ERROR_AUTH_DECLINED){
                // Losing an established link already spent one retry. A
                // refusal on the replacement AP can still use one alternate
                // within the existing budget, never a loop between refusals.
                if(persistent_mode&&cached_length&&!decline_retry_used&&retries<(ever_connected?3u:1u)&&
                   info.state==NET_WIFI_SESSION_RECONNECTING){
                    decline_retry_used=declined=try_other_ap=true;
                    clear_private();stage=Idle;retry_at=now()+(retries?1000u<<retries:200u);++retries;
                    message="Access point declined authentication. Checking for another access point.";dirty=true;return;
                }
                fail("Access point declined authentication.");return;
            }
            if(persistent_mode&&!ever_connected&&cached_length&&!retries&&info.state==NET_WIFI_SESSION_RECONNECTING){
                try_other_ap=true;clear_private();stage=Idle;retry_at=now()+200;++retries;
                message="Wi-Fi link lost. Retrying once...";dirty=true;return;
            }
            if(persistent_mode&&ever_connected&&cached_length&&retries<3&&
               (info.state==NET_WIFI_SESSION_RECONNECTING||info.error!=31)){
                // A requested reconnect has no error. On a link failure, prefer
                // another eligible AP with the same exact SSID and security.
                try_other_ap=info.state==NET_WIFI_SESSION_RECONNECTING&&info.error!=0;
                clear_private();stage=Idle;retry_at=now()+(try_other_ap&&!retries?200u:1000u<<retries);++retries;message="Wi-Fi connection lost. Reconnecting...";dirty=true;return;
            }
            fail(persistent_mode?"Could not connect. Check your password and wireless signal.":stage==Selecting?"The selection expired. Restart before another check.":encrypted_check?"Encrypted network checking did not finish. See net wifi for status.":"Wi-Fi authentication or setup did not finish. Check net wifi status.");return;}
        if(info.state==NET_WIFI_SESSION_FINISHED){bool network=encrypted_check;clear_private();if(persistent_mode){
            NetworkWifiStatus state{};state.version=1;call(NET_WIFI_STATUS,&state,sizeof(state));
            if(state.sleeping&&ever_connected&&cached_length){stage=Idle;retry_at=now()+1000;message="Wi-Fi paused for Sleep. Reconnecting after wake...";dirty=true;return;}
            forget();stage=Idle;message="Wi-Fi disconnected.";dirty=true;return;
        }stage=Finished;message=network?"Encrypted DHCP check passed. Disconnected safely.":"Password verified. Disconnected safely.";dirty=true;return;}
        if(stage!=Checking)return;
        if(info.state==NET_WIFI_SESSION_NETWORKING){data_step();return;}
        if(handshake->tick(now())==Handshake::Aborted){fail("Wi-Fi authentication timed out.");return;}
        if(info.state!=NET_WIFI_SESSION_RUNNING)return;
        if(pending_reply){
            unsigned bytes=0;const uint8_t* outgoing=handshake->outbound(bytes);if(!outgoing||bytes>1024){fail("Could not prepare authentication reply.");return;}
            packet={};packet.version=1;packet.generation=generation;packet.length=bytes;for(unsigned i=0;i<bytes;++i)packet.data[i]=outgoing[i];
            int result=call(NET_WIFI_EAPOL_SEND,&packet,sizeof(packet));erase(&packet,sizeof(packet));
            if(result==-2)return;if(result<0){fail("Could not send authentication reply.");return;}
            pending_reply=false;if(keys_ready){m4_ack=info.tx_acked+1;done_sent=false;}return;
        }
        if(keys_ready&&info.tx_acked>=m4_ack&&!done_sent){
            if(call(NET_WIFI_HANDSHAKE_DONE)==0){done_sent=true;message="Password verified. Preparing encrypted network traffic...";dirty=true;return;}
        }
        if(done_sent)return;
        packet={};packet.version=1;packet.generation=generation;int result=call(NET_WIFI_EAPOL_RECV,&packet,sizeof(packet));
        if(result<0){fail("Could not receive authentication reply.");return;}
        if(!result)return;
        const auto& peer=rows[groups[selected].connection_candidate];auto outcome=handshake->receive(peer.bssid,packet.data,packet.length,now());erase(&packet,sizeof(packet));
        if(outcome==Handshake::Aborted){fail("Password verification failed. Check the password and try after restart.");return;}
        if(outcome==Handshake::InstallKeys){const PendingWifiKeys* keys=handshake->pending_keys();
            bool installed=keys&&frames->activate(*keys,peer.bssid,info.local_address);
            if(!handshake->confirm_keys(installed)){fail("Could not install the authentication keys.");return;}keys_ready=true;pending_reply=true;
        }else if(outcome==Handshake::ReplyReady)pending_reply=true;
    }
}
static void label(const NetworkWifiScanEntry& row,char output[129]){
    unsigned used=0;const char* hex="0123456789abcdef";
    for(unsigned i=0;i<row.ssid_length&&i<32;++i){unsigned c=row.ssid[i];if(c>=32&&c<127&&c!='\\')output[used++]=c;else{output[used++]='\\';output[used++]='x';output[used++]=hex[c>>4];output[used++]=hex[c&15];}}output[used]=0;
}

}
#endif
