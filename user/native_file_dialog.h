#ifndef WYZAR_NATIVE_FILE_DIALOG_H
#define WYZAR_NATIVE_FILE_DIALOG_H
#include "native_ui.h"
#include "native_text.h"
#include "native_controls.h"

// Colors are copied for each Save As invocation. Open dialogs keep their own palette.
struct NativeSaveColors {
    uint32_t primary=0xffbbaaff,primary_ink=0xff201c35;
    uint32_t panel=0xff1b202f,control=0xff2a3449,field=0xff141a28,selection=0xff384664;
    uint32_t ink=0xffeef1ff,muted=0xffb1bed9,edge=0xff52617c;
};

// Explorer-style common file picker. The owning app processes its events while
// suspending document input; filesystem work happens outside the renderer.
struct NativeFileDialog {
    struct Entry { char name[256];uint64_t size,type; } entries[512];
    NativeSurface canvas{};
    NativeSaveColors colors{};
    NativeTextInput name_input,address_input;
    uint64_t window=0;
    char directory[256]="/home",address[256],filename[256],result[256],message[192];
    int count=0,selected=-1,scroll=0,last_click=-1;
    unsigned last_frame=0;
    int hovered_navigation=-1,place=0;
    // Apps enter at _start without running global C++ constructors. Keep
    // geometry/artwork in constant storage, independent of picker startup.
    static constexpr NativeToolbarButton navigation[2]={{12,14,36,30,NativeIcon::Up,nullptr,"Up one level (Alt+Up)"},
        {56,14,36,30,NativeIcon::Refresh,nullptr,"Refresh folder (Ctrl+R)"}};
    static constexpr int address_text_x=114,name_text_x=250;
    enum Focus { LIST, NAME, ADDRESS, FORMAT, CONFIRM, DISMISS, PLACE } focus=NAME;
    // Optional format switch for editors. The filename remains authoritative
    // when a user types an explicit extension.
    const char* chosen=nullptr;
    const char* primary=nullptr;
    const char* alternate=nullptr;
    const char* selected_format()const{
        const char* ext=nullptr;
        for(auto p=filename;*p;++p)if(*p=='.')ext=p;
        if(ext&&alternate&&!compare(ext,alternate))return alternate;
        return !ext&&chosen?chosen:primary;
    }
    void change_format(){
        const char* ext=selected_format()==primary?alternate:primary;
        unsigned n=native_length(filename),at=n;
        for(unsigned i=1;i<n;++i){
            if(filename[i]=='/')at=n;
            if(filename[i]=='.')at=i;
        }
        if(!native_copy(filename+at,sizeof(filename)-at,ext)){tell("File name too long.");return;}
        chosen=ext;focus=NAME;replace_input=true;name_input.first=0;dirty=true;
    }
    bool saving=false,folder_only=false,replace_input=true,dirty=true,text_only=false,truncated=false;
    enum Result { WAIT, ACCEPT, CANCEL };
    static bool equal(const char* a,const char* b){while(*a&&*a==*b){++a;++b;}return *a==*b;}
    static int compare(const char* a,const char* b){while(*a&&*b){unsigned x=*a++,y=*b++;
        if(x>='A'&&x<='Z')x+=32;if(y>='A'&&y<='Z')y+=32;if(x!=y)return x<y?-1:1;}return *a?1:*b?-1:0;}
    static bool hit(int x,int y,int rx,int ry,int w,int h){return x>=rx&&x<rx+w&&y>=ry&&y<ry+h;}
    static bool absolute(const char* base,const char* value,char* output){
        char raw[512];unsigned used=0,n=native_length(value);
        if(n>=2&&value[0]=='"'&&value[n-1]=='"'){++value;n-=2;}
        if(value[0]!='/'){unsigned n=native_length(base);if(n+1>=sizeof(raw))return false;
            memcpy(raw,base,n);used=n;if(used&&raw[used-1]!='/')raw[used++]='/';}
        if(used+n>=sizeof(raw))return false;memcpy(raw+used,value,n);raw[used+n]=0;
        unsigned at=0;output[at++]='/';const char* p=raw;
        while(*p){while(*p=='/')++p;const char* part=p;while(*p&&*p!='/')++p;unsigned len=(unsigned)(p-part);
            if(!len||(len==1&&part[0]=='.'))continue;
            if(len==2&&part[0]=='.'&&part[1]=='.'){while(at>1&&output[at-1]!='/')--at;if(at>1)--at;continue;}
            unsigned extra=at>1?1:0;if(at+extra+len>=256)return false;
            if(extra)output[at++]='/';for(unsigned i=0;i<len;++i){if((unsigned char)part[i]<32)return false;output[at++]=part[i];}}
        output[at]=0;return true;
    }
    void tell(const char* text){native_copy(message,sizeof(message),text);dirty=true;}
    int visible()const{int n=(canvas.h-206)/30;return n>0?n:1;}
    void bound_scroll(){int maximum=count-visible();if(maximum<0)maximum=0;if(scroll<0)scroll=0;if(scroll>maximum)scroll=maximum;}
    bool navigate(const char* value,const char* reveal=nullptr){
        char target[256];file_info info{};
        if(!absolute(directory,value,target)){tell("The folder path is too long or invalid.");return false;}
        if(sys_stat(target,&info)!=0||info.type!=2){tell("Cannot open that folder. Check the path and storage.");return false;}
        native_copy(directory,sizeof(directory),target);native_copy(address,sizeof(address),target);
        if(folder_only)filename[0]=0;
        count=0;selected=-1;scroll=0;last_click=-1;truncated=false;bool failed=false;uint64_t i=0;
        for(;i<8192;++i){char name[256];uint64_t size,type;
            int64_t rc=sys_readdir(directory,i,name,&size,&type);if(rc<=0){failed=rc<0;break;}
            if(folder_only&&type!=2)continue;
            bool explicit_file=reveal&&equal(name,reveal);
            if(name[0]=='.'&&!explicit_file)continue;
            if(text_only&&type!=2&&!explicit_file){const char* ext=name;for(const char* p=name;*p;++p)if(*p=='.')ext=p;if(compare(ext,".txt"))continue;}
            if(count==512){truncated=true;break;}
            Entry value{};native_copy(value.name,256,name);value.size=size;value.type=type;
            int at=count++;while(at&&((type==2&&entries[at-1].type!=2)||
                ((type==2)==(entries[at-1].type==2)&&compare(name,entries[at-1].name)<0))){entries[at]=entries[at-1];--at;}entries[at]=value;}
        if(i==8192)truncated=true;
        tell(failed?"Folder read failed. Try another folder or refresh.":truncated?"Showing the first 512 items.":folder_only?"Select folder chooses this folder or the selected subfolder. Ctrl+Enter also selects.":"Select a file or browse to another folder.");return true;
    }
    bool show(bool save,const char* initial,bool folders=false){
        colors=NativeSaveColors{};
        hovered_navigation=-1;
        name_input.first=address_input.first=0;
        chosen=primary=alternate=nullptr;folder_only=folders;saving=save&&!folders;focus=folders?LIST:NAME;replace_input=true;text_only=false;filename[0]=0;
        char initial_dir[256];native_copy(initial_dir,256,initial&&initial[0]?initial:"/home/");
        unsigned end=native_length(initial_dir);if(!folders)while(end&&initial_dir[end-1]!='/')--end;
        if(!folders){if(end){native_copy(filename,256,initial_dir+end);initial_dir[end]=0;}else native_copy(initial_dir,256,"/home");}
        window=native_call(200,(uint64_t)(folders?"Select folder":save?"Save As":"Open"),210,150,720,460);
        if(!window||window==(uint64_t)-1){window=0;return false;}
        // A common dialog belongs to the caller but has the system's Explorer
        // identity in both its title bar and taskbar, for every application.
        if((int64_t)native_call(209,window,1)!=0){hide();return false;}
        canvas={(uint32_t*)native_call(203,window),720,460};
        if(!canvas.pixels||canvas.pixels==(uint32_t*)-1){hide();return false;}
        native_enable_resize(window,560,360,canvas);
        if(!navigate(initial_dir)&&!navigate("/home"))navigate("/");dirty=true;return true;
    }
    bool show_folder(const char* initial){return show(false,initial,true);}
    void hide(){if(window)native_call(202,window);window=0;canvas={};}
    void select(int index){if(index<0||index>=count)return;selected=index;
        if(entries[index].type!=2||folder_only)native_copy(filename,256,entries[index].name);
        if(index<scroll)scroll=index;if(index>=scroll+visible())scroll=index-visible()+1;dirty=true;}
    void resolve_address(){
        char target[256];file_info info{};
        if(!absolute(directory,address,target)){tell("The path is too long or invalid.");return;}
        int64_t rc=sys_stat(target,&info);
        if(rc==0&&info.type==2){if(navigate(target)){focus=LIST;replace_input=true;}return;}
        if(folder_only){tell("Choose an existing folder.");return;}
        if((rc!=0&&!saving)||(rc==0&&info.type!=1)){tell("That file or folder does not exist.");return;}
        char parent[256],leaf[256];native_copy(parent,256,target);
        unsigned split=native_length(parent);while(split&&parent[split-1]!='/')--split;
        native_copy(leaf,256,parent+split);parent[split>1?split-1:1]=0;
        if(!leaf[0]||!navigate(parent,leaf))return;
        native_copy(filename,256,leaf);replace_input=true;
        if(rc==0){
            for(int i=0;i<count;++i)if(equal(entries[i].name,leaf)){select(i);focus=LIST;tell("File selected. Choose Open or Save to continue.");return;}
            // An explicit path remains selectable even beyond the listing cap.
            if(count==512)--count;
            Entry entry{};native_copy(entry.name,256,leaf);entry.type=1;entry.size=info.size;
            entries[count++]=entry;select(count-1);focus=LIST;
        }else focus=NAME;
        tell(saving?"Destination selected. Choose Save to continue.":"File selected. Choose Open to continue.");
    }
    Result submit(bool choose_folder=false){
        if(folder_only&&choose_folder){
            const char* value=focus==ADDRESS?address:filename[0]?filename:directory;
            file_info info{};
            if(!absolute(directory,value,result)||sys_stat(result,&info)!=0||info.type!=2){tell("Choose an existing folder.");return WAIT;}
            return ACCEPT;
        }
        if(focus==ADDRESS){resolve_address();return WAIT;}
        if(focus==LIST&&selected>=0&&entries[selected].type==2){navigate(entries[selected].name);return WAIT;}
        if(!filename[0]){if(folder_only)return submit(true);tell("Choose a file name first.");return WAIT;}
        if(!absolute(directory,filename,result)){tell("The file path is too long or invalid.");return WAIT;}
        file_info info{};int64_t rc=sys_stat(result,&info);
        if(rc==0&&info.type==2){navigate(result);return WAIT;}
        if(saving&&primary){
            const char* ext=nullptr;
            for(const char* p=result;*p;++p){if(*p=='/')ext=nullptr;else if(*p=='.')ext=p;}
            if(!ext){
                unsigned n=native_length(result);
                if(!native_copy(result+n,sizeof(result)-n,selected_format())){tell("Path too long.");return WAIT;}
            }
        }
        if(folder_only){tell("Choose an existing folder.");return WAIT;}
        if(!saving&&(rc!=0||info.type!=1)){tell("That file does not exist. Select a file from the list.");return WAIT;}
        return ACCEPT;
    }
    void draw_button(int x,int y,int w,const char* label,bool action=false){
        canvas.rounded(x,y,w,30,saving?7:5,saving?(action?colors.primary:colors.control):0xff403451);
        canvas.centered_text(x,y,w,30,label,saving?(action?colors.primary_ink:colors.ink):0xffeeebf8,12);
    }
    void draw_address(){
        address_input.draw(canvas,address_text_x,21,canvas.w-28,address,replace_input,12,(saving?colors.ink:0xffeeebf8),(saving?colors.selection:0xff443454));
    }
    void draw_name(){
        name_input.draw(canvas,name_text_x,canvas.h-93,canvas.w-26,filename,replace_input,12,(saving?colors.ink:0xffeeebf8),(saving?colors.selection:0xff443454));
    }
    void tick(unsigned frame){
        bool name_changed=name_input.cursor.tick(frame,focus==NAME);
        bool address_changed=address_input.cursor.tick(frame,focus==ADDRESS);
        if((focus==NAME&&name_changed)||(focus==ADDRESS&&address_changed))dirty=true;
    }
    void render(){
        int w=canvas.w,h=canvas.h;if(!canvas.pixels)return;
        canvas.rect(0,0,w,h,(saving?colors.field:0xff1a1925));canvas.rect(0,0,w,58,(saving?colors.panel:0xff222131));
        if(saving)canvas.rect(0,0,w,1,colors.edge);
        navigation[0].draw(canvas,!equal(directory,"/"),hovered_navigation==0);
        navigation[1].draw(canvas,true,hovered_navigation==1);
        canvas.rounded(104,14,w-120,30,4,focus==ADDRESS?(saving?colors.selection:0xff443454):(saving?colors.field:0xff14121e));
        if(focus==ADDRESS)draw_address();
        else canvas.text(address_text_x,21,address,(saving?colors.ink:0xffeeebf8),w-28,12);
        canvas.rect(0,58,140,h-58,(saving?colors.panel:0xff222131));canvas.text(16,76,"PLACES",(saving?colors.muted:0xffa49bb6),132,12);
        const char* places[]={"Home","Applications","System","Devices"};
        for(int i=0;i<4;++i){canvas.folder(12,104+i*40,24);canvas.text(43,109+i*40,places[i],(saving?colors.ink:0xffeeebf8),134,12);}
        canvas.rect(148,66,w-164,26,(saving?colors.panel:0xff222131));canvas.text(184,71,"Name",(saving?colors.muted:0xffa49bb6),w-150,12);canvas.text(w-130,71,"Type",(saving?colors.muted:0xffa49bb6),w-20,12);
        for(int row=0;row<visible();++row){int index=scroll+row;if(index>=count)break;int y=96+row*30;
            if(index==selected)canvas.rounded(148,y,w-164,30,4,(saving?colors.selection:0xff443454));
            if(entries[index].type==2)canvas.folder(154,y+2,26);
            else canvas.file_icon(entries[index].name,154,y+1);
            canvas.text(188,y+7,entries[index].name,(saving?colors.ink:0xffeeebf8),w-142,12);
            canvas.text(w-130,y+7,entries[index].type==2?"Folder":native_file_type(entries[index].name),(saving?colors.muted:0xffa49bb6),w-20,12);}
        if(!count)canvas.text(178,112,folder_only?"No subfolders in this folder.":"No files in this folder.",(saving?colors.muted:0xffa49bb6),w-20,12);
        if(count>visible()){int track=visible()*30,thumb=track*visible()/count;if(thumb<16)thumb=16;
            canvas.rect(w-8,96,3,track,(saving?colors.control:0xff39334b));canvas.rect(w-8,96+(track-thumb)*scroll/(count-visible()),3,thumb,(saving?colors.muted:0xffa58bc5));}
        canvas.rect(140,h-106,w-140,106,(saving?colors.panel:0xff222131));canvas.text(154,h-94,folder_only?"Folder:":"File name:",(saving?colors.ink:0xffeeebf8),236,12);
        canvas.rounded(240,h-100,w-256,30,4,focus==NAME?(saving?colors.selection:0xff443454):(saving?colors.field:0xff14121e));
        if(focus==NAME)draw_name();
        else canvas.text(name_text_x,h-93,filename,(saving?colors.ink:0xffeeebf8),w-26,12);
        if(saving&&primary){
            char label[48]="Format   ";native_copy(label+9,39,selected_format());
            native_copy(label+native_length(label),24,"   (switch)");
            draw_button(154,h-58,180,label);
        }else draw_button(154,h-58,180,folder_only?"Folders only":text_only?"Text files (*.txt)":"All files (*.*)");
        draw_button(w-200,h-58,86,folder_only?"Select folder":saving?"Save":"Open",saving);draw_button(w-102,h-58,86,"Cancel");
        canvas.text(152,h-20,hovered_navigation>=0?navigation[hovered_navigation].hint:message,(saving?colors.muted:0xffb9aecb),w-12,12);
        // The compositor keeps its last complete snapshot until all rows,
        // including the scrollbar and caret, can be published together.
        switch(focus){
        case LIST:native_focus_ring(canvas,146,93,w-156,visible()*30+6);break;
        case NAME:native_focus_ring(canvas,240,h-100,w-256,30);break;
        case ADDRESS:native_focus_ring(canvas,104,14,w-120,30);break;
        case FORMAT:native_focus_ring(canvas,154,h-58,180,30);break;
        case CONFIRM:native_focus_ring(canvas,w-200,h-58,86,30);break;
        case DISMISS:native_focus_ring(canvas,w-102,h-58,86,30);break;
        case PLACE:native_focus_ring(canvas,8,100+40*place,126,36);break;
        }
        dirty=(int64_t)native_call(222,window)<0;
    }
    Result event(const NativeEvent& e,unsigned frame){
        if(e.type==3){int next=-1;for(int i=0;i<2;++i)if(navigation[i].hit(e.x,e.y))next=i;
            if(next==0&&equal(directory,"/"))next=-1;
            if(next!=hovered_navigation){hovered_navigation=next;dirty=true;}return WAIT;}
        if(e.type==1){name_input.cursor.reset(frame);address_input.cursor.reset(frame);dirty=true;}
        if(e.type==7)return CANCEL;
        if(e.type==8){if(native_accept_resize(window,canvas)){bound_scroll();dirty=true;}return WAIT;}
        const char* places[]={"/home","/home/Applications","/","/mnt"};
        if(e.type==5){uint32_t key=e.key;
            if(key==27)return CANCEL;
            if((e.mods&1)&&(key=='l'||key=='L')){focus=ADDRESS;replace_input=true;address_input.cursor.reset(frame);dirty=true;return WAIT;}
            if((e.mods&1)&&(key=='r'||key=='R')){navigate(directory);return WAIT;}
            if((e.mods&4)&&key==0x1041){navigate("..");return WAIT;}
            if(key=='\t'){
                Focus order[]={ADDRESS,PLACE,LIST,NAME,FORMAT,CONFIRM,DISMISS};
                int i=0;while(order[i]!=focus)++i;
                do{i=(i+((e.mods&2)?6:1))%7;}while(order[i]==FORMAT&&folder_only);
                focus=order[i];replace_input=true;
                if(focus==LIST&&selected>=0)select(selected);
                name_input.cursor.reset(frame);address_input.cursor.reset(frame);dirty=true;return WAIT;}
            if(focus==PLACE&&(key==0x1041||key==0x1042)){
                place=(place+(key==0x1041?3:1))%4;dirty=true;return WAIT;
            }
            if(key=='\n'||key=='\r'||key==' '){
                if(focus==PLACE){if(navigate(places[place]))focus=LIST;return WAIT;}
                if(focus==DISMISS)return CANCEL;
                if(focus==CONFIRM)return submit(folder_only);
                if(focus==FORMAT){
                    if(saving&&primary)change_format();
                    else{text_only=!text_only;navigate(directory);}
                    return WAIT;
                }
                if(focus==LIST&&key==' '&&selected>=0)return submit();
            }
            if(focus>ADDRESS)return WAIT;
            if(key=='\n'||key=='\r')return submit(folder_only&&(e.mods&1));
            if(focus==LIST){if(key==0x1041)select(selected<0?0:selected-1);else if(key==0x1042)select(selected+1);else if(key==8)navigate("..");return WAIT;}
            char* buffer=focus==NAME?filename:address;
            NativeTextInput& input=focus==NAME?name_input:address_input;
            if((e.mods&1)&&(key=='v'||key=='V')){
                char pasted[256];int64_t size=native_clipboard_get(pasted,sizeof(pasted));
                if(size<0){tell("Clipboard text is too long or unavailable.");return WAIT;}
                for(int64_t i=0;i<size;++i)if((unsigned char)pasted[i]<32){tell("Paste a single file or folder path.");return WAIT;}
                if(!input.insert(buffer,256,pasted,(unsigned)size,replace_input,frame))tell("The pasted path is too long.");
                else dirty=true;
                return WAIT;
            }
            if(input.key(buffer,256,key,replace_input,frame,e.mods))dirty=true;
            return WAIT;
        }
        if(e.type==4){
            if(!hit(e.x,e.y,148,96,canvas.w-148,visible()*30))return WAIT;
            int64_t next=(int64_t)scroll-e.delta;
            int maximum=count>visible()?count-visible():0;
            int top=next<0?0:next>maximum?maximum:(int)next;
            if(top!=scroll){
                scroll=top;
                last_click=-1;
                dirty=true;
            }
            return WAIT;
        }
        if(e.type!=1||e.key!=1)return WAIT;
        int x=e.x,y=e.y,w=canvas.w,h=canvas.h;
        if(hit(x,y,w-102,h-58,86,30))return CANCEL;
        if(hit(x,y,w-200,h-58,86,30))return submit(folder_only);
        if(hit(x,y,154,h-58,180,30)){if(saving&&primary){change_format();return WAIT;}if(!folder_only){text_only=!text_only;navigate(directory);}return WAIT;}
        if(navigation[0].hit(x,y)){if(!equal(directory,"/"))navigate("..");return WAIT;}
        if(navigation[1].hit(x,y)){navigate(directory);return WAIT;}
        if(hit(x,y,104,14,w-120,30)){
            int offset=(x<w-28?x:w-29)-address_text_x;
            address_input.click(address,replace_input,offset,12,frame,focus==ADDRESS,e.mods);
            focus=ADDRESS;return WAIT;}
        if(hit(x,y,240,h-100,w-256,30)){
            int offset=(x<w-26?x:w-27)-name_text_x;
            name_input.click(filename,replace_input,offset,12,frame,focus==NAME,e.mods);
            focus=NAME;return WAIT;}
        for(int i=0;i<4;++i)if(hit(x,y,8,100+i*40,126,36)){navigate(places[i]);return WAIT;}
        if(hit(x,y,148,96,w-164,visible()*30)){int index=scroll+(y-96)/30;if(index<count){
            bool twice=last_click==index&&frame-last_frame<=30;select(index);focus=LIST;last_click=index;last_frame=frame;
            if(twice){last_click=-1;return submit();}}}
        return WAIT;
    }
};
#endif
