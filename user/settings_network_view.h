// Network page geometry shared by drawing, mouse handling and keyboard focus.
struct NetworkLayout {
    int x,w;NativeDialogRect summary,card;
    static NetworkLayout current(){auto l=SettingsLayout::current();int h=surface.h>=620?136:96;
        return {l.left,l.width,{l.left,146,l.width,h},{l.left,158+h,l.width,196}};}
    NativeDialogRect control(int id)const{
        if(id>=13&&id<=15)return {x+(id-13)*132,102,124,30};
        if(id==4)return {x+16,card.y+78,w-32,32};
        if(id>=0&&id<4){int field=(w-48)/2;return {x+16+(id%2)*(field+16),card.y+70+(id/2)*62,field,30};}
        if(id==5||id==6)return {x+w-238+(id-5)*118,card.y+10,110,30};
        if(id==7)return {x+w-148,card.y+card.h+12,148,34};
        if(id==8)return {x+w-256,card.y+card.h+12,96,34};
        if(id==9)return {x,card.y+card.h+12,128,34};
        return {x+16+(id-10)*128,card.y+124,116,32};
    }
};
static bool settings_network_enabled(int id){auto& n=network_settings;
    if(id>=13&&id<=15)return true;
    if(n.wifi.selected&&(id<4||id==5||id==6||id==7||id==9))return false;
    if(id>=0&&id<4)return n.available&&!n.automatic;
    if(id==4)return n.available&&!n.active;
    if(id==5||id==6||id==8)return n.available;
    if(id==7)return n.available&&!n.active&&(n.edited||!(n.profile.flags&NET_PROFILE_SAVED));
    if(id==9)return n.available&&!n.active&&!n.edited&&n.details.automatic&&n.info.available&&n.info.link;
    if(id==10||id==11)return n.available&&!n.active&&n.info.available&&n.info.link;
    return id==12&&n.active;
}
static void settings_network_action(int id){auto& n=network_settings;n.focus=id;
    if(id>=13&&id<=15){n.diagnostics=id==14;n.wireless=id==15;n.focus=-1;}
    else if(id==5||id==6)n.mode(id==5);
    else if(id==7)n.apply();
    else if(id==8){n.refresh();n.load_draft();}
    else if(id==9)n.renew();
    else if(id==10||id==11)n.start(id==10?NET_PING:NET_RESOLVE);
    else if(id==12)n.cancel_check();
    dirty=true;
}
static int settings_network_hit(int x,int y){auto l=NetworkLayout::current();auto& n=network_settings;
    if(n.wireless){for(int id=13;id<=15;++id)if(l.control(id).contains(x,y))return id;return -1;}
    const int profile_ids[]={13,14,15,0,1,2,3,5,6,7,8,9};const int check_ids[]={13,14,15,4,10,11,12};
    const int* ids=n.diagnostics?check_ids:profile_ids;unsigned count=n.diagnostics?7:12;
    for(unsigned i=0;i<count;++i)if(settings_network_enabled(ids[i])&&l.control(ids[i]).contains(x,y))return ids[i];return -1;
}
static void settings_network_button(const NetworkLayout& l,int id,const char* label,bool primary=false,bool selected=false){
    int hit=id==13?19:id==14?20:id+16;
    auto r=l.control(id);if(network_settings.focus==id)surface.rounded(r.x-2,r.y-2,r.w+4,r.h+4,7,0xffc6a7ef);
    settings_button(r,label,settings_network_enabled(id),primary,selected,hovered==hit);
}
static void settings_network_field(const NetworkLayout& l,int id,const char* label,const char* placeholder){auto& n=network_settings;auto r=l.control(id);bool enabled=settings_network_enabled(id);
    surface.text(r.x,r.y-21,label,enabled?muted:0xff8e839e,r.x+r.w,12);
    uint32_t edge=n.error_field==id?0xffed9b9b:n.focus==id?0xffbca0e0:0xff50465e;
    uint32_t fill=enabled?0xff1c1828:0xff292331;
    surface.rounded(r.x,r.y,r.w,r.h,5,edge);surface.rounded(r.x+1,r.y+1,r.w-2,r.h-2,4,fill);
    if(n.focus==id&&enabled)n.inputs[id].draw(surface,r.x+9,r.y+7,r.x+r.w-9,n.fields[id],n.replace[id],14,ink,fill);
    else surface.text(r.x+9,r.y+7,n.fields[id][0]?n.fields[id]:placeholder,n.fields[id][0]&&enabled?ink:0xff897e99,r.x+r.w-9,14);
}
static void settings_network_value(int x,int y,int right,const char* label,uint32_t ip){char line[64];native_copy(line,sizeof(line),label);
    unsigned at=native_length(line);if(ip)net::format_ip(ip,line+at);else native_copy(line+at,sizeof(line)-at,"Not assigned");surface.text(x,y,line,muted,right,12);}
