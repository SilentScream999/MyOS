#ifndef WYZAR_EXPLORER_PREFERENCES_H
#define WYZAR_EXPLORER_PREFERENCES_H
#include "native_file_dialog.h"
// A small versioned, atomically replaced user configuration. Parse into a
// temporary model; malformed or partial input must never partially apply.
struct ExplorerPreferences {
    struct Association {char extension[32]{},application[256]{};};
    unsigned sort=0;bool descending=false,hidden=false,icons=false;
    unsigned icon_size=1;
    unsigned count=0;Association associations[32]{};
    static constexpr const char* path="/home/.explorer-settings";
    static constexpr unsigned capacity=10000;
    static bool equal(const char* a,const char* b){return NativeFileDialog::equal(a,b);}
    static bool extension(const char* name,char* out){
        const char* leaf=name,*dot=nullptr;for(const char* p=name;*p;++p){if(*p=='/'){leaf=p+1;dot=nullptr;}else if(*p=='.')dot=p;}
        if(!dot||dot==leaf||!dot[1]||native_length(dot)>=32)return false;
        unsigned i=0;for(;dot[i];++i){unsigned c=(unsigned char)dot[i];if(c>='A'&&c<='Z')c+=32;
            if(i&&!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'))return false;out[i]=(char)c;}out[i]=0;
        return !equal(out,".wiz")&&!equal(out,".elf");
    }
    int find(const char* ext)const{for(unsigned i=0;i<count;++i)if(equal(ext,associations[i].extension))return i;return -1;}
    const char* application(const char* name)const{char ext[32];if(!extension(name,ext))return nullptr;int at=find(ext);return at<0?nullptr:associations[at].application;}
    bool set(const char* ext,const char* application){
        char sample[40],canonical[32];native_copy(sample,sizeof(sample),"file");unsigned n=native_length(sample),m=native_length(ext);
        if(n+m>=sizeof(sample))return false;memcpy(sample+n,ext,m+1);
        if(!extension(sample,canonical)||!equal(ext,canonical))return false;
        int at=find(ext);
        if(!application||!application[0]){if(at>=0){--count;associations[at]=associations[count];associations[count]={};}return true;}
        char normalized[256];if(application[0]!='/'||!NativeFileDialog::absolute("/",application,normalized)||!equal(application,normalized))return false;
        for(const unsigned char* p=(const unsigned char*)application;*p;++p)if(*p<32||*p==127)return false;
        unsigned length=native_length(application);if(length<4||(!equal(application+length-4,".wiz")&&!equal(application+length-4,".elf")))return false;
        if(at<0){if(count==32)return false;at=(int)count++;}
        native_copy(associations[at].extension,32,ext);native_copy(associations[at].application,256,application);return true;
    }
    bool parse(const char* text,unsigned length){
        ExplorerPreferences next;const char* header="WYZAR-EXPLORER-1\nview=";unsigned h=native_length(header);
        if(length<h+6)return false;for(unsigned i=0;i<h;++i)if(text[i]!=header[i])return false;
        if(text[h]<'0'||text[h]>'3'||text[h+1]!=','||text[h+2]<'0'||text[h+2]>'1'||text[h+3]!=','||text[h+4]<'0'||text[h+4]>'1'||text[h+5]!='\n')return false;
        next.sort=text[h]-'0';next.descending=text[h+2]=='1';next.hidden=text[h+4]=='1';unsigned at=h+6;
        if(at+7<=length&&text[at]=='m'){
            const char* mode="mode=";for(unsigned i=0;i<5;++i)if(text[at+i]!=mode[i])return false;
            if((text[at+5]!='0'&&text[at+5]!='1')||text[at+6]!='\n')return false;
            next.icons=text[at+5]=='1';at+=7;
        }
        if(at+7<=length&&text[at]=='s'){
            const char* prefix="size=";for(unsigned i=0;i<5;++i)if(text[at+i]!=prefix[i])return false;
            if(text[at+5]<'0'||text[at+5]>'3'||text[at+6]!='\n')return false;
            next.icon_size=text[at+5]-'0';at+=7;
        }
        while(at<length){char ext[32],app[256];unsigned n=0;
            while(at<length&&text[at]!='\t'){if(text[at]=='\n'||!text[at]||n==31)return false;ext[n++]=text[at++];}ext[n]=0;
            if(at==length)return false;++at;n=0;
            while(at<length&&text[at]!='\n'){if(!text[at]||n==255)return false;app[n++]=text[at++];}app[n]=0;
            if(at==length||!n||next.find(ext)>=0||!next.set(ext,app))return false;++at;
        }
        *this=next;return true;
    }
    bool encode(char* out,unsigned size)const{
        unsigned used=0;auto add=[&](const char* s){unsigned n=native_length(s);if(n>=size-used)return false;memcpy(out+used,s,n);used+=n;out[used]=0;return true;};
        if(!size)return false;out[0]=0;char view[]={(char)('0'+sort),',',descending?'1':'0',',',hidden?'1':'0','\n',0};
        if(sort>3||!add("WYZAR-EXPLORER-1\nview=")||!add(view))return false;
        if(!add(icons?"mode=1\n":"mode=0\n"))return false;
        char size_line[]={'s','i','z','e','=',(char)('0'+icon_size),'\n',0};
        if(icon_size>3||!add(size_line))return false;
        for(unsigned i=0;i<count;++i)if(!add(associations[i].extension)||!add("\t")||!add(associations[i].application)||!add("\n"))return false;
        return true;
    }
    bool load(){
        file_info info{};if(sys_stat(path,&info)!=0){*this={};return true;}
        if(info.type!=1||info.size>=capacity)return false;char text[capacity];unsigned used=0;
        int64_t fd=(int64_t)sys_open(path,0);if(fd<0)return false;
        while(used<info.size){uint64_t n=sys_read(fd,text+used,info.size-used);if(!n||n>info.size-used){sys_close(fd);return false;}used+=(unsigned)n;}
        sys_close(fd);return parse(text,used);
    }
    bool save()const{char text[capacity];if(!encode(text,sizeof(text)))return false;return sys_replace(path,text,native_length(text))==0;}
};
#endif
