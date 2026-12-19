#pragma once
#include "tokens.h"
#include "user/tls/http.h"

namespace reader {
inline unsigned len(const char* s){unsigned n=0;while(s[n])++n;return n;}
inline bool is(const char* a,const char* b){return native_https::equal(a,len(a),b);}

// Pointer-free style passed from the content process to line layout.
struct Format {
    unsigned color;
    unsigned short inset,paddingStart,paddingEnd;
    short width,minWidth,maxWidth;
    unsigned char align,leading;
    unsigned short borderPadding;
    bool operator==(const Format&) const = default;
};
// Text runs are also the output of the content process.
// Runs and link targets use offsets so no pointer outlives a parser callback.
struct Document {
    struct Run {unsigned start,count,link; int size,gap;unsigned preserve;Format format;};
    Format format;
    Run runs[4096];
    char body[192*1024],links[96*1024],title[128];
    unsigned used,num,linkUsed,titleUsed,link;
    int size,gap;
    bool space,inTitle,pre,limited;
    const char* skip;
    void clear(){
        used=num=linkUsed=titleUsed=link=0;
        format={};size=16;gap=0;space=inTitle=pre=limited=false;skip=nullptr;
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
        if(!num||gap||runs[num-1].link!=link||runs[num-1].size!=size||runs[num-1].preserve!=pre||!(runs[num-1].format==format)){
            if(num>=4096){limited=true;return;}
            runs[num++]={used,0,link,size,gap,pre,format};gap=0;
        }
        body[used++]=c;body[used]=0;
        ++runs[num-1].count;
    }
    void text(const char* p,int n){
        if(skip)return;
        for(int i=0;i<n&&!limited;++i){
            unsigned c=(unsigned char)p[i];
            // Keep validated UTF-8 intact in page runs. Tab captions still
            // use the system ASCII atlas. Never commit a partial code point.
            if(c>=128){
                int bytes=c<194?0:c<224?2:c<240?3:c<=244?4:0;
                unsigned cp=c&(bytes==2?31:bytes==3?15:7);
                bool ok=bytes&&bytes<=n-i;
                for(int j=1;ok&&j<bytes;++j){
                    ok=(p[i+j]&192)==128;
                    cp=(cp<<6)|(p[i+j]&63);
                }
                if(!ok||(bytes==3&&cp<2048)||(bytes==4&&cp<65536)||
                   (cp>=0xd800&&cp<=0xdfff)||cp>0x10ffff)c='?';
                else{
                    const char* start=p+i;
                    i+=bytes-1;
                    if(cp<=160)c=' ';
                    else if(inTitle)c='?';
                    else{
                        if(space){add(' ');space=false;}
                        if(used+bytes>=sizeof(body)){limited=true;return;}
                        for(int j=0;j<bytes;++j)add(start[j]);
                        continue;
                    }
                }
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
    struct Piece {unsigned start,count,link;int x,y,width,size;unsigned color;};
    Piece pieces[8192];
    unsigned count;
    int height;
    bool limited;
    using Shape=int (*)(int,const char*,unsigned,int*);
    using BoxWidth=int (*)(int,int,int,int,int,int,int,int);
    template<class Advance> void build(const Document& d,int width,Advance advance,Shape shape=nullptr,BoxWidth measure=nullptr){
        int x=0,y=0,row=0;
        count=0;limited=false;
        unsigned first=0;
        int inset=0,available=width,alignment=0;
        auto flush=[&](int gap){
            int extra=available>x?available-x:0;
            int shift=inset+(alignment==1?extra/2:alignment==2?extra:0);
            for(;first<count;++first)pieces[first].x+=shift;
            y+=row+gap;x=row=0;
        };
        for(unsigned i=0;i<d.num;++i){
            const auto& r=d.runs[i];
            if(r.gap&&row)flush(r.gap);
            if(!row){
                int margin=r.format.inset<width/2?r.format.inset:width/2;
                int start=r.format.paddingStart<width/2-margin?r.format.paddingStart:width/2-margin;
                int end=r.format.paddingEnd<width/2?r.format.paddingEnd:width/2;
                inset=margin+start;
                available=width-inset-end;
                if(measure)available=measure(width,margin,r.format.width,start,end,
                    r.format.minWidth,r.format.maxWidth,r.format.borderPadding);
                else if(r.format.width>0&&r.format.width<available)available=r.format.width;
                alignment=r.format.align;
            }
            const unsigned end=r.start+r.count;
            for(unsigned p=r.start;p<end;){
                if(!x&&!r.preserve)while(p<end&&d.body[p]==' ')++p;
                if(p==end)break;
                unsigned q=p,split=p,stop=end-p>255?p+255:end;
                while(stop<end&&stop>p&&(d.body[stop]&192)==128)--stop;
                int widths[255];
                bool shaped=shape&&shape(r.size,d.body+p,stop-p,widths)>=0;
                int w=0,prior=0;
                while(q<stop){
                    if(d.body[q]==' '){split=q;prior=w;}
                    int a=shaped?widths[q-p]:advance(r.size,d.body[q]);
                    if(x+w+a>available&&(x||q>p))break;
                    w+=a;++q;
                    while(q<stop&&(shaped?widths[q-p]<0:(d.body[q]&192)==128))++q;
                }
                if(q<end){
                    if(split>p){q=split;w=prior;}
                    else if(x){flush(0);continue;}
                }
                if(shaped&&q<stop){
                    int exact=shape(r.size,d.body+p,q-p,nullptr);
                    if(exact>=0)w=exact;
                }
                if(count==8192){limited=true;flush(0);height=y;return;}
                pieces[count++]={p,q-p,r.link,x,y,w,r.size,r.format.color};
                int line=r.format.leading>=r.size?r.format.leading:r.size+8;
                if(row<line)row=line;
                p=q;x+=w;
                if(p<end)flush(0);
            }
        }
        flush(0);height=y;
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
