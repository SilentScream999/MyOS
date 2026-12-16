#include <cassert>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <sys/random.h>
#include "user/wifi/crypto.h"
#include "user/wifi/handshake.h"
#include "user/wifi/frames.h"
#include "psa/crypto_driver_random.h"
extern "C" void* wyzar_wifi_calloc(size_t n,size_t bytes){return calloc(n,bytes);}
extern "C" void wyzar_wifi_free(void* p){free(p);}
extern "C" int mbedtls_platform_get_entropy(psa_driver_get_entropy_flags_t flags,size_t* estimate,unsigned char* output,size_t bytes){
    if(flags||getrandom(output,bytes,0)!=(long)bytes)return PSA_ERROR_INSUFFICIENT_ENTROPY;*estimate=bytes*8;return 0;
}
static unsigned nibble(char c){return c>='0'&&c<='9'?c-'0':c-'a'+10;}
static void expect(const uint8_t* bytes,const char* hex){for(unsigned i=0;hex[i*2];++i)assert(bytes[i]==(nibble(hex[i*2])*16+nibble(hex[i*2+1])));}
static void decode(const char* hex,uint8_t* bytes){for(unsigned i=0;hex[i*2];++i)bytes[i]=nibble(hex[i*2])*16+nibble(hex[i*2+1]);}
static bool zero(const uint8_t* bytes,unsigned count){for(unsigned i=0;i<count;++i)if(bytes[i])return false;return true;}
static void wrap_for_ap(const uint8_t key_bytes[16],const uint8_t plain[48],uint8_t output[56]){
    using namespace native_wifi;Key key;assert(key.import(key_bytes,16,PSA_KEY_TYPE_AES,PSA_ALG_ECB_NO_PADDING,PSA_KEY_USAGE_ENCRYPT));
    memset(output,0xa6,8);memcpy(output+8,plain,48);uint8_t input[16],encoded[16];
    for(unsigned round=0;round<6;++round)for(unsigned i=1;i<=6;++i){memcpy(input,output,8);memcpy(input+8,output+i*8,8);size_t count=0;
        assert(psa_cipher_encrypt(key.id,PSA_ALG_ECB_NO_PADDING,input,16,encoded,16,&count)==PSA_SUCCESS&&count==16);
        uint64_t counter=round*6+i;for(unsigned j=0;j<8;++j)output[j]=encoded[j]^((counter>>((7-j)*8))&255);memcpy(output+i*8+0,encoded+8,8);
    }erase(input,16);erase(encoded,16);
}
static void handshake_tests(){
    using namespace native_wifi;using H=Handshake;
    uint8_t pmk[32],ap[6]={2,1,2,3,4,5},station[6]={2,6,7,8,9,10},rsn[22]={48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};
    for(unsigned i=0;i<32;++i)pmk[i]=i+1;
    for(unsigned mode=0;mode<16;++mode){H h;assert(h.begin(pmk,ap,station,rsn,22,100,mode>=14));
        uint8_t m1[99]{};m1[0]=2;m1[1]=3;m1[3]=95;m1[4]=2;put16(m1+5,0x008a);put16(m1+7,16);put64(m1+9,1);
        for(unsigned i=0;i<32;++i)m1[17+i]=i+1;
        assert(h.receive(station,m1,99,101)==H::Ignored&&h.error()==H::WrongPeer&&h.state()==H::WaitingM1);
        assert(h.receive(ap,m1,99,102)==H::ReplyReady&&h.state()==H::WaitingM3);
        unsigned size=0;const uint8_t* m2=h.outbound(size);assert(size==121&&be16(m2+5)==0x010a&&be16(m2+7)==0&&be16(m2+97)==22);
        uint8_t snonce[32],ptk[48],mic[16];memcpy(snonce,m2+17,32);assert(derive_ptk(pmk,ap,station,m1+17,snonce,ptk));
        assert(eapol_mic(ptk,m2,size,mic)&&equal_secret(mic,m2+81,16));
        assert(h.receive(ap,m1,99,103)==H::ReplyReady);m2=h.outbound(size);assert(equal_secret(snonce,m2+17,32));
        if(mode==7){assert(h.tick(10100)==H::Aborted&&h.error()==H::Timeout&&!h.pending_keys()&&!h.outbound(size));continue;}
        uint8_t plaintext[48]{};memcpy(plaintext,rsn,22);plaintext[22]=221;plaintext[23]=22;
        plaintext[24]=0;plaintext[25]=15;plaintext[26]=172;plaintext[27]=1;plaintext[28]=1;
        for(unsigned i=0;i<16;++i)plaintext[30+i]=0x40+i;plaintext[46]=221;
        if(mode==4)plaintext[4]^=1; // Authenticated RSN mismatch must fail.
        uint8_t m3[155]{};m3[0]=2;m3[1]=3;put16(m3+2,151);m3[4]=2;put16(m3+5,0x13ca);put16(m3+7,16);put64(m3+9,2);memcpy(m3+17,m1+17,32);m3[65]=5;put16(m3+97,56);
        wrap_for_ap(ptk+16,plaintext,m3+99);
        if(mode==3)m3[17]^=1;
        if(mode==5)m3[99]^=1; // Valid outer MIC, invalid wrap integrity.
        if(mode==6)put64(m3+9,1);
        if(mode==10)put16(m3+2,150);
        if(mode==11)put16(m3+5,0x13c9);
        if(mode==12)put16(m3+5,0x03ca);
        if(mode==13)m3[71]=1; // CCMP RSC must fit its 48-bit packet number.
        assert(eapol_mic(ptk,m3,155,mic));memcpy(m3+81,mic,16);
        if(mode==2)m3[81]^=1;
        auto result=h.receive(ap,m3,155,104);
        if(mode==2||mode==3||mode==6||(mode>=10&&mode<=12)){assert(result==H::Ignored&&h.state()==H::WaitingM3&&!h.pending_keys());continue;}
        if(mode==4||mode==5||mode==13){assert(result==H::Aborted&&h.state()==H::Failed&&!h.pending_keys()&&!h.outbound(size));continue;}
        assert(result==H::InstallKeys&&h.state()==H::AwaitingKeyInstall&&!h.outbound(size));
        const auto* keys=h.pending_keys();assert(keys&&equal_secret(keys->pairwise,ptk+32,16)&&equal_secret(keys->group,plaintext+30,16)&&keys->group_index==1&&keys->group_receive_pn==5);
        if(mode==8){assert(!h.confirm_keys(false)&&h.state()==H::Failed&&h.error()==H::InstallFailure&&!h.pending_keys());continue;}
        assert(h.confirm_keys(true)&&h.state()==H::Established&&!h.pending_keys());
        const uint8_t* m4=h.outbound(size);assert(size==99&&be16(m4+5)==0x030a&&be16(m4+7)==0);
        assert(eapol_mic(ptk,m4,size,mic)&&equal_secret(mic,m4+81,16));
        assert(h.receive(ap,m3,155,105)==H::ReplyReady&&!h.pending_keys()); // duplicate M3 never reinstalls keys.
        put64(m3+9,3);assert(eapol_mic(ptk,m3,155,mic));memcpy(m3+81,mic,16);
        assert(h.receive(ap,m3,155,106)==H::ReplyReady&&!h.pending_keys()); // retry with advanced replay counter.
        if(mode==9){plaintext[30]^=1;wrap_for_ap(ptk+16,plaintext,m3+99);put64(m3+9,4);assert(eapol_mic(ptk,m3,155,mic));memcpy(m3+81,mic,16);
            assert(h.receive(ap,m3,155,107)==H::Aborted&&!h.pending_keys());}
        if(mode==14){
            Frames frames;PendingWifiKeys initial{};memcpy(initial.pairwise,ptk+32,16);memcpy(initial.group,plaintext+30,16);initial.group_index=1;initial.group_receive_pn=5;
            assert(frames.activate(initial,ap,station));
            // AP-authenticated GTK rotation, encrypted key data and duplicate
            // delivery. Identical keys must retain their receive packet numbers.
            put16(m3+5,0x1382);put64(m3+9,4);
            memmove(plaintext,plaintext+22,24);memset(plaintext+24,0,24);plaintext[24]=221;plaintext[6]=2;plaintext[8]^=1; // GTK-only KDE, no RSN IE required in G1.
            wrap_for_ap(ptk+16,plaintext,m3+99);assert(eapol_mic(ptk,m3,155,mic));memcpy(m3+81,mic,16);
            m3[81]^=1;assert(h.receive(ap,m3,155,108)==H::Ignored&&!h.pending_keys());m3[81]^=1;
            assert(h.receive(ap,m3,155,109)==H::InstallKeys&&h.group_only());
            assert(frames.renew(*h.pending_keys(),true)&&h.confirm_keys(true));
            assert(h.receive(ap,m3,155,110)==H::ReplyReady&&!h.pending_keys());
            const uint8_t* reply=h.outbound(size);assert(size==99&&be16(reply+5)==0x0302&&eapol_mic(ptk,reply,size,mic)&&equal_secret(mic,reply+81,16));
            put64(m3+9,3);assert(eapol_mic(ptk,m3,155,mic));memcpy(m3+81,mic,16);assert(h.receive(ap,m3,155,111)==H::Ignored);
        }
        if(mode==15){
            // A new pairwise M1 derives a fresh SNonce/PTK from the retained
            // PMK. A previously accepted M1 cannot restart/reinstall keys.
            put64(m1+9,3);assert(h.receive(ap,m1,99,108)==H::Ignored);
            put64(m1+9,4);m1[17]^=0x40;assert(h.receive(ap,m1,99,109)==H::ReplyReady);
            const uint8_t* reply=h.outbound(size);uint8_t renewed[48];assert(derive_ptk(pmk,ap,station,m1+17,reply+17,renewed)&&!equal_secret(renewed,ptk,48));
            put16(m3+5,0x13ca);put64(m3+9,5);memcpy(m3+17,m1+17,32);wrap_for_ap(renewed+16,plaintext,m3+99);
            assert(eapol_mic(renewed,m3,155,mic));memcpy(m3+81,mic,16);assert(h.receive(ap,m3,155,110)==H::InstallKeys&&!h.group_only());
            assert(equal_secret(h.pending_keys()->pairwise,renewed+32,16)&&h.confirm_keys(true));
            assert(h.receive(ap,m3,155,111)==H::ReplyReady&&!h.pending_keys());erase(renewed,sizeof(renewed));
        }
        h.clear();assert(h.state()==H::Idle&&!h.pending_keys()&&!h.outbound(size));
    }
    H unsupported;rsn[20]=192;assert(!unsupported.begin(pmk,ap,station,rsn,22,100)&&unsupported.error()==H::Unsupported);
    puts("PASS: simulated WPA2 four-way handshake, peer/RSN binding, M2/M4 MICs, nonce/replay rejection, wrapped GTK integrity, install confirmation, duplicate M3 without key reinstall, timeout and cleanup");
}
static unsigned ap_data(native_wifi::CcmpKey& key,const uint8_t ap[6],const uint8_t destination[6],const uint8_t source[6],unsigned key_id,bool qos,uint8_t output[128]){
    using namespace native_wifi;memset(output,0,128);output[0]=qos?0x88:8;output[1]=0x42;
    memcpy(output+4,destination,6);memcpy(output+10,ap,6);memcpy(output+16,source,6);unsigned header=qos?26:24;
    uint8_t aad[24]={output[0],0x42};memcpy(aad+2,output+4,18);if(qos){output[24]=3;aad[22]=3;}
    const uint8_t payload[16]={0xaa,0xaa,3,0,0,0,8,0,0x45,0,0,0,0,0,0,0};uint64_t pn;unsigned size=0;
    assert(key.encrypt(ap,qos?3:16,aad,qos?24:22,payload,16,output+header+8,128-header-8,size,pn));
    output[header]=pn;output[header+1]=pn>>8;output[header+3]=0x20|(key_id<<6);for(unsigned i=0;i<4;++i)output[header+4+i]=pn>>((i+2)*8);
    return header+8+size;
}
static void frame_tests(){
    using namespace native_wifi;PendingWifiKeys keys;for(unsigned i=0;i<16;++i){keys.pairwise[i]=i;keys.group[i]=32+i;}keys.group_index=1;keys.group_receive_pn=5;
    uint8_t ap[6]={2,1,2,3,4,5},station[6]={2,6,7,8,9,10},source[6]={2,11,12,13,14,15},broadcast[6]={255,255,255,255,255,255};
    Frames client;assert(client.activate(keys,ap,station)&&client.active()&&!client.activate(keys,ap,station));
    uint8_t ethernet[46]{};memcpy(ethernet,source,6);memcpy(ethernet+6,station,6);ethernet[12]=8;ethernet[14]=0x45;
    uint8_t wire[128],plain[1514];unsigned bytes=0,size=0;
    assert(client.transmit(ethernet,46,wire,sizeof(wire),bytes)&&bytes==80&&wire[0]==8&&wire[1]==0x41&&wire[24]==1&&wire[27]==0x20);
    CcmpKey ap_pair,ap_group;assert(ap_pair.install(keys.pairwise)&&ap_group.install(keys.group));ap_group.transmit=5;
    uint8_t associated[22]={8,0x41};memcpy(associated+2,wire+4,18);
    assert(ap_pair.decrypt(station,16,1,associated,22,wire+32,bytes-32,plain,sizeof(plain),size)&&size==40&&plain[6]==8&&plain[8]==0x45);
    for(unsigned mode=0;mode<8;++mode){bytes=ap_data(ap_pair,ap,station,source,0,mode==1,wire);uint8_t pristine[128];memcpy(pristine,wire,128);
        if(mode==2)wire[1]&=~0x40;
        if(mode==3)wire[10]^=2;
        if(mode==4)wire[22]|=1;
        if(mode==5)wire[27]=0x60;
        if(mode==6)wire[bytes-1]^=1;
        if(mode==7)wire[16]^=2;
        if(mode>=2){assert(!client.receive(wire,bytes,plain,sizeof(plain),size)&&!size&&zero(plain,sizeof(plain)));memcpy(wire,pristine,128);}
        assert(client.receive(wire,bytes,plain,sizeof(plain),size)&&size==22&&!memcmp(plain,station,6)&&!memcmp(plain+6,source,6)&&plain[14]==0x45);
        assert(!client.receive(wire,bytes,plain,sizeof(plain),size)&&zero(plain,sizeof(plain)));
    }
    bytes=ap_data(ap_group,ap,broadcast,source,1,false,wire);assert(client.receive(wire,bytes,plain,sizeof(plain),size)&&!memcmp(plain,broadcast,6));
    assert(client.renew(keys,false));assert(client.transmit(ethernet,46,wire,sizeof(wire),bytes)&&wire[24]==2);
    PendingWifiKeys rotated=keys;rotated.group[0]^=0x80;rotated.group_index=2;rotated.group_receive_pn=8;
    assert(client.renew(rotated,true)); // Previous GTK remains usable during the transition.
    bytes=ap_data(ap_group,ap,broadcast,source,1,false,wire);assert(client.receive(wire,bytes,plain,sizeof(plain),size));
    assert(!client.receive(wire,bytes,plain,sizeof(plain),size));
    assert(client.renew(rotated,true));assert(client.transmit(ethernet,46,wire,sizeof(wire),bytes)&&wire[24]==3);
    rotated.pairwise[0]^=0x40;assert(client.renew(rotated,false));assert(client.transmit(ethernet,46,wire,sizeof(wire),bytes)&&wire[24]==1);
    assert(client.renew(rotated,false));assert(client.transmit(ethernet,46,wire,sizeof(wire),bytes)&&wire[24]==2);
    assert(!client.renew(keys,false)); // Rotating back to a previous PTK cannot reset its PN.
    {
        Frames boundary;assert(boundary.activate(keys,ap,station));uint8_t maximum[1514]{},encoded[1562]{},decoded[1514]{};
        memcpy(maximum,source,6);memcpy(maximum+6,station,6);maximum[12]=8;for(unsigned i=14;i<sizeof(maximum);++i)maximum[i]=i%251;
        assert(boundary.transmit(maximum,sizeof(maximum),encoded,sizeof(encoded),bytes)&&bytes==1548);
        uint8_t aad[22]={8,0x41};memcpy(aad+2,encoded+4,18);CcmpKey receiver;assert(receiver.install(keys.pairwise));
        assert(receiver.decrypt(station,16,1,aad,22,encoded+32,bytes-32,decoded,sizeof(decoded),size)&&size==1508&&!memcmp(decoded+8,maximum+14,1500));
        assert(!boundary.transmit(maximum,1515,encoded,sizeof(encoded),bytes));
    }
    client.clear();assert(!client.active()&&!client.receive(wire,bytes,plain,sizeof(plain),size)&&zero(plain,sizeof(plain)));
    puts("PASS: managed-station Ethernet/802.11 CCMP framing, QoS, GTK/RSC, AP binding, MIC/replay checks and plaintext/fragment rejection");
}
int main(){
    using namespace native_wifi;
    assert(psa_crypto_init()==PSA_SUCCESS);
    uint8_t pmk[32],ptk[48],ap[6]={2,1,2,3,4,5},station[6]={2,6,7,8,9,10},anonce[32],snonce[32];
    for(unsigned i=0;i<32;++i){anonce[i]=i;snonce[i]=32+i;}
    // Public IEEE 802.11i Annex H.4 vector, never an owner's credential.
    const uint8_t vector_phrase[]={'p','a','s','s','w','o','r','d'},vector_ssid[]={'I','E','E','E'};
    assert(derive_pmk(vector_phrase,8,vector_ssid,4,pmk));
    expect(pmk,"f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e");
    assert(derive_ptk(pmk,ap,station,anonce,snonce,ptk));
    expect(ptk,"50d01d0ad58a3635ed0f2c774e5f5c23c12e2e4907f677f23da6d8cb765906a836f1ad8d725a07f90580e22424495c82");
    uint8_t swapped[48];assert(derive_ptk(pmk,station,ap,snonce,anonce,swapped)&&!memcmp(ptk,swapped,48));
    uint8_t eapol[99]{};eapol[0]=2;eapol[1]=3;eapol[3]=95;eapol[4]=2;eapol[5]=1;eapol[6]=10;eapol[8]=16;
    for(unsigned i=0;i<8;++i)eapol[9+i]=i;memcpy(eapol+17,snonce,32);uint8_t mic[16];
    assert(eapol_mic(ptk,eapol,99,mic));expect(mic,"6465663c9427cd7a08ea587367047a9c");
    memcpy(eapol+81,mic,16);assert(eapol_mic(ptk,eapol,99,mic));expect(mic,"6465663c9427cd7a08ea587367047a9c");
    assert(!eapol_mic(ptk,eapol,98,mic)&&zero(mic,16));
    assert(!derive_pmk(vector_phrase,7,vector_ssid,4,pmk)&&zero(pmk,32));
    uint8_t invalid[8]={1,2,3,4,5,6,7,8};assert(!derive_pmk(invalid,8,vector_ssid,4,pmk));
    // RFC 3394 section 4.1, 128-bit KEK and 128-bit wrapped key.
    uint8_t kek[16],wrapped[24],plain[512];unsigned written=0;
    for(unsigned i=0;i<16;++i)kek[i]=i;
    decode("1fa68b0a8112b447aef34bd8fb5a7b829d3e862371d2cfe5",wrapped);
    assert(unwrap_key_data(kek,wrapped,24,plain,sizeof(plain),written)&&written==16);expect(plain,"00112233445566778899aabbccddeeff");
    wrapped[0]^=1;assert(!unwrap_key_data(kek,wrapped,24,plain,sizeof(plain),written)&&!written&&zero(plain,sizeof(plain)));
    assert(!unwrap_key_data(kek,wrapped,23,plain,sizeof(plain),written));
    CcmpKey tx,rx;assert(tx.install(kek)&&rx.install(kek));uint8_t aad[22],message[16],cipher[24],decoded[16];
    for(unsigned i=0;i<22;++i)aad[i]=i;for(unsigned i=0;i<16;++i)message[i]=i;uint64_t pn;
    assert(tx.encrypt(ap,3,aad,22,message,16,cipher,24,written,pn)&&pn==1&&written==24);
    // Independent Python cryptography AESCCM result for these synthetic inputs.
    expect(cipher,"cb99393c79292cc07742a581bc2b68fde555f12cd92d35ec");
    cipher[23]^=1;assert(!rx.decrypt(ap,3,pn,aad,22,cipher,24,decoded,16,written)&&!rx.receive[3]&&zero(decoded,16));cipher[23]^=1;
    assert(rx.decrypt(ap,3,pn,aad,22,cipher,24,decoded,16,written)&&written==16&&!memcmp(decoded,message,16));
    assert(!rx.decrypt(ap,3,pn,aad,22,cipher,24,decoded,16,written)&&zero(decoded,16));
    assert(!tx.install(kek)&&tx.transmit==1&&!rx.install(kek)&&rx.receive[3]==1);
    assert(!rx.decrypt(ap,4,pn,aad,22,cipher,24,decoded,16,written)&&rx.receive[4]==0);
    tx.transmit=0xffffffffffffull;assert(!tx.encrypt(ap,3,aad,22,message,16,cipher,24,written,pn));
    tx.clear();rx.clear();assert(!tx.installed&&!rx.installed&&zero(tx.tk,16)&&!rx.receive[3]);
    handshake_tests();
    frame_tests();
    puts("PASS: public PMK, independent PTK/EAPOL MIC, RFC 3394 unwrap, CCM known answers, tag/replay rejection, PN exhaustion and identical-key reinstall prevention");
}
