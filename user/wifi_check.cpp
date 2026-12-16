#include "wifi_client.h"
using namespace wifi_client;
static void button(int x,int y,int width,const char* text,bool enabled,unsigned index){
    if(enabled&&keyboard_focus&&focus==index){surface.rounded(x-2,y-2,width+4,34,6,0xffb69bd9);surface.rounded(x-1,y-1,width+2,32,5,0xff1a1925);}
    tool_button(surface,x,y,width,text,enabled);
}
static void render(){
    surface.rect(0,0,surface.w,surface.h,0xff1a1925);surface.text(16,16,"Wi-Fi Setup",0xffeeebf8,0,16);
    surface.text(16,44,"Canada  |  WPA2-Personal  |  2.4 + 5 GHz",0xffb9aecb,0,12);
    for(unsigned slot=0;slot<8;++slot){unsigned i=page*8+slot;if(i>=group_count)break;bool allowed=groups[i].connection_candidate!=UINT32_MAX;
        if(i==selected)surface.rounded(16,78+slot*27,surface.w-32,25,4,0xff403451);
        char name[129];label(rows[groups[i].representative],name);surface.text(24,83+slot*27,name,allowed?0xffeeebf8:0xff82788f,surface.w-114,12);
        bool indoor=wifi_indoor_only(rows[wifi_display_index(&groups[i])].channel);
        if(indoor||groups[i].members>1)surface.text(surface.w-108,83+slot*27,indoor?"Indoor only":"Multiple APs",0xffb9aecb,surface.w-20,12);
    }
    button(16,302,90,"Previous",stage==Selecting&&page>0,4);button(116,302,90,"Next",stage==Selecting&&(page+1)*8<group_count,5);
    surface.text(16,348,"Password",0xffb9aecb,0,12);char mask[64];password->mask(mask);
    password_view.position=password->position();password_view.anchor=password->anchor();tool_field(surface,password_view,mask,370,stage==Selecting&&focus==1,false);
    button(16,422,132,stage==Idle?"Find networks":"Check Wi-Fi",crypto_ready&&(stage==Idle||stage==Selecting),2);
    button(160,422,90,"Cancel",stage==Scanning||stage==Selecting||stage==Checking,3);
    surface.text(16,475,message,0xffeeebf8,surface.w-18,12);
    surface.text(16,512,"Passwords stay in memory and are never saved.",0xffb9aecb,surface.w-18,12);
    dirty=(int64_t)native_call(222,window,0)<0;
}
static void event(const NativeEvent& e){
    if(e.type==7){call(NET_WIFI_STOP);clear_private();exiting=true;return;}
    if(e.type==8){if(native_accept_resize(window,surface))dirty=true;return;}
    if(e.type==5){
        if(e.key==27){cancel();return;}
        if(e.key=='\t'){keyboard_focus=true;focus=(focus+((e.mods&2)?3:1))%4;dirty=true;return;}
        if(stage==Selecting&&focus==1&&e.key!='\n'&&e.key!='\r'){if(password->key(e.key,e.mods))dirty=true;return;}
        if(stage==Selecting&&focus==0&&(e.key==0x1041||e.key==0x1042)){
            int direction=e.key==0x1041?-1:1;for(unsigned i=0;i<group_count;++i){selected=(selected+group_count+direction)%group_count;if(groups[selected].connection_candidate!=UINT32_MAX)break;}page=selected/8;dirty=true;return;}
        if(e.key=='\n'||e.key=='\r'||(e.key==' '&&focus!=1)){keyboard_focus=true;if(focus==3)cancel();else if(stage==Idle)scan();else start_check();}return;
    }
    if(e.type!=1||e.key!=1)return;keyboard_focus=false;dirty=true;
    if(stage==Selecting&&e.y>=78&&e.y<294){unsigned i=page*8+(e.y-78)/27;if(i<group_count&&groups[i].connection_candidate!=UINT32_MAX){selected=i;focus=0;}return;}
    if(tool_hit(e.x,e.y,16,370,surface.w-32,30)){focus=1;return;}
    if(tool_hit(e.x,e.y,16,422,132,30)){focus=2;if(stage==Idle)scan();else start_check();}
    else if(tool_hit(e.x,e.y,160,422,90,30)&&(stage==Scanning||stage==Selecting||stage==Checking))cancel();
    else if(stage==Selecting&&tool_hit(e.x,e.y,16,302,90,30)&&page)--page;
    else if(stage==Selecting&&tool_hit(e.x,e.y,116,302,90,30)&&(page+1)*8<group_count)++page;
}
extern "C" void _start(){
    Handshake local_handshake;Frames local_frames;Passphrase local_password;handshake=&local_handshake;frames=&local_frames;password=&local_password;
    window=native_call(200,(uint64_t)"Wi-Fi Setup",150,80,760,556);if(!window||window==UINT64_MAX){native_call(60,1);for(;;){}}
    surface={(uint32_t*)native_call(203,window),760,556};if(!surface.pixels||surface.pixels==(uint32_t*)-1){native_call(60,1);for(;;){}}
    native_enable_resize(window,660,556,surface);crypto_ready=psa_crypto_init()==PSA_SUCCESS;
    if(!crypto_ready)message="Secure randomness is unavailable. Wi-Fi password checking is disabled.";
    while(!exiting){NativeEvent e{};unsigned budget=0;while(budget++<64&&native_call(205,window,(uint64_t)&e))event(e);erase(&e,sizeof(e));
        step();if(password_view.cursor.animate(surface,window,frame,stage==Selecting&&focus==1,dirty))dirty=true;if(dirty)render();++frame;native_call(35,stage==Checking?1:16);}
    clear_private();erase(rows,sizeof(rows));native_call(202,window);native_call(60,0);for(;;){}
}
