#pragma once
#include "iwl8265_runtime_fixture.h"
#include "wifi_scan_fixture.h"
#include "src/net/iwl8265_scan.h"
#include "src/net/wifi_scan_cache.h"
namespace sc=fw::scan;
struct ScanIo:RuntimeIo {
    bool scan_sent=false,no_scan_complete=false,bad_crc=false,bad_completion=false,wrong_uid=false,legacy=false,wrong_group=false;
    bool rejected_station=false,malformed_mpdu=false,early_completion=false,country_update=false,radio_off=false,fail_stop=false,station_fault=false;
    unsigned foreign_replies=0;bool expect_domain_query=false;
    bool focused_first=false,second_country=false;
    unsigned scans=0,configs=0,contexts=0;bool phy_ready=false,legacy_station=false;
    bool delayed_country=false,stale_completion=false,later_radio=false;
    unsigned primary=6;bool association_beacon=false;
    ScanIo(Pci& pci,const fw::Image& init,const fw::Image& operational,std::vector<uint8_t>& bytes,uint64_t address):
        RuntimeIo(pci,init,operational,bytes,address){world=true;}
    void observations(){
        if(radio_off||(later_radio&&scans==2))blocked=true;
        if((delayed_country&&scans==3)||(second_country&&scans==2))country_update=true;
        std::vector<uint8_t> phy(68);nv::store16(phy.data()+20,primary<=14);nv::store16(phy.data()+22,primary);put(phy,28,45);
        packet(0xc0,0,0x80,0,phy);
        auto frame=beacon();frame[47]=primary;if(primary!=40)ie(frame,7,{'C','A','I',1,11,20});
        if(association_beacon){frame[15]^=0x10;frame[21]^=0x10;if(primary>14)ie(frame,1,{0x8c,18,0x98,36,0xb0,72,96,108});
            else{ie(frame,1,{0x82,0x84,0x8b,0x96,12,18,24,36});ie(frame,50,{48,72,96,108});}ie(frame,5,{0,2,0,0});}
        std::vector<uint8_t> mpdu(frame.size()+8);nv::store16(mpdu.data(),frame.size());
        memcpy(mpdu.data()+4,frame.data(),frame.size());put(mpdu,4+frame.size(),bad_crc?0:3);
        if(malformed_mpdu)nv::store16(mpdu.data(),65535);
        packet(0xc1,0,0x80,0,mpdu);
        if(country_update){std::vector<uint8_t> hint(4);nv::store16(hint.data(),foreign_replies?0x434e:0x4341);hint[2]=5;packet(0xc9,0,0x80,0,hint);}
        unsigned uid=fw::le32(memory.data()+nv::command_buffer+8+4);
        if(stale_completion&&scans>1){std::vector<uint8_t> old(16);put(old,0,uid-256);old[6]=1;packet(0x0f,1,0x80,0,old);}
        if(!no_scan_complete){std::vector<uint8_t> complete(16);put(complete,0,wrong_uid?1:uid);complete[6]=bad_completion?2:1;packet(0x0f,1,0x80,0,complete);}
    }
    void write(unsigned at,uint32_t value){
        const uint8_t* bytes=memory.data()+nv::command_buffer;unsigned code=bytes[0],group=bytes[1];
        bool scan_command=code==0x1d||code==0x18||code==8||code==0x77||code==0x0c||code==0x0d||(code==0xc8&&scan_sent);
        if(at!=0x460||!(value&255)||!scan_command){RuntimeIo::write(at,value);return;}
        Io::write(at,value);assert(regular&&scheduler_ready&&((value>>8)&255)==9);++extra_commands;
        unsigned index=bytes[2],header=group?8:4;const uint8_t* p=bytes+header;
        const uint8_t* descriptor=memory.data()+fw::tx_descriptors+9*fw::tx_ring_bytes+index*128;
        unsigned length=(fw::le16(descriptor+8)>>4)-header;
        std::vector<uint8_t> response;
        if(code==0x1d){assert(!group&&length==12&&p[1]==1&&p[3]==15&&p[4]==1&&p[6]==5&&p[7]==64);}
        else if(code==0x18){
            assert(!group&&length==(legacy_station?44u:48u)&&fw::le16(p+2)==65535&&fw::le32(p+4)==4&&p[16]==1&&fw::le32(p+40)==(1u<<15));
            assert(p[35]==(legacy_station?0:4));
            if(!legacy_station)assert(!fw::le32(p+44));
            if(station_fault){registers[8/4]|=1u<<25;return;}
            response=words({rejected_station?2u:1u});
        }else if(code==8){assert(!group&&length==36&&fw::le32(p)==contexts++&&fw::le32(p+4)==1&&p[16]==1&&p[17]==1);}
        else if(code==0x77){assert(!group&&length==4&&!fw::le32(p));}
        else if(code==0x0c){
            assert(group==1&&length==88);++configs;unsigned flags=fw::le32(p);
            assert(!(flags&8)&&((flags>>26)&63)==36&&p[24]==0&&p[25]==110&&p[34]==1&&p[35]==0);
            for(unsigned i=0;i<36;++i)assert(rt::host_channel(p[36+i]));
            for(unsigned i=36;i<52;++i)assert(!p[36+i]);
        }else if(code==0x0d){
            assert(group==1&&length==1684&&configs==scans+1&&contexts==3);++scans;scan_sent=true;
            assert(fw::le32(p+4)==(scans-1)*256&&fw::le16(p+12)==44&&p[16]==0&&p[17]==110&&p[44]==0&&p[45]==(focused_first&&scans==1?1:focused_first&&scans==2?12:36));
            if(focused_first&&scans==1)assert(p[52]==primary);
            for(unsigned i=0;i<52;++i){assert(!fw::le32(p+48+i*8));if(i<p[45])assert(rt::host_channel(p[48+i*8+4])&&p[48+i*8+5]==1);else assert(!fw::le32(p+52+i*8));}
            unsigned tail=48+52*8;assert(p[tail+2]==1&&fw::le16(p+tail)==0);
            for(unsigned i=tail+540;i<length;++i)assert(p[i]==0); // no directed SSIDs.
        }else if(code==0xc8){
            if(expect_domain_query)assert(!group&&length==28&&fw::le16(p)==0x5a5a&&p[2]==0x10);
            else assert(!group&&length==28&&fw::le16(p)==(country_update?(foreign_replies?0x434e:0x4341):0x5a5a)&&p[2]==(country_update?5:0x10));
            response.resize(220);put(response,0,1);nv::store16(response.data()+4,country_update?(foreign_replies?0x434e:0x4341):0x3030);put(response,12,51);
            expect_domain_query=scans==3&&foreign_replies&&!expect_domain_query;
            if(foreign_replies)--foreign_replies;
            for(unsigned i=0;i<51;++i)put(response,16+i*4,association_beacon?(i<11?0x109:i>=42?0x101:0x121):9);
            if(fail_stop)pci.reject_stop=true;
        }else assert(false);
        if(code==0x0d&&early_completion)observations();
        packet(code,wrong_group&&code==0x0c?2:legacy&&group==1?0:group,9,index,response);
        if(code==0x0d&&!early_completion)observations();
    }
};
