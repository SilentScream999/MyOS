#pragma once
// Included in the browser UI namespace. All lists are scoped to this window.
enum Panel { Closed, Bookmarks, History, Network, ConsolePanel, Performance, Session };
static Panel panel;
static auto& bookmarks=profile.plain.links.bookmarks;
static auto& saved=profile.plain.links.saved;
static int offset;
static unsigned logCount;

void bookmark(){
    auto* url=tab().current().url;
    if(!*url||owner){tab().note("Open a page first.");return;}
    for(unsigned i=0;i<saved;++i){
        unsigned j=0;
        while(url[j]&&url[j]==bookmarks[i].url[j])++j;
        if(url[j]||bookmarks[i].url[j])continue;
        for(unsigned k=i+1;k<saved;++k)bookmarks[k-1]=bookmarks[k];
        bookmarks[--saved]={};
        tab().note("Bookmark removed.");return;
    }
    if(saved==24){tab().note("This window has 24 bookmarks.",true);return;}
    native_copy(bookmarks[saved++].url,sizeof(Entry::url),url);
    tab().note(profile.unlocked?"Bookmarked in profile. Ctrl+B opens bookmarks.":"Saved in this window. Ctrl+B opens bookmarks.");
}
void saveTabs(){
    if(!profile.unlocked){tab().note("Unlock your profile first with Ctrl+Shift+P.");return;}
    if(owner||web.pid){tab().note("Wait for the page to finish loading.");return;}
    transfer.evict();
    auto& links=profile.plain.links;
    links.tabs=0;
    for(auto& item:links.session)item={};
    // Only an explicit save records URLs. Never persist a POST body.
    for(int i=count-1;i>=0;--i){
        auto url=order[i]->current().url;
        if(*url)native_copy(links.session[links.tabs++].url,2049,url);
    }
    bool ok=profile.save();
    tab().note(ok?"Tab addresses saved. Ctrl+Shift+T opens the list.":"Could not save profile.",!ok);
}
int panelCount(){
    if(panel==ConsolePanel)return web.consoleCount;
    if(panel==Session)return profile.plain.links.tabs;
    return panel==Network?int(logCount):panel==History?tab().last+1:saved;
}
int rowCount(){return (visible()-78)/(panel==ConsolePanel?50:32);}
static WebFrame::Client::RequestInfo snapshot[WebFrame::Client::logSize];
static unsigned logCursor;
void refreshRequests(){
    logCount=web.entries;
    logCursor=web.cursor;
    for(unsigned i=0;i<logCount;++i)
        snapshot[i]=web.log[(logCursor+web.logSize-1-i)%web.logSize];
}
static unsigned consoleSeen;
void drawConsole(){
    consoleSeen=web.consoleSerial;
    view.text(24,top+14,"JavaScript console",bodyInk,0,20);
    view.text(24,top+45,"Window history. Page messages may contain private data. Ctrl+K clears. Esc closes.",blue,view.w-20,12);
    if(!web.consoleCount)view.text(24,top+82,"No messages yet.",bodyInk);
    for(int row=0;row<rowCount()&&offset+row<panelCount();++row){
        auto& item=web.console[(web.consoleCursor+web.consoleSize-1-offset-row)%web.consoleSize];
        int y=top+70+50*row;
        view.rounded(18,y,view.w-36,48,5,item.level==2?0xffffe6e8:item.level?0xfffff1cf:0xffefecf6);
        view.text(26,y+4,item.level==2?"Error":item.level?"Warning":"Log",bodyInk,98,12);
        view.text(100,y+4,item.child?"Frame":"Main",blue,160,12);
        view.text(164,y+4,item.host,bodyInk,view.w-190,12);
        if(item.line){
            char number[24];
            native_number(item.line,number);
            view.text(view.w-180,y+4,"Line",blue,0,12);
            view.text(view.w-147,y+4,number,bodyInk,view.w-90,12);
            native_number(item.column,number);
            view.text(view.w-86,y+4,number,bodyInk,view.w-24,12);
        }
        view.text(26,y+24,item.text,bodyInk,view.w-26,13);
    }
}
static unsigned performanceSeen;
void drawPerformance(){
    performanceSeen=web.performanceSerial;
    view.text(24,top+14,"Page performance",bodyInk,0,20);
    view.text(24,top+45,"Milliseconds per sample. Ctrl+Shift+F or Esc closes.",blue,0,12);
    const char* labels[]={"Total update","Before paint","Layout and observers","Resources during paint","Link geometry","Raster painting","Frame comparison"};
    view.text(345,top+76,"Last",blue,0,14);
    view.text(445,top+76,"Peak",blue,0,14);
    for(unsigned i=0;i<7;++i){
        char number[24];int y=top+105+32*i;
        view.text(26,y,labels[i],bodyInk,330,14);
        native_number(web.performance.ms[i],number);view.text(345,y,number,bodyInk,0,14);
        native_number(web.performancePeak.ms[i],number);view.text(445,y,number,bodyInk,0,14);
    }
    char number[24];
    native_number(web.changedFps/10,number);
    view.text(26,top+345,"Changed frames per second",bodyInk,0,14);
    view.text(345,top+345,number,bodyInk,0,14);
    native_number(web.requests,number);
    view.text(26,top+377,"Current resource requests",bodyInk,0,14);
    view.text(345,top+377,number,bodyInk,0,14);
    native_number(web.performance.rasterPercent,number);
    view.text(26,top+409,"Viewport repainted (%)",bodyInk,0,14);
    view.text(345,top+409,number,bodyInk,0,14);
    native_number(web.performance.scrollCopies,number);
    view.text(26,top+441,"Cached scroll copies",bodyInk,0,14);
    view.text(345,top+441,number,bodyInk,0,14);
    view.text(26,top+473,"Blur cache hits / misses",bodyInk,0,14);
    native_number(web.performance.blurHits,number);view.text(345,top+473,number,bodyInk,0,14);
    native_number(web.performance.blurMisses,number);view.text(445,top+473,number,bodyInk,0,14);
}
void drawPanel(){
    view.rect(0,top,view.w,visible(),paper);
    if(panel==ConsolePanel){drawConsole();return;}
    if(panel==Performance){drawPerformance();return;}
    const char* title=panel==Session?"Saved tabs":panel==Network?"Recent requests":panel==History?"Tab history":profile.unlocked?"Profile bookmarks":"Window bookmarks";
    view.text(24,top+14,title,bodyInk,0,20);
    view.text(24,top+45,panel==Network?"Host, type, HTTP status and bytes. Drop means no data reached WebKit.":"Click to open. Scroll for more. Esc closes.",blue,0,12);
    int n=panelCount();
    if(!n)view.text(24,top+82,panel==Session?"Ctrl+Shift+S saves open addresses in an unlocked profile.":panel==Bookmarks?"Press Ctrl+D on a page to save it here.":"No requests yet.",bodyInk);
    for(int row=0;row<rowCount()&&offset+row<n;++row){
        int i=offset+row,y=top+70+32*row;
        view.rounded(18,y,view.w-36,30,5,0xffefecf6);
        if(panel!=Network){
            const char* url=panel==History?tab().history[n-1-i].url:
                panel==Session?profile.plain.links.session[n-1-i].url:bookmarks[n-1-i].url;
            view.text(26,y+7,*url?url:"New tab",blue,view.w-29,14);
            continue;
        }
        const auto& r=snapshot[i];
        const char* kind=r.kind==0?"Document":r.kind==WebFrame::WidgetEvent?"Event":r.kind==WebFrame::DataPost?"POST":r.kind==WebFrame::FrameDocument?"Frame":r.kind==WebFrame::Image?"Image":WebFrame::mediaRequest(r.kind)?"Media":
            (r.kind==WebFrame::PublicData||r.kind==WebFrame::SameOriginData)?"Data":r.kind==WebFrame::Style||r.kind==WebFrame::PublicStyle?"CSS":"Script";
        char code[24],size[24];native_number(r.status,code);native_number(r.bytes,size);
        int detail=view.w-245;
        if(r.reason[0]){
            detail-=view.w>=720?222:135;
            view.text(detail,y+8,r.reason,bodyInk,view.w-245,12);
        }
        view.text(26,y+7,r.host,bodyInk,detail-4,14);
        view.text(view.w-240,y+7,kind,blue,0,14);
        if(r.kind==WebFrame::WidgetEvent)continue;
        if(r.reason[0])view.text(view.w-187,y+8,"Drop",bodyInk,0,12);
        else if(r.reused)view.text(view.w-187,y+8,"TLS",blue,0,12);
        view.text(view.w-150,y+7,r.status?code:"--",bodyInk,0,14);
        view.text(view.w-98,y+7,size,bodyInk,0,14);
    }
}
bool panelEvent(const NativeEvent& e){
    if(e.type==5&&(e.mods&7)==3&&(e.key|32)=='f'){
        panel=panel==Performance?Closed:Performance;
        if(panel==Performance)cpu.enabled=true;
        hover=keyboardLink=-1;offset=0;restore();return true;
    }
    if(e.type==5&&(e.mods&7)==3&&(e.key|32)=='j'){
        panel=panel==ConsolePanel?Closed:ConsolePanel;
        hover=keyboardLink=-1;offset=0;restore();return true;
    }
    if(panel==ConsolePanel&&e.type==5&&(e.mods&7)==1&&(e.key|32)=='k'){
        memset(web.console,0,sizeof(web.console));
        web.consoleCount=web.consoleCursor=offset=0;
        dirty=true;return true;
    }
    if(e.type==5&&(e.mods&7)==3&&panel==Closed){
        unsigned key=e.key|32;
        if(key=='s'){saveTabs();dirty=true;return true;}
        if(key=='t'){panel=Session;offset=0;hover=keyboardLink=-1;restore();return true;}
    }
    if(e.type==5&&(e.mods&7)==1){
        unsigned key=e.key|32;
        if(key=='d'&&panel==Closed){bookmark();dirty=true;return true;}
        Panel next=key=='b'?Bookmarks:key=='h'?History:key=='i'?Network:Closed;
        if(next!=Closed){
            panel=next==panel?Closed:next;
            if(panel==Network)refreshRequests();
            hover=keyboardLink=-1;offset=0;restore();return true;
        }
    }
    if(panel==Closed)return false;
    if(e.type==4){
        int last=panelCount()-rowCount();
        offset-=e.delta;
        if(offset>last)offset=last;
        if(offset<0)offset=0;
        dirty=true;
    }else if(e.type==5&&e.key==27){panel=Closed;dirty=true;}
    else if(e.type==1&&e.key==1){
        if(e.y<top){panel=Closed;dirty=true;return false;}
        if(panel==Performance||panel==ConsolePanel||panel==Network||e.x<18||e.x>=view.w-18||e.y<top+70)return true;
        int row=(e.y-top-70)/32;
        int i=panelCount()-1-offset-row;
        if(row>=rowCount()||i<0)return true;
        auto previous=panel;
        panel=Closed;dirty=true;
        if(previous==History)history(i-tab().position);
        else if(previous==Session)navigate(profile.plain.links.session[i].url);
        else navigate(bookmarks[i].url);
    }
    return true;
}
