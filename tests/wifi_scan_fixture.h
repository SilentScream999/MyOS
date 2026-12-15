#pragma once
#include <cassert>
#include <cstring>
#include <cstdio>
#include <vector>
#include "src/net/wifi_scan.h"
using namespace net::wifi;
static void ie(std::vector<uint8_t>& frame,unsigned kind,const std::vector<uint8_t>& data){assert(data.size()<256);frame.push_back(kind);frame.push_back(data.size());frame.insert(frame.end(),data.begin(),data.end());}
static std::vector<uint8_t> rsn_data(){return {1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};}
static std::vector<uint8_t> beacon(bool encrypted=true){
    std::vector<uint8_t> frame(36);frame[0]=0x80;frame[32]=100;frame[34]=encrypted?17:1;
    // Synthetic locally administered BSSID/transmitter, never a physical AP.
    uint8_t address[6]={2,0x11,0x22,0x33,0x44,0x55};memcpy(frame.data()+10,address,6);memcpy(frame.data()+16,address,6);
    ie(frame,0,{'T','e','s','t','N','e','t'});ie(frame,3,{6});if(encrypted)ie(frame,48,rsn_data());return frame;
}
