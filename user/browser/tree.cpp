#include "content.h"
#include "script.h"
#include "style.h"
#include "bindings.h"
extern "C" {
#include <string.h>
}

namespace {
using namespace reader;
using namespace style;
struct Node {
    const char *tag,*data,*id,*classes,*css,*type,*href,*alt;
    unsigned parent,first,last,next;
    bool hidden,external,click;
};
constexpr unsigned MaxNodes=8192,MaxDepth=48;
static Node nodes[MaxNodes];
static char pool[1024*1024],buffer[32769];
static unsigned used,top,last,allocated,work;
static bool stopped,blockScripts,scripted;
static unsigned body;
static Sheet sheet;
static char newTitle[128];
static bool hasTitle,hasListeners;

const char* save(const char* text,unsigned n){
    if(!text)return nullptr;
    if(n>=sizeof(pool)-used){stopped=true;return "";}
    char* out=pool+used;used+=n+1;
    native_https::copy(out,n+1,text,n);
    return out;
}
const char* save(const char* s){return s?save(s,len(s)):nullptr;}
bool attach(unsigned parent,unsigned child){
    auto& n=nodes[parent];
    if(n.last)nodes[n.last].next=child;else n.first=child;
    n.last=child;nodes[child].parent=parent;
    return true;
}
unsigned make(const char* tag,unsigned parent){
    if(allocated+1>=MaxNodes){stopped=true;return 0;}
    unsigned i=++allocated;
    nodes[i]={};
    nodes[i].tag=save(tag);
    if(parent)attach(parent,i);
    return i;
}
bool oneOf(const char* tag,const char* list){
    unsigned n=len(tag);
    while(*list){
        const char* p=list;while(*list&&*list!=' ')++list;
        if((unsigned)(list-p)==n&&!memcmp(tag,p,n))return true;
        if(*list)++list;
    }
    return false;
}
bool match(const Node& n,const char* q){
    if(!n.tag||!*q)return false;
    if(*q=='#')return n.id&&!strcmp(n.id,q+1);
    if(*q=='.')return n.classes&&reader_has_class(n.classes,q+1);
    return is(n.tag,q);
}
unsigned depth(unsigned i){
    unsigned n=0;
    while(i){++n;i=nodes[i].parent;}
    return n;
}
void tag(void*,const char* name,const char* href,const char* alt,int end){
    last=0;
    if(stopped)return;
    if(!end&&is(name,"body")&&!body){
        while(top>1&&!is(nodes[top].tag,"html"))top=nodes[top].parent;
    }
    if(end){
        for(unsigned i=top;i>1;i=nodes[i].parent)
            if(is(nodes[i].tag,name)){top=nodes[i].parent;break;}
        return;
    }
    // Implied paragraph and list-item closures for common omitted end tags.
    if(oneOf(name,"p div section article ul ol h1 h2 h3 h4 h5 h6 li")){
        for(unsigned i=top;i>1;i=nodes[i].parent){
            auto t=nodes[i].tag;
            if(is(t,"p")||(is(name,"li")&&is(t,"li"))){top=nodes[i].parent;break;}
            if(oneOf(t,"ul ol section div article body"))break;
        }
    }
    if(depth(top)>=MaxDepth){stopped=true;return;}
    last=make(name,top);
    if(!last)return;
    if(!body&&is(name,"body"))body=last;
    nodes[last].href=save(href);nodes[last].alt=save(alt);
    if(!oneOf(name,"area base br col embed hr img input link meta param source track wbr"))top=last;
}
void attr(void*,const char* key,const char* value){
    if(!last||stopped)return;
    Node& n=nodes[last];
    if(is(key,"id")&&!n.id)n.id=save(value);
    if(is(key,"class")&&!n.classes)n.classes=save(value);
    if(is(key,"type")&&!n.type)n.type=save(value);
    if(is(key,"style")&&!n.css)n.css=save(value);
    if(is(key,"src"))n.external=true;
    if(is(key,"hidden"))n.hidden=true;
    if(is(n.tag,"meta")&&is(key,"http-equiv")&&is(value,"content-security-policy"))blockScripts=true;
}
void text(void*,const char* p,int size){
    if(stopped||size<=0)return;
    unsigned i=make(nullptr,top);
    if(i)nodes[i].data=save(p,size);
}
bool collect(unsigned i,unsigned& size){
    auto& n=nodes[i];
    if(n.data){
        unsigned length=len(n.data);
        if(length>=sizeof(buffer)-size)return false;
        memcpy(buffer+size,n.data,length);size+=length;
    }
    for(unsigned c=n.first;c;c=nodes[c].next)if(!collect(c,size))return false;
    return true;
}
const char* contents(unsigned i){
    unsigned size=0;
    if(!collect(i,size))return nullptr;
    buffer[size]=0;
    return buffer;
}
unsigned find(unsigned parent,const char* q){
    for(unsigned i=nodes[parent].first;i;i=nodes[i].next){
        if(match(nodes[i],q))return i;
        if(auto j=find(i,q))return j;
    }
    return 0;
}
bool inert(unsigned i){
    for(unsigned p=nodes[i].parent;p>1;p=nodes[p].parent)
        if(oneOf(nodes[p].tag,"template svg object iframe noscript"))return true;
    return false;
}
Values cascade(const Node& n){
    Values v{};
    unsigned rank[Count]{};
    for(unsigned i=0;i<sheet.count;++i){
        const auto& r=sheet.rules[i];
        if(!match(n,r.selector))continue;
        unsigned weight=r.selector[0]=='#'?3:r.selector[0]=='.'?2:1;
        for(unsigned p=0;p<Count;++p)if((r.values.present&(1u<<p))&&weight>=rank[p]){
            rank[p]=weight;v.value[p]=r.values.value[p];v.present|=1u<<p;
        }
    }
    if(n.css)parse_declarations(&v,n.css);
    return v;
}
void emit(unsigned i,Document& out){
    auto& n=nodes[i];
    if(!n.tag){out.text(n.data,len(n.data));return;}
    if(n.hidden||oneOf(n.tag,"head title style script template svg iframe object")||
       (scripted&&is(n.tag,"noscript")))return;
    auto v=cascade(n);
    auto a=v.value;
    if(a[Display]==None)return;
    auto prior=out.format;
    int size=out.size;
    unsigned link=out.link;
    bool pre=out.pre;
    bool heading=n.tag[0]=='h'&&n.tag[1]>='1'&&n.tag[1]<='6'&&!n.tag[2];
    bool block=a[Display]==Block||(!a[Display]&&(heading||oneOf(n.tag,
        "body main header footer section article div p hr pre li ul ol dl dt dd blockquote tr br nav aside figure")));
    int gap=heading?20:oneOf(n.tag,"p ul ol article section pre blockquote dt")?12:3;
    if(block)out.line((v.present&(1<<Margin))?(a[Margin]?a[Margin]:1):gap);
    if(heading)out.size=n.tag[1]=='1'?28:n.tag[1]=='2'?24:18;
    if(a[Size])out.size=a[Size];
    if(a[Color])out.format.color=a[Color];
    if(a[Width]||a[MinWidth]||a[MaxWidth]){
        if(a[Width])out.format.width=a[Width];
        out.format.minWidth=a[MinWidth];
        out.format.maxWidth=a[MaxWidth];
        out.format.borderPadding=a[BoxSizing]?a[PaddingStart]+a[PaddingEnd]:0;
    }
    if(a[Leading])out.format.leading=a[Leading];
    if(a[Inset])out.format.inset+=a[Inset];
    out.format.paddingStart+=a[PaddingStart];
    out.format.paddingEnd+=a[PaddingEnd];
    if(v.present&(1<<Align))out.format.align=a[Align];
    if(is(n.tag,"pre"))out.pre=true;
    if(v.present&(1<<Space))out.pre=a[Space];
    if(is(n.tag,"a")||is(n.tag,"img"))out.tag(n.tag,n.href,n.alt,false);
    if(n.click)out.link=ActionBase+i;
    if(is(n.tag,"li"))out.text("- ",2);
    for(unsigned j=n.first;j&&!out.limited;j=nodes[j].next)emit(j,out);
    if(is(n.tag,"td")||is(n.tag,"th"))out.space=true;
    if(block)out.line(heading?10:gap);
    out.format=prior;out.link=link;out.size=size;out.pre=pre;
}
}

