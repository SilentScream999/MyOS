#include "iwl8265_scan_fixture.h"
#include "src/net/iwl8265_association.h"
#include "src/net/wifi_session.h"
#include "src/net/wifi_data.h"
namespace as=fw::association;
struct AssociationIo:ScanIo {
    unsigned management_count=0;bool early_reply=false,bad_tx=false,wrong_tx_queue=false,malformed_tx=false;
    bool lose_first_auth=false,switched=false;
    bool drop_first_reply=false;
    unsigned auth_requests=0;
    bool decline_auth=false,no_auth=false,reject_auth=false,reject_assoc=false,wrong_peer=false,firmware_mac_error=false,early_event=false;
    unsigned event_error=0;bool zero_event_status=false,event_start_failed=false,omit_event=false;
    unsigned eapol_mode=0,data_count=0;
    unsigned network_mode=0,encrypted_count=0,disconnect_type=0,auth_disconnect=0,m2_disconnect=0;
    unsigned completion_delay=0;
    uint64_t release_at=0;
    void sleep_tick(){
        ScanIo::sleep_tick();
        if(release_at&&clock>=release_at){
            nv::store16(memory.data()+fw::rx_status,produced);release_at=0;
        }
    }
    AssociationIo(Pci& p,const fw::Image& init,const fw::Image& op,std::vector<uint8_t>& bytes,uint64_t address):ScanIo(p,init,op,bytes,address){
        association_beacon=country_update=true;clock_limit=80000000;
        for(unsigned i=0;i<11;++i){sections[3][i*2]=9;sections[3][i*2+1]=1;}
    }
    bool omit_beacon=false,wrong_beacon=false;
    void five_beacon(){
        std::vector<uint8_t> phy(68);nv::store16(phy.data()+22,primary);put(phy,28,45);packet(0xc0,0,0x80,0,phy);
        auto frame=beacon();frame[47]=primary;if(wrong_beacon)frame[38]='X';frame[15]^=0x10;frame[21]^=0x10;ie(frame,5,{0,2,0,0});
        std::vector<uint8_t> packet_data(frame.size()+8);nv::store16(packet_data.data(),frame.size());
        memcpy(packet_data.data()+4,frame.data(),frame.size());put(packet_data,4+frame.size(),3);
        packet(0xc1,0,0x80,0,packet_data);
    }
    void time_event(){if(omit_event)return;std::vector<uint8_t> event(24);put(event,8,42);put(event,16,1);put(event,20,event_start_failed?0:1);packet(0x2a,0,0x80,0,event);if(primary>14&&!omit_beacon)five_beacon();}
    void eapol(unsigned info,const uint8_t* outgoing){
        bool qos=eapol_mode==2;unsigned header=qos?26:24;std::vector<uint8_t> frame(header+8+99);frame[0]=qos?0x88:8;frame[1]=2;
        memcpy(frame.data()+4,outgoing+10,6);memcpy(frame.data()+10,outgoing+4,6);memcpy(frame.data()+16,outgoing+4,6);
        const uint8_t snap[8]={0xaa,0xaa,3,0,0,0,0x88,0x8e};memcpy(frame.data()+header,snap,8);
        auto* p=frame.data()+header+8;p[0]=2;p[1]=3;p[3]=95;p[4]=2;p[5]=info>>8;p[6]=info;p[8]=16;
        if(m2_disconnect==3&&info==0x13ca)frame[16]^=2;
        if(eapol_mode==3)frame[10]^=2;if(eapol_mode==4)frame[1]|=0x40;if(eapol_mode==5)frame[22]|=1;
        if(eapol_mode==6){frame[0]=0x88;frame[24]|=0x80;} // malformed/A-MSDU cannot expose EAPOL.
        if(eapol_mode==7)p[3]=94;
        std::vector<uint8_t> mpdu(frame.size()+8);nv::store16(mpdu.data(),frame.size());memcpy(mpdu.data()+4,frame.data(),frame.size());put(mpdu,frame.size()+4,eapol_mode==8?0:3);packet(0xc1,0,0x80,0,mpdu);
    }
    void received(const uint8_t* outgoing,unsigned type){
        if(type==0xc0||no_auth)return;
        std::vector<uint8_t> phy(68);nv::store16(phy.data()+20,primary<=14);nv::store16(phy.data()+22,primary);put(phy,28,45);packet(0xc0,0,0x80,0,phy);
        std::vector<uint8_t> frame(30);frame[0]=type==0xb0?0xb0:0x10;
        memcpy(frame.data()+4,outgoing+10,6);memcpy(frame.data()+10,outgoing+4,6);memcpy(frame.data()+16,outgoing+16,6);
        if(type==0xb0){nv::store16(frame.data()+26,2);nv::store16(frame.data()+28,decline_auth?37:reject_auth?13:0);}
        else{nv::store16(frame.data()+24,17);nv::store16(frame.data()+26,reject_assoc?17:0);nv::store16(frame.data()+28,0xc001);}
        if(type==0xb0&&auth_disconnect){
            frame.resize(26);frame[0]=0xa0;nv::store16(frame.data()+24,auth_disconnect);
        }
        if(wrong_peer)frame[10]^=2;
        std::vector<uint8_t> mpdu(frame.size()+8);nv::store16(mpdu.data(),frame.size());memcpy(mpdu.data()+4,frame.data(),frame.size());put(mpdu,frame.size()+4,3);packet(0xc1,0,0x80,0,mpdu);
        if(type==0&&eapol_mode)eapol(0x008a,outgoing);
        if(type==0&&network_mode&&network_mode!=2){
            std::vector<uint8_t> phy(68);put(phy,4,120000);nv::store16(phy.data()+20,primary<=14);nv::store16(phy.data()+22,primary);put(phy,28,45);packet(0xc0,0,0x80,0,phy);
            auto fresh=beacon();fresh[47]=primary;fresh[15]^=0x10;fresh[21]^=0x10;put(fresh,24,1000000);ie(fresh,5,{1,2,0,0});
            std::vector<uint8_t> mpdu(fresh.size()+8);nv::store16(mpdu.data(),fresh.size());memcpy(mpdu.data()+4,fresh.data(),fresh.size());put(mpdu,fresh.size()+4,3);packet(0xc1,0,0x80,0,mpdu);
        }
    }
    void write(unsigned at,uint32_t value){
        if(at==0x460&&(value&255)&&((value>>8)&255)==0){
            Io::write(at,value);uint8_t* bytes=memory.data();unsigned index=bytes[2];const uint8_t* tx=bytes+4;unsigned size=fw::le16(tx);
            assert(bytes[0]==0x1c&&bytes[3]==0&&((index+1)&255)==(value&255)&&size>=26&&size<=512);
            bool alternate=bytes[60]==8&&(bytes[61]&0x40)&&(encrypted_count&1)&&
                           (network_mode==9||network_mode==10);
            unsigned expected_rate=(primary>14?13u:10u|512u)|((alternate||switched)?32768u:16384u);
            assert(fw::le32(tx+4)==(8|4096|8192)&&fw::le32(tx+12)==expected_rate&&tx[16]==0&&tx[17]==0);
            assert(fw::le32(tx+44)==physical+12&&tx[49]==60&&tx[50]==15);
            const uint8_t* descriptor=memory.data()+fw::tx_descriptors+index*128;assert(descriptor[3]==3);
            for(unsigned i=0;i<3;++i){uint64_t address=fw::le32(descriptor+4+i*6)|((uint64_t)(fw::le16(descriptor+8+i*6)&15)<<32);
                unsigned length=fw::le16(descriptor+8+i*6)>>4;assert(address==physical+(i==0?0:i==1?16:128));assert(length==(i==0?16:i==1?68:size-24));}
            uint8_t outgoing[512]{};memcpy(outgoing,bytes+60,24);memcpy(outgoing+24,bytes+128,size-24);unsigned type=outgoing[0];
            if(type==8&&(outgoing[1]&0x40)){
                assert(network_mode&&outgoing[1]==0x41&&size==48);++encrypted_count;unsigned before=produced;
                std::vector<uint8_t> response(44);response[0]=1;unsigned status=network_mode==9&&encrypted_count<=3?0x82:network_mode==10?0x83:network_mode==11?0x84:1;
                nv::store16(response.data()+36,status);packet(0x1c,0,0,index,response);
                if(status!=1)return;
                if(disconnect_type){
                    std::vector<uint8_t> msg(34);nv::store16(msg.data(),26);
                    auto* f=msg.data()+4;f[0]=disconnect_type;
                    memcpy(f+4,outgoing+10,6);memcpy(f+10,outgoing+4,6);memcpy(f+16,outgoing+4,6);
                    nv::store16(f+24,0x123);put(msg,30,3);packet(0xc1,0,0x80,0,msg);return;
                }
                std::vector<uint8_t> incoming(56);nv::store16(incoming.data(),48);memcpy(incoming.data()+4,outgoing,48);incoming[5]=0x42;
                memcpy(incoming.data()+8,outgoing+10,6);memcpy(incoming.data()+14,outgoing+4,6);put(incoming,52,3);packet(0xc1,0,0x80,0,incoming);
                if(completion_delay){
                    nv::store16(memory.data()+fw::rx_status,before);release_at=clock+completion_delay;
                }
                return;
            }
            if(type==8){assert(eapol_mode&&outgoing[1]==1&&outgoing[30]==0x88&&outgoing[31]==0x8e);
                unsigned info=net::wifi::eapol_word(outgoing+37);assert(info==(data_count?0x030a:0x010a));++data_count;
                std::vector<uint8_t> response(44);response[0]=1;nv::store16(response.data()+36,1);packet(0x1c,0,0,index,response);
                if(m2_disconnect){
                    if(m2_disconnect==3)eapol(0x13ca,outgoing);
                    if(m2_disconnect==2)eapol(0x13cb,outgoing); // unsupported key info
                    std::vector<uint8_t> msg(34);nv::store16(msg.data(),26);
                    auto* f=msg.data()+4;f[0]=0xa0;
                    memcpy(f+4,outgoing+10,6);memcpy(f+10,outgoing+4,6);memcpy(f+16,outgoing+4,6);
                    nv::store16(f+24,1);put(msg,30,3);packet(0xc1,0,0x80,0,msg);return;
                }
                if(data_count==1)eapol(0x13ca,outgoing);return;}
            if(type==0xb0&&!switched&&(bad_tx||lose_first_auth)){
                std::vector<uint8_t> response(44);response[0]=1;
                nv::store16(response.data()+36,bad_tx?0x82:0x83);
                packet(0x1c,0,0,index,response);switched=true;return;
            }
            if(type==0xb0){
                ++auth_requests;assert(auth_requests<=2);
                if(auth_requests==2){assert(management_count==1);--management_count;}
            }
            assert(type==(management_count==0?0xb0:management_count==1?0:0xc0));++management_count;
            assert(outgoing[4]==2&&outgoing[9]==0x45&&outgoing[10]==2&&outgoing[15]==0x55);
            if(type==0xb0)assert(size==30&&fw::le16(outgoing+24)==0&&fw::le16(outgoing+26)==1);
            if(type==0){assert(outgoing[28]==0&&outgoing[29]==7&&!memcmp(outgoing+30,"TestNet",7));assert(outgoing[size-22]==48&&outgoing[size-21]==20);}
            if(type==0xc0)assert(size==26&&fw::le16(outgoing+24)==3);
            std::vector<uint8_t> response(malformed_tx?40:44);response[0]=1;nv::store16(response.data()+36,bad_tx?0x82:1);
            if(type==0xb0&&auth_requests==1&&(drop_first_reply||no_auth)){
                nv::store16(response.data()+36,0x0201);
                packet(0x1c,0,0,index,response);return;
            }
            if(early_reply)received(outgoing,type);
            packet(0x1c,0,wrong_tx_queue?1:0,index,response);
            if(!early_reply)received(outgoing,type);
            return;
        }
        const uint8_t* bytes=memory.data()+nv::command_buffer;unsigned code=bytes[0];const uint8_t* p=bytes+4;
        bool own=code==0xd1||code==0x28||code==0x2b||code==0x29||code==0x2c||(code==8&&fw::le32(p+4)==2)||(code==0x1d&&p[3]==0)||(code==0x18&&p[16]==0);
        if(at!=0x460||!(value&255)||!own){ScanIo::write(at,value);return;}
        Io::write(at,value);assert(((value>>8)&255)==9);unsigned index=bytes[2];++extra_commands;
        const uint8_t* d=memory.data()+fw::tx_descriptors+9*fw::tx_ring_bytes+index*128;unsigned length=(fw::le16(d+8)>>4)-4;
        std::vector<uint8_t> response;
        if(code==0xd1){assert(length==92&&fw::le32(p)==3&&fw::le32(p+4)==4096&&fw::le32(p+8)==8192);}
        else if(code==0x28){assert(length==148&&fw::le32(p+8)==5&&p[24]==2&&p[29]==0x45&&fw::le32(p+116)==100&&fw::le32(p+124)==200);
            if(fw::le32(p+4)==2){assert(network_mode&&fw::le32(p+52)==94&&fw::le32(p+100)==1&&fw::le32(p+104)==222400&&fw::le32(p+108)==1102400&&fw::le32(p+136)==1);if(network_mode==4){registers[2]|=1u<<25;return;}}
            else assert(fw::le32(p+4)==1&&fw::le32(p+52)==(eapol_mode?95u:94u));
            if(firmware_mac_error){registers[2]|=1u<<25;return;}}
        else if(code==8){assert(length==36&&fw::le32(p+4)==2&&p[16]==(primary<=14)&&p[17]==primary);}
        else if(code==0x2b){assert(length==24&&fw::le32(p+4)==1&&fw::le32(p+8)==0&&fw::le32(p+12)==0xffffffff&&fw::le32(p+20)==0);response=words({0});}
        else if(code==0x1d){assert(length==12&&p[1]==0&&p[3]==0&&p[4]==1&&p[6]==0&&p[7]==64);}
        else if(code==0x18){assert(length==48&&p[8]==2&&p[13]==0x45&&p[16]==0&&p[35]==0&&fw::le32(p+40)==1);response=words({1});}
        else if(code==0x2c){assert(network_mode&&length==64&&fw::le32(p)==0&&fw::le32(p+4)==128);
            for(unsigned i=1;i<4;++i)assert(fw::le32(p+i*16)==0xffffffff&&!fw::le32(p+i*16+4));
            if(network_mode==3){packet(code,0x40,9,index,{});return;}}
        else if(code==0x29&&fw::le32(p+4)==3){assert(network_mode&&length==36&&fw::le32(p+8)==42&&!fw::le32(p+28));if(network_mode==6)return;}
        else if(code==0x29){assert(length==36&&fw::le32(p+4)==1&&fw::le32(p+28)==5000&&fw::le16(p+34)==0x803);response=words({1,0,42,0});
            if(event_error==2)response.resize(12);
            if(event_error==3)put(response,0,2);
            if(event_error==4)put(response,4,1);
            if(event_error==5)put(response,12,1);
            if(zero_event_status)put(response,0,0);
            if(early_event)time_event();}
        packet(code,code==0x29&&event_error==1?0x40:0,9,index,response);if(code==0x29&&!early_event&&fw::le32(p+4)==1)time_event();
    }
};
struct Choose {AssociationIo* io;unsigned mode;bool stopped=false;net::wifi::Session session;net::wifi::DataPipe pipe;};
static int receive_eapol(void* context,const uint8_t* p,unsigned length){return ((Choose*)context)->session.push_rx(p,length);}
static int receive_air(void* context,const uint8_t* p,unsigned length){return ((Choose*)context)->pipe.incoming_air(p,length);}
static bool exchange_eapol(void* context,as::Trial<Pci,AssociationIo>& trial){
    auto& session=((Choose*)context)->session;session.state=NET_WIFI_SESSION_RUNNING;
    for(unsigned stage=0;stage<2;++stage){
        for(unsigned i=0;!session.count&&i<100;++i)if(!trial.transport->listen(1000))return false;
        if(!session.count)return trial.error(fw::association_timeout);
        NetworkWifiEapol packet{};packet.version=1;packet.generation=9;assert(session.pop_rx(7,packet)==1);
        assert(net::wifi::eapol_word(packet.data+5)==(stage?0x13ca:0x008a));
        packet={};packet.version=1;packet.generation=9;packet.length=stage?99:121;packet.data[0]=2;packet.data[1]=3;packet.data[3]=packet.length-4;packet.data[4]=2;
        packet.data[5]=stage?3:1;packet.data[6]=10;
        if(!stage){const uint8_t rsn[22]={48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};memcpy(packet.data+99,rsn,22);packet.data[98]=22;}
        assert(session.push_tx(7,packet)==0);trial.management(8);trial.frame[1]=1;
        const uint8_t snap[8]={0xaa,0xaa,3,0,0,0,0x88,0x8e};memcpy(trial.frame+24,snap,8);memcpy(trial.frame+32,packet.data,packet.length);trial.frame_bytes=32+packet.length;
        net::wifi::private_clear(&session.tx,sizeof(session.tx));if(!trial.transmit())return false;++session.acked;
    }
    assert(session.done(7)==0);auto& choice=*(Choose*)context;
    if(choice.io->network_mode){
        if(choice.io->network_mode==5)choice.io->blocked=true;
        if(choice.io->network_mode==8)choice.io->delay_us(500001);
        if(!trial.promote_mac())return false;
        choice.pipe.begin(7,9,trial.runtime->address,trial.target.bssid);choice.pipe.ready=true;
        trial.management(8);trial.frame[1]=0x41;trial.frame[24]=1;trial.frame[27]=0x20;trial.frame_bytes=48;
        if(choice.io->network_mode>=9){
            for(unsigned i=0;i<4;++i){
                trial.frame[24]=i+1;
                if(!trial.transmit(true))return false;
                if(!trial.consecutive_losses)break;
            }
        }else if(!trial.transmit())return false;
        auto start=choice.io->clock;
        for(unsigned i=0;i<100;++i)if(!trial.transport->poll_notifications())return false;
        assert(choice.io->clock==start); // Packet delivery and idle polls must never busy-wait.
        assert(choice.pipe.air_in.count==1);
    }return true;
}
static int select(void* context){auto& choice=*(Choose*)context;
    if(choice.mode==1)return -1;if(choice.mode==2)return 32;if(choice.mode==3)return -2;
    if(choice.mode==4)choice.io->blocked=true;return 0;
}
int main(int argc,char** argv){
    assert(argc==2);std::ifstream file(argv[1],std::ios::binary);std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)),{});
    fw::Image init{},op{};rt::Metadata metadata{};assert(fw::parse(data.data(),data.size(),init)==fw::valid&&rt::parse(data.data(),data.size(),op,metadata));
    assert(metadata.quota_version==2);
    fw::scan::CountryMismatch mismatch{};
    for(unsigned mode=0;mode<63;++mode){Pci pci;unsigned size=rt::allocation_bytes(init,op);std::vector<uint8_t> memory(size);AssociationIo io(pci,init,op,memory,0x20000000);
        io.lose_first_auth=mode==0;
        io.drop_first_reply=mode==21;
        if(mode==8||mode==21)io.primary=10;
        if(mode==5)io.bad_tx=true;if(mode==6)io.wrong_tx_queue=true;if(mode==7)io.malformed_tx=true;
        if(mode==8)io.no_auth=true;if(mode==9)io.reject_auth=true;if(mode==10)io.reject_assoc=true;
        if(mode==11)io.wrong_peer=true;if(mode==12)io.firmware_mac_error=true;if(mode==13)io.early_reply=true;if(mode==14)io.early_event=true;
        if(mode>=15&&mode<20)io.event_error=mode-14;
        if(mode>=20)io.zero_event_status=true;
        if(mode==21||mode==23)io.early_event=true;
        if(mode==22||mode==23)io.event_start_failed=true;
        if(mode==24)io.omit_event=true;
        if(mode>=25){io.eapol_mode=mode<33?mode-24:1;io.early_reply=true;}
        if(mode>=33)io.network_mode=mode-32;
        if(mode>=60){
            io.primary=10;io.m2_disconnect=mode-59;io.network_mode=1;
        }else if(mode>=58){
            io.primary=40;io.auth_disconnect=mode==58?8:1;io.network_mode=1;
            nv::store16(io.sections[3].data()+2*rt::channel_index(io.primary),0x181);
        }
        else if(mode==57){io.decline_auth=true;io.network_mode=1;}
        else if(mode>=55){io.network_mode=1;io.foreign_replies=mode==55?4:3;}
        else if(mode>=53){io.network_mode=12;io.completion_delay=mode==53?1250000:4000000;}
        else if(mode>=51){io.network_mode=1;io.disconnect_type=mode==51?0xc0:0xa0;}
        else if(mode>=44){
            io.primary=mode==44?149:mode==48?100:mode==46?36:40;io.network_mode=1;
            io.omit_beacon=mode==47;
            io.wrong_beacon=mode==49;
            if(mode==50)io.country_update=false;
            nv::store16(io.sections[3].data()+2*rt::channel_index(io.primary),0x181);
        }
        auto selected=device();char country[2]={'C','A'};net::wifi::ScanCache cache;cache.begin(7);as::Trial<Pci,AssociationIo> trial(cache.table);Choose choice{&io,mode};trial.context=&choice;trial.selection=select;
        if(mode==13||mode==14||mode==45){
            io.focused_first=trial.scanner.focused=true;
            trial.scanner.prioritize(255);trial.scanner.prioritize(io.primary);trial.scanner.prioritize(io.primary);
        }
        if(mode==14||mode==45){
            io.country_update=false;io.delayed_country=mode==14;io.second_country=mode==45;
        }
        if(mode==13||mode==45)trial.scanner.wanted=[](const net::wifi::Bss&){return true;};
        if(mode==14)trial.scanner.wanted=[](const net::wifi::Bss&){return false;};
        if(mode>=25){choice.session.begin(7,9);trial.after_association=exchange_eapol;trial.eapol_received=receive_eapol;}
        if(mode>=33)trial.air_received=receive_air;auto selected_metadata=metadata;if(mode==39)selected_metadata.quota_version=1;
        rt::Checkpoint<Pci,AssociationIo> checkpoint(pci,io,selected,init,op,selected_metadata,memory.data(),0x20000000,size,country);
        checkpoint.continuation_context=&trial;checkpoint.continuation=as::Trial<Pci,AssociationIo>::continue_trial;
        auto result=checkpoint.run();cache.finish(result.stage==fw::passed&&result.dma_disabled);
        if(mode==0||mode==13||mode==14||mode==20||mode==21||mode==25||mode==26||mode==33||mode==41||mode==44||mode==45||mode==46||mode==53||mode==56){
            if(result.stage!=fw::passed)fprintf(stderr,"association model %u failed: error %u stage %u phase %u\n",mode,result.error,result.last_stage,trial.summary.phase);
            assert(trial.summary.tx_packets==(mode==21?4u:3u));
            assert(result.stage==fw::passed&&trial.summary.authenticated&&trial.summary.associated&&trial.summary.aid==1&&trial.summary.event_ready&&trial.scanner.summary.finished&&trial.scanner.summary.passes==(mode==13?1u:mode==45?2u:3u));
        }else{assert(result.stage==fw::failed&&result.error&&!cache.table.count);}
        if(mode==13||mode==14)assert(trial.scanner.summary.first_channels==1&&io.scans==(mode==13?1u:3u));
        if(mode==14||mode==45)assert(trial.scanner.summary.second_channels==12);
        if(mode==1)assert(result.error==fw::association_cancelled&&!io.management_count);
        if(mode==2)assert(result.error==fw::association_target&&!io.management_count);
        if(mode==3||mode==6||mode==8||mode==11)assert(result.error==fw::association_timeout);
        assert(trial.summary.retry_auth_disconnect(result)==(mode==58));
        assert(trial.summary.retry_auth_timeout(result)==(mode==8||mode==11));
        if(mode==8||mode==11||mode==21){
            assert(io.auth_requests==2&&trial.summary.auth_reply_retry);
            auto unsafe=result;unsafe.dma_disabled=false;assert(!trial.summary.retry_auth_timeout(unsafe));
        }else assert(!trial.summary.auth_reply_retry);
        const auto& trace=trial.summary.join;
        assert(trace.lost_after_m2()==(mode>=60));
        if(mode>=60){
            assert(result.error==fw::peer_disassociated&&result.last_stage==fw::association_wait);
            assert(trial.summary.channel==10&&trial.summary.disconnect_reason==1&&result.dma_disabled);
            assert(trace.m1_count==1&&trace.m2_count==1&&!trace.m3_count&&trace.m2_status==1);
            assert(trace.m1_signal==-45&&trace.disconnect_signal==-45&&trace.rejected==(mode==61));
            assert(trace.other_source==(mode==62));
            // Channel 10 drops after M2, then the channel 40 retry is
            // rejected before WPA2. Preserve both phases across retries.
            as::FailureHistory history{};
            auto live=trial.summary;
            live.link.capture(-65,1000000,6100000,2);
            history.record(result,live,3,2,2);
            history.begin(true);history.record(result,trial.summary,4,1,1);
            assert(history.first.link.active&&history.first.link.signal==-65&&
                   history.first.link.beacon_age_ms==5100&&history.first.link.tx_losses==2);
            assert(!history.latest.link.active);
            history={};
            history.record(result,trial.summary,5,1,1);
            assert(!history.multiple());
            history.begin(true);
            fw::BootResult decline{};decline.error=fw::auth_declined;decline.last_stage=fw::association_auth;
            as::Summary second{};second.channel=40;
            history.record(decline,second,6,0,0);
            assert(history.multiple()&&history.first.attempt==5&&history.first.channel==10);
            assert(history.first.join.lost_after_m2()&&history.first.reason==1&&history.first.tx==1);
            assert(history.latest.attempt==6&&history.latest.channel==40&&!history.latest.join.m1_count);
            history.begin(true);history.record(decline,second,7,0,0);
            assert(history.first.attempt==5&&history.latest.count==3);
            history.begin(false);assert(!history.multiple()&&history.latest.attempt==7);
            history.record(decline,second,8,0,0);
            assert(!history.multiple()&&history.first.attempt==8&&!history.first.join.lost_after_m2());
            assert(trace.associated<=trace.m1&&trace.m1<=trace.m2&&trace.m2<=trace.disconnect);
        }else if(mode>=58){
            assert(result.error==fw::peer_disassociated&&result.last_stage==fw::association_auth);
            assert(trial.summary.channel==40&&!trial.summary.associated&&result.dma_disabled);
            auto unsafe=result;unsafe.dma_disabled=false;
            assert(!trial.summary.retry_auth_disconnect(unsafe));
        }else if(mode==57){
            assert(result.error==fw::auth_declined&&trial.summary.auth_status==37);
            assert(!trial.summary.authenticated&&!trial.summary.associated&&io.management_count==1);
        }else if(mode>=55){
            assert(!io.foreign_replies&&!io.expect_domain_query&&trial.scanner.summary.passes==3);
            const auto& scan=trial.scanner.summary;
            assert(scan.domains[0]==0x3030&&scan.domains[1]==0x434e&&scan.domains[2]==0x434e&&scan.domains[3]==0x434e);
            assert(scan.domain_matches==(mode==55?0u:scan.country_match));
            mismatch.observe(mode,scan,checkpoint.summary);
            assert(mismatch.count==1&&mismatch.attempt==55&&mismatch.final_domain==0x434e&&
                   mismatch.domains[0]==0x3030&&mismatch.domains[3]==0x434e&&!mismatch.matches);
            if(mode==55)assert(result.error==fw::country_mismatch&&!io.management_count&&!trial.summary.candidates);
            else assert(checkpoint.summary.firmware_country==0x4341&&trial.summary.associated);
        }else if(mode>=53){
            assert(io.encrypted_count==1&&trial.summary.associated&&result.dma_disabled);
            if(mode==53)assert(trial.summary.late_completions==1);
            else assert(result.error==fw::live_tx_timeout&&!trial.summary.late_completions);
        }else if(mode>=51){
            assert(result.error==(mode==51?fw::peer_deauthenticated:fw::peer_disassociated));
            assert(trial.summary.associated&&trial.summary.disconnect_reason==0x123&&trial.summary.tx_status==1);
        }else if(mode>=44){
            const auto& survey=trial.scanner.summary;
            assert(survey.seen5==1&&survey.allowed5+survey.dfs5+survey.map5==1&&survey.uniform5==1);
            assert(survey.dfs5==(mode==48)&&survey.map5==(mode==50));
            assert(!survey.hidden5&&!survey.security5&&!survey.timing5&&!survey.rates5);
            assert(trial.scanner.summary.indoor_only==(mode==45||mode==46||mode==47||mode==49?1u:0u));
            assert(trial.scanner.summary.indoor_ca_hint==(mode==46?1u:0u));
        }
        if(mode==50||mode==48)assert(!io.management_count&&result.error==fw::association_target);
        if(mode==47||mode==49)assert(!io.management_count&&result.error==fw::association_timeout);
        if(mode==4)assert(result.error==fw::radio_blocked&&!io.management_count);
        assert(trial.summary.auth_antenna_retry==(mode==0||mode==5));
        if(mode==5)assert(result.error==fw::association_transmit);
        if(mode==7)assert(result.error==fw::bad_notification);
        if(mode==9||mode==10)assert(result.error==fw::association_rejected);
        if(mode==12)assert(result.error==fw::firmware_fault&&!io.management_count);
        if(mode>=15&&mode<20){const auto& report=trial.summary;
            assert(result.error==fw::command_rejected&&!io.management_count&&!report.authenticated&&!report.associated&&report.event_reply_error==io.event_error);
            assert(report.event_reply_bytes==(io.event_error==1?0u:io.event_error==2?12u:16u));
            assert(report.event_reply_flags==(io.event_error==1?0x40u:0u));
            if(io.event_error>=3)assert(report.event_reply_status==(io.event_error==3?2u:1u));
            if(io.event_error==4)assert(report.event_reply_type==1);
            if(io.event_error==5)assert(report.event_reply_mac==1);
        }
        if(mode==20||mode==21)assert(!trial.summary.event_reply_status&&!trial.summary.event_reply_error);
        if(mode==22||mode==23)assert(result.error==fw::command_rejected&&trial.summary.event_reply_error==6&&!io.management_count);
        if(mode==24)assert(result.error==fw::association_timeout&&!trial.summary.event_ready&&!io.management_count);
        if(mode==25||mode==26){
            assert(trace.m1_count==1&&trace.m2_count==1&&trace.m3_count==1&&!trace.rejected&&!trace.other_source);
        }
        if(mode==25||mode==26)assert(choice.session.confirmed&&choice.session.acked==2&&io.data_count==2);
        if(mode>=27&&mode<33)assert(result.error==fw::association_timeout&&!choice.session.confirmed&&!io.data_count);
        if(mode==33)assert(trial.summary.associated_mac&&trial.summary.quota_ready&&trial.summary.event_released&&io.encrypted_count==1);
        if(mode==34)assert(result.error==fw::association_timeout&&!trial.summary.associated_mac);
        if(mode==35)assert(result.error==fw::command_rejected&&trial.summary.associated_mac&&!trial.summary.quota_ready);
        if(mode==36)assert(result.error==fw::firmware_fault&&!trial.summary.associated_mac);
        if(mode==37)assert(result.error==fw::radio_blocked);
        if(mode==38)assert(result.error==fw::command_timeout&&trial.summary.quota_ready&&!trial.summary.event_released);
        if(mode==39)assert(result.error==fw::runtime_metadata&&!trial.summary.associated_mac);
        if(mode==41)assert(trial.summary.data_losses==3&&!trial.consecutive_losses&&io.encrypted_count==4);
        if(mode==42||mode==43)assert(result.error==fw::association_transmit&&trial.summary.tx_kind==as::data_tx&&
            io.encrypted_count==(mode==42?4u:1u)&&trial.summary.tx_status==(mode==42?0x83u:0x84u));
        if(mode==40)assert(result.error==fw::association_timeout&&!trial.summary.associated_mac);
        assert(result.dma_disabled);for(auto byte:memory)assert(!byte);
    }
    puts("PASS: permitted WPA2 target selection, MAC/PHY/binding and protected time event, status/length/type/context/header rejection diagnostics, correlated three-segment management TX, auth/association/deauth, early notifications, peer/status/radio/timeout failures and DMA cleanup");
}
