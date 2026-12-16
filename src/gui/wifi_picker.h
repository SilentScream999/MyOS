#pragma once
#include "../../user/wifi_networks.h"
#include "caret_blink.h"

// The popup owns a single discovery epoch. Only the scan task and the
// dedicated service may access the underlying private scan cache.
struct WifiPicker {
    NetworkWifiScanEntry entries[32]{};
    WifiNetworkGroup groups[32]{};
    unsigned owner=0,epoch=0,count=0,first=0,length=0;
    int selected=-1;
    bool submit=false,expired=false;
    bool awaiting=false,refreshing=false,caret_visible=false;
    CaretBlink<uint64_t> caret;
    uint8_t secret[64]{};
    const char* note=nullptr;
    void erase(){
        for(auto& c:secret)*(volatile uint8_t*)&c=0;
        length=0;submit=false;
    }
    void reset(){
        erase();owner=epoch=count=first=0;selected=-1;expired=awaiting=refreshing=caret_visible=false;note=nullptr;
        for(auto& row:entries)row={};
    }
    unsigned rows()const{return count>5?5:count;}
    unsigned extra()const{return rows()*32+(selected>=0?76:0);}
    void choose(unsigned i,uint64_t now){
        if(i>=count||groups[i].connection_candidate==UINT32_MAX||expired||awaiting||refreshing)return;
        erase();caret.reset(now);caret_visible=true;selected=i;
        note=wifi_indoor_only(entries[groups[i].connection_candidate].channel)?
            "Indoor use only. Enter WPA2 password":"Enter WPA2 password";
    }
    void input(unsigned c,uint64_t now){
        if(expired||submit)return;
        caret.reset(now);caret_visible=true;
        if(c==8||c==127){if(length)secret[--length]=0;}
        else if(c==10||c==13){
            if(length<8)note="Enter at least 8 characters";
            else {submit=true;note="Connecting...";}
        }else if(c>=32&&c<=126&&length<63)secret[length++]=c;
    }
};
static WifiPicker wm_picker;
static bool (*wm_scan_begin)(WifiPicker&)=nullptr;
static void (*wm_scan_cancel)(unsigned,unsigned)=nullptr;
static void wm_picker_close(){
    if(wm_picker.owner&&wm_scan_cancel)wm_scan_cancel(wm_picker.owner,wm_picker.epoch);
    wm_picker.reset();
}
