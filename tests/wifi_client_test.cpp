#include <cassert>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <sys/random.h>
#define NATIVE_HOST_TEST
#ifndef WYZAR_WIFI_UI
#define WYZAR_WIFI_SERVICE
#endif
#define WYZAR_NATIVE_PLATFORM_H
#include "src/core/platform_abi.h"
static uint64_t clock_ms=100;
static uint64_t native_monotonic_ms(){return clock_ms;}
#include "user/wifi_client.h"
#include "psa/crypto_driver_random.h"
extern "C" void* wyzar_wifi_calloc(size_t n,size_t bytes){return calloc(n,bytes);}
extern "C" void wyzar_wifi_free(void* p){free(p);}
extern "C" int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags,size_t* estimate,unsigned char* output,size_t bytes){
    if(flags||getrandom(output,bytes,0)!=(long)bytes)return PSA_ERROR_INSUFFICIENT_ENTROPY;*estimate=bytes*8;return 0;
}
static unsigned fake_state=NET_WIFI_SESSION_FAILED,fake_error=34,starts=0,choices=0;
static unsigned fake_fallback=0;
static bool sleeping=false,busy=false,first_pass=false;
static unsigned queue_reads=0,session_reads=0;
static unsigned other_generation=0;static bool stale_at_start=false;
static uint64_t native_call(uint64_t syscall,uint64_t action,uint64_t output,uint64_t,uint64_t,uint64_t){
    if(syscall!=SYS_NETWORK)return (uint64_t)-1;
    if(action==NET_WIFI_SESSION_GET)++session_reads;
    if(action==NET_WIFI_DATA_INFO){
        auto& queues=*(NetworkWifiDataInfo*)output;
        assert(queues.version==1&&queues.generation==wifi_client::generation);
        ++queue_reads;
        if(fake_state==NET_WIFI_SESSION_NETWORKING)queues.flags=NET_WIFI_DATA_QUEUE_VALID;
        return 0;
    }
    if(action==NET_WIFI_STOP)return 0;
#ifdef WYZAR_WIFI_UI
    if(action==NET_WIFI_START_SERVICE)return 0;
    if(action==NET_WIFI_CONNECT){
        const auto& request=*(NetworkWifiConnectRequest*)output;
        assert(request.flags==NET_WIFI_CONNECT_REFRESH&&request.generation==9);
        if(stale_at_start)return (uint64_t)-6;
        ++starts;return 0;
    }
#else
    if(action==NET_WIFI_CONNECT){const auto& request=*(NetworkWifiConnectRequest*)output;
        if(request.flags==NET_WIFI_CONNECT_SAVED){assert(!request.generation);++starts;return 0;}
        assert(request.version==1&&request.flags==NET_WIFI_CONNECT_AUTO&&request.generation==wifi_client::generation);if(stale_at_start)return (uint64_t)-6;++starts;return 0;}
#endif
    if(action==NET_WIFI_CHOOSE){++choices;return 0;}
    if(action==NET_WIFI_STATUS){auto& status=*(NetworkWifiStatus*)output;status={};status.version=1;status.available=1;status.state=fake_state;status.sleeping=sleeping;status.busy=busy;status.generation=other_generation?other_generation:wifi_client::generation;return 0;}
    if(action==NET_WIFI_SESSION_GET){auto& info=*(NetworkWifiSessionInfo*)output;unsigned generation=info.generation;info={};info.version=1;info.generation=generation;info.state=fake_state;info.error=fake_error;
        info.fallback_band=fake_fallback;
        const uint8_t rsn[22]={48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};info.rsn_bytes=22;memcpy(info.rsn_ie,rsn,22);const uint8_t mac[6]={2,6,7,8,9,10};memcpy(info.local_address,mac,6);return 0;}
    if(action==NET_WIFI_SCAN_GET){auto& query=*(NetworkWifiScanQuery*)output;
        auto version=query.version;
        if(first_pass&&version!=NET_WIFI_SCAN_PREVIEW_VERSION)return (uint64_t)-2;
        query={};query.version=version;query.generation=10;query.state=first_pass?NET_WIFI_SCAN_BUSY:NET_WIFI_SCAN_READY;query.count=1;
        memcpy(query.entry.ssid,"TestNet",7);query.entry.ssid_length=7;query.entry.security=NET_WIFI_SECURITY_WPA2_CCMP;query.entry.flags=first_pass?0:NET_WIFI_BSS_INITIAL_JOIN;
        const uint8_t ap[6]={2,1,2,3,4,5};memcpy(query.entry.bssid,ap,6);
        query.entry.channel=fake_fallback?40:10;query.entry.signal_dbm=-60;
        if(fake_fallback)query.entry.bssid[5]=6;
        return 0;}
    return (uint64_t)-1;
}
static void remember(){namespace c=wifi_client;c::ever_connected=true;c::cached_length=7;memcpy(c::cached_ssid,"TestNet",7);memset(c::cached_pmk,7,32);c::group_count=1;c::groups[0].connection_candidate=0;c::stage=c::Checking;c::generation=9;}
int main(){
    namespace c=wifi_client;native_wifi::Handshake handshake;native_wifi::Frames frames;native_wifi::Passphrase password;
    NetworkWifiDataInfo status{};status.dhcp_state=net::DhcpBackoff;c::address_progress(status);
    assert(strstr(c::message,"retry"));c::dirty=false;c::address_progress(status);assert(!c::dirty);
    status.dhcp_state=net::DhcpBound;status.flags=NET_WIFI_DATA_DHCP_BOUND;c::address_progress(status);
    assert(c::message==c::connected_message&&c::dirty&&c::ever_connected);
    c::retries=2;c::address_progress(status);clock_ms+=29999;c::address_progress(status);
    assert(c::retries==2);++clock_ms;c::address_progress(status);assert(!c::retries);
    clock_ms-=30000;
#ifdef WYZAR_WIFI_UI
    c::handshake=&handshake;c::frames=&frames;c::password=&password;c::persistent_mode=c::crypto_ready=true;
    assert(psa_crypto_init()==PSA_SUCCESS);
    first_pass=true;c::stage=c::Scanning;c::step();
    assert(c::preview&&c::group_count==1&&c::groups[0].connection_candidate==UINT32_MAX);
    c::step();assert(c::stage==c::Scanning&&!choices);
    first_pass=false;c::step();
    assert(!c::preview&&c::stage==c::Selecting&&c::groups[0].connection_candidate==0);
    c::generation=9;c::group_count=2;c::groups[1]={1,1,1};c::selected=1;
    auto& row=c::rows[1];memcpy(row.ssid,"TestNet",7);row.ssid_length=7;row.security=NET_WIFI_SECURITY_WPA2_CCMP;
    for(int i=0;i<8;++i)password.key('x',0);
    fake_state=NET_WIFI_SESSION_SELECTING;c::stage=c::Selecting;c::start_check();
    assert(c::awaiting_result&&!password.length()&&c::group_count==2);
    busy=true;fake_state=NET_WIFI_SESSION_RECONNECTING;c::check_handoff();assert(!starts&&c::awaiting_result);
    busy=false;fake_state=NET_WIFI_SESSION_FAILED;c::check_handoff();c::check_handoff();
    assert(starts==1&&c::refreshing&&c::group_count==2);
    c::step();assert(c::stage==c::Selecting&&c::selected==0&&c::generation==10&&c::focus==1&&!password.length());
    c::generation=9;c::awaiting_result=true;c::rows[0].ssid[0]='X';c::check_handoff();c::step();
    assert(c::focus==0&&c::stage==c::Selecting&&starts==2&&!choices);
    c::generation=9;c::awaiting_result=true;stale_at_start=true;c::check_handoff();
    assert(c::stage==c::Idle&&!c::refreshing&&starts==2);
    c::awaiting_result=true;fake_state=NET_WIFI_SESSION_DISABLED;c::check_handoff();assert(!c::awaiting_result&&starts==2);
    puts("PASS: failed handoff, one refresh, reordered/missing AP, revoked attempt, radio off and cleared password");
    return 0;
#endif
    c::handshake=&handshake;c::frames=&frames;c::password=&password;c::persistent_mode=c::crypto_ready=true;remember();
    native_wifi::PendingWifiKeys keys{};
    const uint8_t peer[6]={2,1},local[6]={2,2};
    assert(frames.activate(keys,peer,local));
    c::ever_connected=false;c::encrypted_check=true;c::info.state=fake_state=NET_WIFI_SESSION_NETWORKING;
    for(unsigned i=0;i<16;++i)c::step();
    assert(queue_reads==16&&!session_reads&&c::poll_delay_ms()==8);
    assert(!c::ever_connected);fake_state=NET_WIFI_SESSION_RECONNECTING;c::step();
    assert(queue_reads==17&&session_reads==1);
    assert(c::retry_at==300&&c::retries==1&&c::cached_length==7);
    c::retry_at=0;c::stage=c::Checking;c::step();assert(c::stage==c::Failed&&!c::cached_length);
    fake_state=NET_WIFI_SESSION_FAILED;c::retries=0;remember();
    c::step();assert(c::stage==c::Idle&&c::retry_at==1100&&c::cached_length==7);
    clock_ms=1200;sleeping=true;c::step();assert(!starts);sleeping=false;busy=true;c::step();assert(!starts);busy=false;c::step();assert(starts==1&&c::stage==c::Scanning);
    fake_state=NET_WIFI_SESSION_SELECTING;fake_error=0;c::step();assert(c::stage==c::Checking&&choices==1&&handshake.state()==native_wifi::Handshake::WaitingM1&&c::cached_length==7);
    fake_state=NET_WIFI_SESSION_FINISHED;sleeping=true;c::step();assert(c::retry_at&&c::cached_length==7);clock_ms=2300;c::step();assert(starts==1);sleeping=false;c::step();assert(starts==2);
    // A closed Settings window must keep its owner through wake discovery.
    assert(c::keep_background()&&c::stage==c::Scanning);
    fake_state=NET_WIFI_SESSION_SELECTING;c::step();assert(choices==2&&c::stage==c::Checking&&c::keep_background());
    fake_state=NET_WIFI_SESSION_FINISHED;c::step();assert(!c::cached_length&&!c::background_active()&&!c::keep_background());for(auto b:c::cached_pmk)assert(!b);
    remember();fake_state=NET_WIFI_SESSION_RECONNECTING;fake_error=31;c::retries=0;c::step();assert(c::retry_at&&c::cached_length==7);
    c::retry_at=0;remember();c::retries=3;fake_state=NET_WIFI_SESSION_FAILED;fake_error=34;c::step();assert(c::stage==c::Failed&&!c::cached_length);for(auto b:c::cached_pmk)assert(!b);
    remember();c::retries=0;c::step();other_generation=10;busy=true;c::step();assert(!c::cached_length&&!c::retry_at&&starts==2);other_generation=0;busy=false;
    remember();c::retries=0;c::step();clock_ms+=2000;stale_at_start=true;c::step();assert(!c::cached_length&&!c::retry_at&&starts==2);
    stale_at_start=false;fake_state=NET_WIFI_SESSION_RECONNECTING;fake_error=NET_WIFI_ERROR_AUTH_DECLINED;
    remember();c::ever_connected=false;c::retries=0;
    const uint8_t rejected[]={2,1,2,3,4,5};memcpy(c::last_peer,rejected,6);
    unsigned before=choices;c::step();assert(c::declined&&c::retry_at&&c::retries==1);
    clock_ms+=1100;c::step();fake_state=NET_WIFI_SESSION_SELECTING;c::step();
    assert(c::stage==c::Failed&&!c::cached_length&&choices==before);
    remember();c::ever_connected=false;c::retries=0;fake_state=NET_WIFI_SESSION_RECONNECTING;
    c::last_peer[0]=2;c::step();clock_ms+=1100;c::step();fake_state=NET_WIFI_SESSION_SELECTING;c::step();
    assert(c::stage==c::Checking&&choices==before+1&&!c::declined);
    fake_state=NET_WIFI_SESSION_RECONNECTING;c::step();assert(c::stage==c::Failed&&!c::retry_at&&!c::cached_length);
    // A live link dropped, then the first replacement AP declined.
    remember();c::retries=1;c::last_peer[0]=2;fake_state=NET_WIFI_SESSION_RECONNECTING;
    c::step();assert(c::declined&&c::retry_at==clock_ms+2000&&c::retries==2);
    clock_ms+=2000;c::step();fake_state=NET_WIFI_SESSION_SELECTING;c::step();
    assert(c::stage==c::Checking&&choices==before+2&&!c::declined);
    fake_state=NET_WIFI_SESSION_RECONNECTING;c::step();
    assert(c::stage==c::Failed&&!c::retry_at&&!c::cached_length);
    remember();c::retries=3;c::step();assert(!c::retry_at&&!c::cached_length);
#ifdef WYZAR_WIFI_SERVICE
    c::forget();c::retries=0;c::pending_count=2;
    c::pending_saved[0].row.length=1;c::pending_saved[0].row.ssid[0]='X';
    auto& candidate=c::pending_saved[1];candidate.row.length=7;
    memcpy(candidate.row.ssid,"TestNet",7);memset(candidate.pmk,9,32);
    fake_state=NET_WIFI_SESSION_SELECTING;before=choices;
    c::scan(0,true);assert(c::stage==c::Scanning);
    c::step();assert(c::stage==c::Checking&&choices==before+1&&!c::pending_count);
    assert(c::cached_pmk[0]==9&&!candidate.pmk[0]&&!password.length());
    fake_state=NET_WIFI_SESSION_RECONNECTING;fake_error=34; // association_timeout
    c::step();assert(c::retries==1&&c::retry_at&&c::cached_pmk[0]==9);
    clock_ms+=300;c::step();assert(c::stage==c::Scanning);
    fake_state=NET_WIFI_SESSION_SELECTING;c::step();
    assert(c::stage==c::Checking&&choices==before+2&&!password.length());
    fake_fallback=WIFI_BAND_5;
    fake_state=NET_WIFI_SESSION_RECONNECTING;c::step();
    assert(c::retry_at&&c::retries==2&&c::fallback_band==WIFI_BAND_5);
    clock_ms+=1100;c::step();fake_state=NET_WIFI_SESSION_SELECTING;c::step();
    assert(c::stage==c::Checking&&choices==before+3&&c::cached_pmk[0]==9);
    fake_state=NET_WIFI_SESSION_RECONNECTING;c::step();
    assert(c::stage==c::Failed&&!c::retry_at&&!c::cached_length);
    puts("PASS: saved startup selected the available profile without a password");
#endif
    puts("PASS: RAM-only reconnect/backoff, same-network selection without retyping, sleep/busy deferral, wake retry, explicit reset, manual disconnect and retry-exhaustion clearing");
}