static void settings_draw_network(){auto l=NetworkLayout::current();auto& n=network_settings;
    settings_network_button(l,13,"Ethernet",false,!n.diagnostics&&!n.wireless);settings_network_button(l,14,"Diagnostics",false,n.diagnostics);settings_network_button(l,15,"Wi-Fi",false,n.wireless);
    if(n.wireless){wifi_view::draw(surface,l.x,l.summary.y,l.w,n.wifi,n.details.dhcp_state);return;}
    settings_card(l.summary);uint32_t color=!n.info.available?0xff998ca9:!n.info.link?0xffe5b47c:n.info.address?0xff99d5b7:0xffd3b77b;
    native_draw_icon(surface,NativeIcon::Network,l.x+17,l.summary.y+17,24,color);
    const char* state=n.wifi.selected?(n.info.address?"Wi-Fi connected":"Wi-Fi requesting address"):!n.info.available?"Ethernet unavailable":!n.info.link?"Ethernet disconnected":n.info.address?"Ethernet connected":"Waiting for an address";
    surface.text(l.x+54,l.summary.y+17,state,ink,l.x+l.w-92,18);
    NativeDialogRect badge={l.x+l.w-82,l.summary.y+16,66,24};surface.rounded(badge.x,badge.y,badge.w,badge.h,12,0xff40354f);
    surface.centered_text(badge.x,badge.y,badge.w,badge.h,(n.info.available?n.details.automatic:n.profile.automatic)?"DHCP":"Static",muted,12);
    settings_network_value(l.x+16,l.summary.y+53,l.x+l.w/2-8,"IPv4  ",n.info.address);
    settings_network_value(l.x+l.w/2+8,l.summary.y+53,l.x+l.w-16,"DNS  ",n.details.dns_server);
    if(l.summary.h>100){
        settings_network_value(l.x+16,l.summary.y+77,l.x+l.w/2-8,"Gateway  ",n.info.gateway);
        settings_network_value(l.x+l.w/2+8,l.summary.y+77,l.x+l.w-16,"Mask  ",n.info.mask);
        char line[80]="MAC  ";const char* hex="0123456789ABCDEF";unsigned at=5;
        for(unsigned i=0;i<6;++i){line[at++]=hex[n.info.mac[i]>>4];line[at++]=hex[n.info.mac[i]&15];if(i<5)line[at++]=':';}line[at]=0;
        surface.text(l.x+16,l.summary.y+105,line,muted,l.x+l.w/2,12);
        const char* leases[]={"DHCP off","Finding a server","Requesting an address","Checking the address","Lease active","Renewing lease","Rebinding lease","Retrying DHCP","Waiting for cable"};
        const char* lease=n.details.dhcp_state<9?leases[n.details.dhcp_state]:"Unknown lease state";
        if(n.details.lease_seconds&&n.details.automatic){native_copy(line,sizeof(line),"Lease  ");at=native_length(line);
            if(n.details.lease_seconds==0xffffffffu)native_copy(line+at,sizeof(line)-at,"No expiry");
            else{native_number(n.details.lease_seconds,line+at);at=native_length(line);native_copy(line+at,sizeof(line)-at," seconds");}lease=line;}
        surface.text(l.x+l.w/2+8,l.summary.y+105,lease,muted,l.x+l.w-16,12);
    }
    settings_card(l.card);
    if(!n.diagnostics){
        surface.text(l.x+16,l.card.y+17,"IP assignment",ink,l.x+l.w-250,16);
        settings_network_button(l,5,"Automatic",false,n.automatic);settings_network_button(l,6,"Static",false,!n.automatic);
        settings_network_field(l,0,"IPv4 address","Required for static");settings_network_field(l,1,"Subnet mask","255.255.255.0");
        settings_network_field(l,2,"Gateway","Optional");settings_network_field(l,3,"DNS server","Optional");
        surface.text(l.x+16,l.card.y+176,n.automatic?"Address and DNS are supplied by DHCP.":"Blank gateway: local subnet only. Blank DNS: no name lookup.",muted,l.x+l.w-16,12);
        settings_network_button(l,7,"Apply and save",true);settings_network_button(l,8,"Reload");
        if(n.details.automatic)settings_network_button(l,9,"Renew lease");
    }else{
        surface.text(l.x+16,l.card.y+16,"Connection checks",ink,l.x+l.w-16,18);
        surface.text(l.x+16,l.card.y+40,"Ping a destination or resolve a name through DNS.",muted,l.x+l.w-16,12);
        settings_network_field(l,4,"Hostname or IPv4 address","Enter a gateway, address or hostname");
        settings_network_button(l,10,"Ping");settings_network_button(l,11,"DNS lookup");if(n.active)settings_network_button(l,12,"Cancel");
        char counters[120]="RX  ",number[24];unsigned at=native_length(counters);
        const char* labels[]={"","    TX  ","    Dropped  "};const uint64_t values[]={n.info.rx_packets,n.info.tx_packets,n.info.dropped};
        for(unsigned i=0;i<3;++i){for(const char* p=labels[i];*p;++p)counters[at++]=*p;native_number(values[i],number);for(const char* p=number;*p;++p)counters[at++]=*p;}counters[at]=0;
        surface.text(l.x+16,l.card.y+174,counters,muted,l.x+l.w-16,12);
    }
    native_dialog_wrap(n.diagnostics?n.check_message:n.message,l.w,&surface,l.x,l.card.y+l.card.h+(n.diagnostics?14:56),0,2,n.error_field!=-1&&!n.diagnostics?0xffedb3b3:muted);
}
static bool settings_network_key(const NativeEvent& e){auto& n=network_settings;
    if(n.wireless){
#ifndef NATIVE_HOST_TEST
        if((e.key=='\r'||e.key=='\n'||e.key==' ')&&wifi_client::focus>=7){settings_network_action(wifi_client::focus+6);return true;}
#endif
        if(wifi_view::key(e,n.wifi)){
#ifndef NATIVE_HOST_TEST
            n.focus=wifi_client::focus>=7?wifi_client::focus+6:-1;
#endif
            dirty=true;return true;
        }return false;
    }
    if(e.key==9){
        const int profile_ids[]={13,14,15,5,6,0,1,2,3,9,8,7};const int check_ids[]={13,14,15,4,10,11,12};
        const int* ids=n.diagnostics?check_ids:profile_ids;int count=n.diagnostics?7:12,at=-1;
        for(int i=0;i<count;++i)if(ids[i]==n.focus)at=i;
        if(at<0&&(e.mods&2))at=0;
        for(int i=0;i<count;++i){at=(at+((e.mods&2)?count-1:1)+count)%count;if(settings_network_enabled(ids[at])){n.focus=ids[at];break;}}
        if(n.focus>=0&&n.focus<5){n.replace[n.focus]=true;n.inputs[n.focus].cursor.reset(n.frame);}dirty=true;return true;
    }
    if(e.key==27){if(n.active)n.cancel_check();else n.focus=-1;dirty=true;return true;}
    if(e.key=='\r'||e.key=='\n'||(e.key==' '&&n.focus>=5)){
        int action=n.focus<5?(n.diagnostics?10:7):n.focus;
        if(settings_network_enabled(action))settings_network_action(action);dirty=true;return true;
    }
    if(n.focus>=0&&n.focus<5&&settings_network_enabled(n.focus)){n.edit(n.focus,e.key,e.mods);dirty=true;return true;}return false;
}
static void settings_network_click(int x,int y,uint32_t mods){auto& n=network_settings;int id=settings_network_hit(x,y);
    if(n.wireless&&id<0){auto l=NetworkLayout::current();wifi_view::click(x,y,l.x,l.summary.y,l.w,n.wifi);dirty=true;return;}
    if(id<0){n.focus=-1;dirty=true;return;}if(id>=5){settings_network_action(id);return;}
    auto r=NetworkLayout::current().control(id);n.inputs[id].click(n.fields[id],n.replace[id],x-r.x-9,14,n.frame,n.focus==id,mods);n.focus=id;dirty=true;
}
static void settings_network_animate(unsigned frame){auto& n=network_settings;
#ifndef NATIVE_HOST_TEST
    if(page==NETWORK_PAGE&&n.wireless&&!picker.window){
        namespace c=wifi_client;
        c::frame=frame;
        if(c::awaiting_result&&frame%12==0)c::check_handoff();
        static bool editing=false;
        bool active=!wifi_view::managing&&!wifi_view::using_saved&&wifi_view::editing()&&c::focus==1&&n.wifi.state!=NET_WIFI_SESSION_DISABLED;
        if(active&&!editing)c::password_view.cursor.reset(frame);
        editing=active;
        if(active)dirty|=c::password_view.cursor.animate(surface,window,frame,true,dirty);
        return;
    }
#endif
    if(page==NETWORK_PAGE&&!picker.window&&n.focus>=0&&n.focus<5)
        dirty|=n.inputs[n.focus].cursor.animate(surface,window,frame,settings_network_enabled(n.focus),dirty);
}
