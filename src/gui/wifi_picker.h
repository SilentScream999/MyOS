#pragma once
#include "../../user/wifi_networks.h"
#include "caret_blink.h"

// The popup owns a single discovery epoch. Only the scan task and the
// dedicated service may access the underlying private scan cache.
static bool (*wm_has_profile)(const uint8_t*,unsigned,unsigned*)=nullptr;
struct WifiPicker {
    NetworkWifiScanEntry entries[32]{};
    WifiNetworkGroup groups[32]{};
    unsigned owner=0,epoch=0,count=0,first=0,length=0;
    int selected=-1;
    bool submit=false,expired=false,remembered=false,replacing=false;
    bool using_saved()const{return remembered&&!replacing;}
    bool startup=false;
    unsigned policy=0;
    bool declined=false,awaiting=false,refreshing=false,caret_visible=false;
    bool scan_pending=false,linked=false,retried=false,preview=false;
    uint64_t hidden_at=0;
    CaretBlink<uint64_t> caret;
    uint8_t secret[64]{};
    const char* note=nullptr;
    void erase(){
        for(auto& c:secret)*(volatile uint8_t*)&c=0;
        length=policy=0;submit=remembered=replacing=false;
    }
    void retry_scan(){
        // Keep a preview choice only until the new survey can match it by
        // exact SSID and security. No prior scan index is valid for joining.
        if(!preview||selected<0||(unsigned)selected>=count){erase();selected=-1;}
        owner=0;retried=true;scan_pending=true;
        note=submit?"Retrying network check...":"Retrying Wi-Fi scan...";
    }
    void reset(){
        erase();hidden_at=0;startup=scan_pending=linked=retried=preview=false;owner=epoch=count=first=0;selected=-1;expired=declined=awaiting=refreshing=caret_visible=false;note=nullptr;
        for(auto& row:entries)row={};
    }
    unsigned rows()const{return count>5?5:count;}
    unsigned extra()const{return rows()*32+(selected>=0?76+(policy?28:0):0);}
    void dismiss(uint64_t now){
        hidden_at=now;
        if(submit)return; // A submitted connection continues in the background.
        erase();selected=-1;caret_visible=false;
        if(linked)note=nullptr;
        else if(owner&&count)note=preview?"Checking available networks...":"Choose a network";
    }
    bool selectable(unsigned i)const{
        if(i>=count)return false;
        auto& entry=entries[wifi_display_index(&groups[i])];
        return preview?entry.security==NET_WIFI_SECURITY_WPA2_CCMP&&entry.ssid_length:
                       groups[i].connection_candidate!=UINT32_MAX;
    }
    int match(const NetworkWifiScanEntry& wanted)const{
        for(unsigned i=0;i<count;++i){
            if(groups[i].connection_candidate==UINT32_MAX)continue;
            auto& row=entries[groups[i].connection_candidate];
            if(row.security!=wanted.security||row.ssid_length!=wanted.ssid_length)continue;
            unsigned n=0;
            while(n<row.ssid_length&&row.ssid[n]==wanted.ssid[n])++n;
            if(n==row.ssid_length)return i;
        }
        return -1;
    }
    void choose(unsigned i,uint64_t now){
        if(linked&&!i){erase();selected=-1;note=nullptr;return;}
        if((!linked&&!owner&&!scan_pending)||!selectable(i)||expired||awaiting||refreshing||submit)return;
        erase();caret.reset(now);caret_visible=true;selected=i;
        const auto& entry=entries[wifi_display_index(&groups[i])];
        remembered=wm_has_profile&&wm_has_profile(entry.ssid,entry.ssid_length,&policy);
        if(remembered){
            caret_visible=false;
            note=wifi_indoor_only(entry.channel)?"Indoor only. Saved network":"Saved network. Press Connect";
            return;
        }
        note=wifi_indoor_only(entry.channel)?
            "Indoor use only. Enter WPA2 password":"Enter WPA2 password";
    }
    void change_password(uint64_t now){
        if(!using_saved()||expired||submit)return;
        replacing=true;caret.reset(now);caret_visible=true;
        note="Enter the new WPA2 password";
    }
    int next_row(int row,int step,bool radio)const{
        int n=(int)count+2+(radio?1:0);
        return (row+n+step)%n;
    }
    // Password or saved profile, Connect, Cancel, optional auto-connect.
    // A pending submission belongs to the service until it completes.
    void form_key(int& focus,unsigned c,bool reverse,bool repeat,uint64_t now){
        if(selected<0||submit)return;
        int n=policy?4:3;
        if(focus<0||focus>=n)focus=0;
        if(c==9){focus=(focus+n+(reverse?-1:1))%n;return;}
        if(repeat&&(c==10||c==13||focus!=0))return;
        if(focus==0){
            if(c==' '&&using_saved())change_password(now);
            else input(c,now);
            return;
        }
        if(c!=10&&c!=13&&c!=' ')return;
        if(focus==1)input(13,now);
        else if(focus==2){focus=selected;erase();selected=-1;note="Choose a network";}
        else policy=policy==WIFI_AUTOMATIC?WIFI_MANUAL:WIFI_AUTOMATIC;
    }
    void input(unsigned c,uint64_t now){
        if(expired||submit)return;
        if(using_saved()&&c!=10&&c!=13)return;
        caret.reset(now);caret_visible=true;
        if(c==8||c==127){if(length)secret[--length]=0;}
        else if(c==10||c==13){
            if(length<8&&!using_saved())note="Enter at least 8 characters";
            else {submit=true;note=preview?"Checking network before connecting...":"Connecting...";}
        }else if(c>=32&&c<=126&&length<63)secret[length++]=c;
    }
};
static WifiPicker wm_picker;

static void (*wm_scan_cancel)(unsigned,unsigned)=nullptr;
static void wm_picker_close(){
    if(wm_picker.owner&&wm_scan_cancel)wm_scan_cancel(wm_picker.owner,wm_picker.epoch);
    wm_picker.reset();
}
