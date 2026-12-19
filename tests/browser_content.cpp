#include "user/browser/content.h"
#include "user/browser/example.h"
#include <cstdio>
#include <cstring>
#include <cassert>
static reader::Document doc;
static reader::Layout layout;
static void load(const char* html,int result=1,bool scripts=true){
    int got=reader::construct(doc,html,strlen(html),scripts);
    if(got!=result)fprintf(stderr,"status %d, expected %d, title %.40s, body %.80s\n",got,result,doc.title,doc.body);
    assert(got==result);
    assert(reader::validate(doc));
}
int main(){
    load(examplePage,2);
    assert(!strcmp(doc.title,"Browser lab"));
    assert(strstr(doc.body,"3 + 5 + 8 + 13 + 21 = 50"));
    assert(strstr(doc.body,"added this line"));
    bool found=false;
    for(unsigned i=0;i<doc.num;++i)if(doc.runs[i].format.color==0xff007566){
        found=true;assert(doc.runs[i].size==24);
    }
    assert(found);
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
    char deep[2048]={};
    for(unsigned i=0;i<60;++i)strcat(deep,"<div>");
    strcat(deep,"deep text<script>throw 1</script>");
    load(deep);
    assert(doc.limited&&!strcmp(doc.body,"deep text"));
    puts("PASS: DOM mutation, script limits, CSS cascade, layout, IPC validation and link hit tests");
}
