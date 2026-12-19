#include "user/browser/content.h"
#include "user/browser/example.h"
#include "user/browser/script.h"
#include <cstdio>
#include <cstring>
#include <cassert>
#include <initializer_list>
static reader::Document doc;
static reader::Layout layout;
static void load(const char* html,int result=1,bool scripts=true){
    int got=reader::construct(doc,html,strlen(html),scripts);
    if(got!=result)fprintf(stderr,"status %d, expected %d, title %.40s, body %.80s\n",got,result,doc.title,doc.body);
    assert(got==result);
    assert(reader::validate(doc));
}
int main(){
    reader::LoadFrame loadFrame{};
    reader::Request request{};
    assert(reader::encodeLoad(loadFrame,{512*1024,1,1}));
    assert(reader::decodeLoad(loadFrame,request)&&request.length==512*1024&&request.interactive);
    assert(!reader::encodeLoad(loadFrame,{512*1024+1,1,1}));
    assert(!reader::encodeLoad(loadFrame,{1,0,1}));
    for(unsigned offset : {0u,2u,8u,16u,23u,27u,31u}){
        auto malformed=loadFrame;
        malformed.bytes[offset]=0xff;
        assert(!reader::decodeLoad(malformed,request));
    }
    reader::LayoutFrame layoutFrame{};
    reader::Response reply{};
    assert(reader::encodeLayout(layoutFrame,{reader::Scripted,1,2,3,0,1,100,"test"}));
    assert(reader::decodeLayout(layoutFrame,reply)&&reply.valid(doc));
    assert(reply.bytes==2&&reply.links==3&&reply.delay==100&&!strcmp(reply.title,"test"));
    for(unsigned offset : {0u,2u,8u,16u,175u}){
        auto malformed=layoutFrame;
        malformed.bytes[offset]=0xff;
        assert(!reader::decodeLayout(malformed,reply));
    }
    reader::EventFrame frame{};
    reader::PageEvent event{};
    assert(reader::encodeEvent(frame,{17,605}));
    assert(reader::decodeEvent(frame,event)&&event.target==17&&event.elapsed==605);
    for(unsigned offset : {0u,2u,8u,19u,23u}){
        auto malformed=frame;
        malformed.bytes[offset]=0xff;
        assert(!reader::decodeEvent(malformed,event));
    }
    assert(!reader::encodeEvent(frame,{8192,0}));
    assert(reader::encodeEvent(frame,{0,60000}));
    assert(reader::decodeEvent(frame,event)&&!event.target&&event.elapsed==60000);
    frame.bytes[16]=1;
    assert(!reader::decodeEvent(frame,event));
    load(examplePage,2);
    assert(!strcmp(doc.title,"Browser lab"));
    assert(strstr(doc.body,"3 + 5 + 8 + 13 + 21 = 50"));
    assert(strstr(doc.body,"added this line"));
    bool found=false;
    for(unsigned i=0;i<doc.num;++i)if(doc.runs[i].format.color==0xff007566){
        found=true;assert(doc.runs[i].size==24);
    }
    assert(found);
    unsigned target=0;
    for(unsigned i=0;i<doc.num;++i)if(reader::action(doc.runs[i].link))
        target=doc.runs[i].link-reader::ActionBase;
    assert(target&&reader::listening()&&script_delay()==reader::Idle);
    assert(reader::update(doc,{8192,0})==reader::Failed);
    assert(reader::update(doc,{target,10})==reader::Scripted);
    assert(strstr(doc.body,"34 = 84")&&script_delay()==650);
    assert(reader::update(doc,{0,649})==reader::Scripted&&script_delay()==1);
    assert(reader::update(doc,{0,1})==reader::Scripted&&script_delay()==reader::Idle);
    found=false;
    for(unsigned i=0;i<doc.num;++i)found|=doc.runs[i].format.color==0xff1a6596;
    assert(found&&reader::validate(doc));
    load("<p id=x></p><script>const x=document.querySelector('#x');"
         "let t=setTimeout(()=>x.textContent='cancel',0);clearTimeout(t);"
         "document.addEventListener('DOMContentLoaded',()=>{x.textContent='D';queueMicrotask(()=>x.textContent+='C')});"
         "window.addEventListener('load',()=>{x.textContent+='L'});"
         "setTimeout(()=>queueMicrotask(()=>x.textContent+='M'),20);</script>",2);
    assert(!strcmp(doc.body,"DCL")&&script_delay()==20);
    assert(reader::update(doc,{0,20})==reader::Scripted&&!strcmp(doc.body,"DCLM"));
    assert(!reader::listening());
    load("<script>setTimeout(()=>{while(true){}},0)</script>",2);
    assert(reader::update(doc,{0,0})==reader::ScriptStopped);
    load("<script>function spin(){queueMicrotask(spin)} spin()</script>",3);
    load("<style>.right{width:50%;text-align:right}</style><p class='left\tright'>ab</p>");
    layout.build(doc,401,[](int,char){return 10;},nullptr,reader_box_width);
    assert(layout.count==1&&layout.pieces[0].x==181);
    assert(reader_box_width(200,30,400,0,0,0,0,0)==170);
    load("<div style='padding-left:30px;padding-right:20px;text-align:center'>ab</div>");
    layout.build(doc,200,[](int,char){return 10;},nullptr,reader_box_width);
    assert(layout.count==1&&layout.pieces[0].x==95);
    assert(reader_box_width(200,15,0,10,20,0,0,0)==155);
    load("<style>#first{width:80%;max-width:120px;box-sizing:border-box;padding:10px;"
         "text-align:right}</style><a id=first ID=second href='/a' HREF='/b' "
         "style='color:blue' STYLE='color:red'>ab</a>");
    layout.build(doc,200,[](int,char){return 10;},nullptr,reader_box_width);
    assert(layout.count==1&&layout.pieces[0].x==90&&layout.pieces[0].color==0xff0000ff);
    assert(layout.hit(99,1)==1&&!strcmp(doc.links+1,"/a"));
    assert(reader_box_width(400,0,50,0,0,-5000,100,0)==200);
    assert(reader_box_width(400,0,0,0,0,0,-7500,0)==300);
    doc.runs[0].format.borderPadding=21;
    assert(!reader::validate(doc));
    assert(reader_has_class("X\\tY","X")==0);
    assert(reader_has_class("X\tY","Y")&&!reader_has_class("X\tY","y"));
    reader::Response bad{reader::Static,0,0,0,0,1,reader::Idle,{}};
    assert(!bad.valid(doc));
    bad.status=reader::Scripted;bad.delay=reader::Idle+1;
    assert(!bad.valid(doc));
    load("<style>div {CoLoR:ReD} #who{font-size:22px} .b {font-size:10px;display:block;} "
         ".hide{display:none}</style><body><div><p class='a b' id=who>abc"
         "<span class=hide>BAD</span><span hidden>BAD</span></p></div></body>");
    assert(!strcmp(doc.body,"abc"));
    assert(doc.runs[0].format.color==0xffff0000&&doc.runs[0].size==22);
    load("<style>p{width:100px;text-align:center;font-size:16px;margin-left:12px;line-height:35px}</style>"
         "<p><a href='/test'>abcd</a></p><p>another</p>");
    layout.build(doc,500,[](int,char){return 10;});
    assert(layout.count==2&&layout.pieces[0].x==42&&layout.pieces[1].y>=35);
    assert(layout.hit(45,2)==1&&layout.hit(5,2)==0);
    doc.runs[0].start++;assert(!reader::validate(doc));doc.runs[0].start--;
    doc.runs[0].link=999999;assert(!reader::validate(doc));doc.runs[0].link=1;
    doc.body[0]=(char)0x80;assert(!reader::validate(doc));
    const char* script="<p id=x>before</p><script>document.querySelector('#x').textContent='after'</script>";
    load(script,reader::ScriptAvailable,false);assert(!strcmp(doc.body,"before"));
    load(script,2);assert(!strcmp(doc.body,"after"));
    load("<script src='x'>throw 1</script><script type='application/json'>bad</script>"
         "<template><script>throw 2</script></template>visible");
    assert(!strcmp(doc.body,"visible"));
    load("<meta http-equiv=Content-Security-Policy><script>throw 3</script>ok");
    load("<body><p>one<p>two<script>while(true){}</script></body>",3);
    assert(strstr(doc.body,"one")&&strstr(doc.body,"two"));
    load("<script>let el=document.createElement('p');el.style.fontSize='21px';"
         "el.style.color='#123';el.textContent='Implicit body';document.body.appendChild(el)</script>",2);
    assert(!strcmp(doc.body,"Implicit body")&&doc.runs[0].size==21&&doc.runs[0].format.color==0xff112233);
    load("<script>let x = ;</script>still readable",3);
    assert(strstr(doc.body,"still readable"));
    load("<body><h1>Hi</h1><script>let p=document.createElement('p');"
         "p.textContent=document.querySelector('h1').textContent+Math.sqrt(16);"
         "document.body.appendChild(p)</script></body>",2);
    assert(strstr(doc.body,"Hi4"));
#ifdef TEST_SOURCE_JSC
    load("<p id=x></p><script>document.querySelector('#x').textContent="
         "new Intl.NumberFormat('en-US').format(1234567)+' '+'e\\u0301'.normalize().length</script>",2);
    assert(!strcmp(doc.body,"1,234,567 1"));
#endif
    load(R"HTML(<style>.highlight{color:blue!important;padding:1px 8px 3px 12px}
             #answer{color:red; ignored:fn(foo;color:green!important;bar)}</style>
             <div id=outer><button id=btn>Go</button></div>
             <script>
             const outer=document.querySelector('#outer'), btn=outer.firstElementChild;
             const p=document.createElement('p');
             p.id='answer'; p.className='a b'; p.classList.remove('a');
             p.classList.add('highlight'); p.style.color='purple';
             if (!p.classList.contains('highlight') || p.classList.length!==2) throw 1;
             p.textContent='ready'; outer.appendChild(p);
             if (p.parentElement!==outer || btn.nextElementSibling!==p || outer.querySelector('.b')!==p) throw 2;
             const child=document.createElement('div');
             child.appendChild(p); outer.appendChild(child);
             try { p.appendChild(outer); throw 'cycle'; } catch(e) { if(e==='cycle') throw e; }
             btn.onclick=()=>{p.textContent='clicked'};
             outer.addEventListener('click',e=>{
                 if(e.target!==btn||e.currentTarget!==outer)throw 3;
                 let count=0;
                 const timer=setInterval(()=>{p.textContent='tick'+(++count);
                     if(count===2){clearInterval(timer);child.remove();outer.appendChild(p)}},20);
             },{once:true});
             </script>)HTML",2);
    assert(doc.num==2&&doc.runs[1].format.color==0xff0000ff);
    assert(doc.runs[1].format.paddingStart==12&&doc.runs[1].format.paddingEnd==8);
    target=doc.runs[0].link-reader::ActionBase;
    assert(reader::update(doc,{target,1})==reader::Scripted&&script_delay()==20);
    assert(reader::update(doc,{0,20})==reader::Scripted&&strstr(doc.body,"tick1"));
    assert(reader::update(doc,{0,20})==reader::Scripted&&strstr(doc.body,"tick2"));
    assert(reader::update(doc,{target,1})==reader::Scripted&&script_delay()==reader::Idle);
    assert(strstr(doc.body,"clicked"));
    load("<table><td>one<td>two<tr><td>three</table><script>"
         "const group=document.querySelector('table').firstElementChild;"
         "if(group.tagName!=='TBODY'||group.firstElementChild.nextElementSibling.textContent!=='three'"
         "||group.firstElementChild.firstElementChild.nextElementSibling.textContent!=='two')throw 1;"
         "</script>",2);
    load("<div id=box><style>p{color:#a11234}</style></div><p>visible</p>"
         "<script>document.getElementById('box').remove()</script>",2);
    assert(doc.num==1&&doc.runs[0].format.color!=0xffa11234);
    char deep[2048]={};
    for(unsigned i=0;i<47;++i)strcat(deep,"<div>");
    strcat(deep,"</div></div><script>let x=document.body;while(x.firstElementChild)x=x.firstElementChild;"
                "try{x.appendChild(document.createElement('p'));throw 'depth'}catch(e){if(e==='depth')throw e}"
                "</script>");
    load(deep,2);
    deep[0]=0;
    for(unsigned i=0;i<60;++i)strcat(deep,"<div>");
    strcat(deep,"deep text<script>throw 1</script>");
    load(deep);
    assert(doc.limited&&!strcmp(doc.body,"deep text"));
    stop_scripts();
    puts("PASS: events, timers, microtasks, DOM mutation, script limits, CSS cascade, layout, IPC validation and link hit tests");
}