extern "C" int document_op(int op,int id,const char* value,const char** result){
    if(++work>1024||stopped||id<0||(unsigned)id>allocated)return -1;
    if(op==DOM_FIND)return is(value,"body")?body:find(1,value);
    if(op==DOM_CREATE){
        if(!oneOf(value,"p div span h1 h2 h3 ul ol li section article pre strong em br button"))return -1;
        return make(value,0);
    }
    if(!id){
        if(op==DOM_WRITE){
            if(!native_https::copy(newTitle,sizeof(newTitle),value,len(value)))return -1;
            hasTitle=true;return 0;
        }
        if(op!=DOM_READ)return -1;
        *result=hasTitle?newTitle:contents(find(1,"title"));
        return *result?0:-1;
    }
    auto& n=nodes[id];
    if(!n.tag||id==1)return -1;
    if(op==DOM_LISTEN){hasListeners=n.click=true;return 0;}
    if(op==DOM_TAG){*result=n.tag;return 0;}
    if(op==DOM_READ){*result=contents(id);return *result?0:-1;}
    if(op==DOM_STYLE){n.css=save(value);return 0;}
    if(op==DOM_GET_STYLE){*result=n.css?n.css:"";return 0;}
    if(op==DOM_WRITE){
        n.first=n.last=0;
        unsigned child=make(nullptr,id);
        if(!child)return -1;
        nodes[child].data=save(value);return 0;
    }
    if(op==DOM_APPEND){
        unsigned child=0;
        for(auto p=value;*p;p++){
            if(*p<'0'||*p>'9'||(child=child*10+*p-'0')>allocated)return -1;
        }
        if(child<=1||nodes[child].parent||!nodes[child].tag||depth(id)>=MaxDepth)return -1;
        // Only fresh detached elements may be inserted, never an ancestor.
        for(unsigned p=id;p;p=nodes[p].parent)if(p==child)return -1;
        if(nodes[child].first&&nodes[child].first!=nodes[child].last)return -1;
        if(nodes[child].first&&nodes[nodes[child].first].tag)return -1;
        attach(id,child);return 0;
    }
    return -1;
}

