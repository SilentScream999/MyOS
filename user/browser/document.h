#pragma once
#include "tokens.h"
#include "user/tls/http.h"

namespace reader {
inline unsigned len(const char* s){unsigned n=0;while(s[n])++n;return n;}
inline bool is(const char* a,const char* b){return native_https::equal(a,len(a),b);}

// Token consumer for the native reader. No scripts, styles, downloads or forms.
// Runs and link targets use offsets so no pointer outlives a parser callback.
struct Document {
    struct Run {unsigned start,count,link; int size,gap;bool preserve;};
    Run runs[4096];
    char body[192*1024],links[96*1024],title[128];
    unsigned used,num,linkUsed,titleUsed,link;
    int size,gap;
    bool space,inTitle,pre,limited;
    const char* skip;
    void clear(){
        used=num=linkUsed=titleUsed=link=0;
        size=16;gap=0;space=inTitle=pre=limited=false;skip=nullptr;
        title[0]=body[0]=links[0]=0;
    }
    void line(int amount){
        if(amount>gap)gap=amount;
        space=false;
    }
    void add(char c){
        if(inTitle){
            if(titleUsed+1<sizeof(title)&&!(c==' '&&(!titleUsed||title[titleUsed-1]==' '))){
                title[titleUsed++]=c;title[titleUsed]=0;
            }
            return;
        }
        if(used+1>=sizeof(body)){limited=true;return;}
        if(!num||gap||runs[num-1].link!=link||runs[num-1].size!=size){
            if(num>=4096){limited=true;return;}
            runs[num++]={used,0,link,size,gap,pre};gap=0;
        }
        body[used++]=c;body[used]=0;
        ++runs[num-1].count;
    }
    void text(const char* p,int n){
        if(skip)return;
        for(int i=0;i<n&&!limited;++i){
            unsigned c=(unsigned char)p[i];
            // The current system atlas covers printable ASCII only.
            if(c>=128){
                unsigned need=c<192?0:c<224?1:c<240?2:3;
                c&=need==1?31:need==2?15:7;
                while(need&&i+1<n&&(p[i+1]&192)==128){c=c*64+(p[++i]&63);--need;}
                c=need?'?':c==160?' ':c==0x2018||c==0x2019?'\'':c==0x201c||c==0x201d?'"':
                    c==0x2013||c==0x2014?'-':'?';
            }
            if(c<=32||c==127){
                if(inTitle)add(' ');
                else if(pre&&c=='\n')line(gap&&gap<96?gap+24:2);
                else if(pre&&c==' ')add(' ');
                else if(used&&!gap)space=true;
                continue;
            }
            if(space&&!inTitle){add(' ');space=false;}
            add((char)c);
        }
    }
    void tag(const char* name,const char* href,const char* alt,bool end){
        if(skip){if(end&&is(name,skip))skip=nullptr;return;}
        if(is(name,"title")){inTitle=!end;return;}
        if(inTitle)return;
        if(!end){
            for(auto t:hidden)if(is(name,t)){skip=t;return;}
        }
        if(is(name,"a")){
            link=0;
            if(!end&&href&&href[0]&&href[0]!='#'){
                unsigned n=len(href);
                if(n<=2048&&n+2<sizeof(links)-linkUsed){
                    link=linkUsed+1;
                    native_https::copy(links+link,sizeof(links)-link,href,n);
                    linkUsed=link+n;
                }
            }
        }else if(is(name,"img")&&!end&&alt&&*alt){
            text("[",1);text(alt,len(alt));text("]",1);
        }else if(name[0]=='h'&&name[1]>='1'&&name[1]<='6'&&!name[2]){
            line(end?10:20);
            size=end?16:name[1]=='1'?28:name[1]=='2'?24:18;
        }else if(is(name,"pre")){
            pre=!end;line(10);
        }else if(is(name,"dt")||is(name,"dd")){
            line(is(name,"dt")&&!end?12:3);
        }else if(is(name,"li")){
            line(4);if(!end)text("- ",2);
        }else if(is(name,"td")||is(name,"th")){
            if(end)space=true;
        }else if(is(name,"div")||is(name,"tr")||is(name,"br")||is(name,"header")||is(name,"footer")){
            line(3);
        }else if(is(name,"p")||is(name,"article")||is(name,"section")||is(name,"blockquote")||
                 is(name,"hr")||is(name,"ul")||is(name,"ol"))line(12);
    }
    static constexpr const char* hidden[]={"script","style","template","svg","iframe","object"};
    bool load(const char* data,unsigned length,bool plain=false){
        clear();
        if(plain){pre=true;text(data,length);return true;}
        ReaderSink sink{this,
            [](void* self,const char* tag,const char* href,const char* alt,int end){
                ((Document*)self)->tag(tag,href,alt,end);
            },
            [](void* self,const char* p,int n){((Document*)self)->text(p,n);}};
        return reader_parse(data,length,&sink)!=0;
    }
};

// Split on word boundaries where possible, and break long URLs by glyph.
// Paint and hit testing consume the same fragments.
struct Layout {
    struct Piece {unsigned start,count,link;int x,y,width,size;};
    Piece pieces[8192];
    unsigned count;
    int height;
    bool limited;
    template<class Advance> void build(const Document& d,int width,Advance advance){
        int x=0,y=0,row=0;
        count=0;limited=false;
        for(unsigned i=0;i<d.num;++i){
            const auto& r=d.runs[i];
            if(r.gap&&row){x=0;y+=row+r.gap;row=0;}
            const unsigned end=r.start+r.count;
            for(unsigned p=r.start;p<end;){
                if(!x&&!r.preserve)while(p<end&&d.body[p]==' ')++p;
                if(p==end)break;
                unsigned q=p,split=p;
                int w=0,prior=0;
                while(q<end&&q-p<255){
                    if(d.body[q]==' '){split=q;prior=w;}
                    int a=advance(r.size,d.body[q]);
                    if(x+w+a>width)break;
                    w+=a;++q;
                }
                if(q<end){
                    if(split>p){q=split;w=prior;}
                    else if(x){x=0;y+=row;row=0;continue;}
                    else if(q==p){w=advance(r.size,d.body[p]);++q;}
                }
                if(count==8192){limited=true;height=y+row;return;}
                pieces[count++]={p,q-p,r.link,x,y,w,r.size};
                if(row<r.size+8)row=r.size+8;
                p=q;x+=w;
                if(p<end){y+=row;x=row=0;}
            }
        }
        height=y+row;
    }
    unsigned hit(int x,int y)const{
        for(unsigned i=0;i<count;++i){
            auto& f=pieces[i];
            if(f.y>y)break;
            if(f.link&&y<f.y+f.size+6&&x>=f.x&&x<f.x+f.width)return f.link;
        }
        return 0;
    }
};
}
