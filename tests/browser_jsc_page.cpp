// Link the actual content engine against the full interpreter, with only
// the bundled Browser Lab fixture as input.
#include "user/browser/content.h"
#include "user/browser/example.h"
#include "user/browser/script.h"
#include <string.h>

extern "C" unsigned jsc_test_page()
{
    using namespace reader;
    static Document document;
    static Layout layout;
    if(construct(document,examplePage,sizeof(examplePage)-1,true)!=Scripted||
       !validate(document)||strcmp(document.title,"Browser lab")||
       !strstr(document.body," = 50"))return 0x201;
    layout.build(document,800,[](int,char){return 8;},nullptr,reader_box_width);
    unsigned target=0;
    for(unsigned i=0;i<layout.count;++i){
        const auto& part=layout.pieces[i];
        if(action(part.link)&&layout.hit(part.x,part.y)==part.link)
            target=part.link-ActionBase;
    }
    if(!target||update(document,{target,10})!=Scripted||
       !validate(document)||!strstr(document.body,"34 = 84")||script_delay()!=650)return 0x202;
    if(update(document,{0,650})!=Scripted||!validate(document)||script_delay()!=Idle)return 0x203;
    bool found=false;
    for(unsigned i=0;i<document.num;++i)
        found|=document.runs[i].format.color==0xff1a6596;
    stop_scripts();
    return found?0:0x204;
}