namespace reader {
bool listening(){return hasListeners||script_delay()!=Idle;}
static void snapshot(Document& out){
    out.clear();
    sheet.count=0;
    for(unsigned i=2;i<=allocated;++i)
        if(nodes[i].tag&&is(nodes[i].tag,"style")&&!inert(i))parse_stylesheet(&sheet,contents(i));
    auto title=hasTitle?newTitle:contents(find(1,"title"));
    if(title){out.inTitle=true;out.text(title,len(title));out.inTitle=false;}
    emit(1,out);
    out.limited|=stopped;
}
int update(Document& out,PageEvent event){
    if(!scripted||event.target>allocated||(event.target&&!nodes[event.target].click)||
       event.elapsed>60000)return Failed;
    work=0;
    bool ok=dispatch_script(event.target,event.elapsed);
    snapshot(out);
    if(!ok||stopped){stop_scripts();scripted=false;return ScriptStopped;}
    return Scripted;
}
int construct(Document& out,const char* html,unsigned length,bool allowScripts){
    stop_scripts();hasListeners=false;
    allocated=used=work=sheet.count=0;stopped=hasTitle=blockScripts=scripted=false;
    out.clear();
    body=0;
    top=make("#document",0);
    ReaderSink sink{nullptr,tag,text,attr};
    if(!reader_parse(html,length,&sink))return Failed;
    // Fall back inside this same restricted worker if a large document
    // exceeds the tree budget. Never run scripts on a partial tree.
    if(stopped||allocated+1>=MaxNodes){
        if(!out.load(html,length))return Failed;
        out.limited=true;
        return Static;
    }
    // For a fragment, wrap the visible siblings in an implied body.
    if(!body){
        unsigned parent=find(1,"html");
        if(!parent)parent=1;
        body=make("body",0);
        if(!body)return Failed;
        unsigned child=nodes[parent].first;
        nodes[parent].first=nodes[parent].last=0;
        while(child){
            auto next=nodes[child].next;
            nodes[child].next=0;
            auto name=nodes[child].tag;
            attach(name&&oneOf(name,"head title style meta link")?parent:body,child);
            child=next;
        }
        attach(parent,body);
    }
    const char* scripts[16];
    unsigned count=0;
    for(unsigned i=2;i<=allocated;++i){
        auto& n=nodes[i];
        if(!n.tag||!is(n.tag,"script")||n.external||blockScripts||inert(i))continue;
        if(n.type&&*n.type&&!is(n.type,"text/javascript")&&!is(n.type,"application/javascript"))continue;
        auto code=contents(i);
        if(count<16&&code&&*code)scripts[count++]=save(code);
    }
    scripted=allowScripts&&count;
    bool success=!stopped&&(!scripted||run_scripts(scripts,count));
    snapshot(out);
    if(!success||stopped){stop_scripts();scripted=false;return ScriptStopped;}
    return scripted?Scripted:count?ScriptAvailable:Static;
}
}
