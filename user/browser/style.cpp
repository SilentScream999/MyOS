// Use WebCore's CSS syntax tokens. Consume only complete declarations in
// the reader's supported subset. Skip unknown blocks as a unit.
#include "config.h"
#include "CSSTokenizer.h"
#include "CSSParserTokenRange.h"
#include "style.h"
#include "CSSPropertyNames.h"
#include "CSSValueKeywords.h"
#include <wtf/text/CString.h>
using namespace WebCore;
using namespace style;
using Token=CSSParserToken;

static bool white(const Token& t){return CSSTokenizer::isWhitespace(t.type());}
// CSS names are ASCII case-insensitive. Bound the gperf lookup to
// ASCII tokens and preserve the original case of class and ID selectors.
static unsigned identifier(const Token& t,char (&text)[64])
{
    if(t.type()!=IdentToken)return 0;
    auto v=t.value();
    if(v.length()>=sizeof(text))return 0;
    for(unsigned i=0;i<v.length();++i){
        if(!v[i]||v[i]>127)return 0;
        text[i]=toASCIILower(v[i]);
    }
    text[v.length()]=0;
    return v.length();
}
static int color(const Token& token,CSSValueID value)
{
    if(token.type()==IdentToken){
        if(value==CSSValueBlack)return 0xff000000;
        if(value==CSSValueWhite)return 0xffffffff;
        if(value==CSSValueRed)return 0xffff0000;
        if(value==CSSValueBlue)return 0xff0000ff;
        if(value==CSSValueGreen)return 0xff008000;
        if(value==CSSValuePurple)return 0xff800080;
        if(value==CSSValueTeal)return 0xff008080;
    }
    if(token.type()!=HashToken)return 0;
    auto v=token.value();
    if(v.length()!=3&&v.length()!=6)return 0;
    unsigned n=0;
    for(unsigned i=0;i<v.length();++i){
        auto ch=toASCIILower(v[i]);
        if(!isASCIIHexDigit(ch))return 0;
        unsigned digit=ch<='9'?ch-'0':ch-'a'+10;
        n=v.length()==3?n*256+digit*17:n*16+digit;
    }
    return 0xff000000u|n;
}
static void declaration(Values& values,const Token& key,const Token& arg)
{
    char text[64];
    auto length=identifier(key,text);
    if(!length)return;
    auto property=findCSSProperty(text,length);
    if(property==CSSPropertyInvalid)return;
    length=identifier(arg,text);
    auto value=length?findCSSValueKeyword(std::span<const char>(text,length)):CSSValueInvalid;
    auto set=[&](Property p,int v){values.present|=1u<<p;values.value[p]=v;};
    if(property==CSSPropertyColor){
        if(int c=color(arg,value))set(Color,c);
    }else if(property==CSSPropertyDisplay){
        if(value==CSSValueNone)set(Display,None);
        if(value==CSSValueBlock)set(Display,Block);
        if(value==CSSValueInline)set(Display,Inline);
    }else if(property==CSSPropertyTextAlign){
        if(value==CSSValueLeft)set(Align,0);
        if(value==CSSValueCenter)set(Align,1);
        if(value==CSSValueRight)set(Align,2);
    }else if(property==CSSPropertyWhiteSpace){
        if(value==CSSValuePre||value==CSSValuePreWrap)set(Space,1);
        if(value==CSSValueNormal)set(Space,0);
    }else if(property==CSSPropertyBoxSizing){
        if(value==CSSValueBorderBox)set(BoxSizing,1);
        if(value==CSSValueContentBox)set(BoxSizing,0);
    }else if((property==CSSPropertyWidth||property==CSSPropertyMinWidth||property==CSSPropertyMaxWidth)
             &&arg.type()==PercentageToken){
        double percent=arg.numericValue();
        if(percent>0&&percent<=100)set(property==CSSPropertyWidth?Width:
                property==CSSPropertyMinWidth?MinWidth:MaxWidth,-std::max(1,static_cast<int>(percent*100+0.5)));
    }else{
        if(!(arg.type()==DimensionToken&&arg.unitType()==CSSUnitType::CSS_PX)
            &&!(arg.type()==NumberToken&&arg.numericValue()==0))return;
        double px=arg.numericValue();
        if(!(px>=0&&px<=2048))return;
        int n=static_cast<int>(px+0.5);
        if(property==CSSPropertyFontSize&&n)set(Size,std::clamp(n,8,32));
        if(property==CSSPropertyWidth&&n)set(Width,n);
        if(property==CSSPropertyMinWidth&&n)set(MinWidth,n);
        if(property==CSSPropertyMaxWidth&&n)set(MaxWidth,n);
        if(property==CSSPropertyLineHeight)set(Leading,std::min(96,n));
        if(property==CSSPropertyPaddingLeft||property==CSSPropertyPadding)set(PaddingStart,std::min(256,n));
        if(property==CSSPropertyPaddingRight||property==CSSPropertyPadding)set(PaddingEnd,std::min(256,n));
        if(property==CSSPropertyMarginLeft||property==CSSPropertyMargin)set(Inset,std::min(256,n));
        if(property==CSSPropertyMarginTop||property==CSSPropertyMargin)set(Margin,std::min(96,n));
    }
}
// WebCore skips complete functions and nested blocks. In particular, a
// semicolon inside an unsupported function cannot start a new declaration.
static void declarations(Values& result,CSSParserTokenRange range)
{
    while(!range.atEnd()){
        auto start=range;
        while(!range.atEnd()&&range.peek().type()!=SemicolonToken)
            range.consumeComponentValue();
        auto item=start.rangeUntil(range);
        if(!range.atEnd())range.consume();
        item.consumeWhitespace();
        item.trimTrailingWhitespace();
        auto& key=item.consumeIncludingWhitespace();
        if(key.type()!=IdentToken||item.consumeIncludingWhitespace().type()!=ColonToken)continue;
        Values parsed{};
        auto& arg=item.consumeIncludingWhitespace();
        declaration(parsed,key,arg);
        if(!parsed.present)continue;
        char name[64];
        if(identifier(key,name)&&!strcmp(name,"padding")){
            // Expand 1-4 pixel values to the two supported inline edges.
            int edges[4]={parsed.value[PaddingStart]};
            unsigned count=1;
            while(count<4&&!item.atEnd()&&item.peek().type()!=DelimiterToken){
                Values next{};
                declaration(next,key,item.consumeIncludingWhitespace());
                if(!next.present){count=0;break;}
                edges[count++]=next.value[PaddingStart];
            }
            if(!count)continue;
            parsed.value[PaddingStart]=edges[count==4?3:count>1?1:0];
            parsed.value[PaddingEnd]=edges[count>1?1:0];
        }
        bool important=false;
        if(!item.atEnd()){
            auto& bang=item.consumeIncludingWhitespace();
            if(bang.type()!=DelimiterToken||bang.delimiter()!='!'||
               !identifier(item.consumeIncludingWhitespace(),name)||strcmp(name,"important")||!item.atEnd())continue;
            important=true;
        }
        for(unsigned i=0;i<Count;++i){
            unsigned bit=1u<<i;
            if(!(parsed.present&bit)||(!important&&(result.important&bit)))continue;
            result.present|=bit;
            if(important)result.important|=bit;
            result.value[i]=parsed.value[i];
        }
    }
}
static bool selector(Rule& rule,const Token* p,const Token* end)
{
    while(p<end&&white(*p))++p;
    while(p<end&&white(end[-1]))--end;
    if(p==end)return false;
    int prefix=0;
    if(p->type()==HashToken)prefix='#';
    else if(p->type()==DelimiterToken&&p->delimiter()=='.'){prefix='.';++p;}
    if(p==end||end-p!=1||(prefix!='#'&&p->type()!=IdentToken))return false;
    auto name=p->value().utf8();
    if(!name.length()||name.length()>62)return false;
    if(prefix)rule.selector[0]=prefix;
    memcpy(rule.selector+!!prefix,name.data(),name.length()+1);
    return true;
}
extern "C" void parse_stylesheet(Sheet* sheet,const char* css)
{
    if(!css||!*css||strlen(css)>32768)return;
    auto tokens=CSSTokenizer::tryCreate(String::fromUTF8(css));
    if(!tokens)return;
    auto range=tokens->tokenRange();
    while(!range.atEnd()&&sheet->count<std::size(sheet->rules)){
        auto start=range.begin();
        while(!range.atEnd()&&range.peek().type()!=LeftBraceToken&&range.peek().type()!=SemicolonToken)
            range.consumeComponentValue();
        if(range.atEnd())return;
        auto open=range.begin();
        if(open->type()==SemicolonToken){range.consume();continue;}
        auto block=range.consumeBlock();
        Values values{};
        declarations(values,block);
        while(start<open&&sheet->count<std::size(sheet->rules)){
            auto comma=start;
            while(comma<open&&comma->type()!=CommaToken)++comma;
            Rule rule{};
            if(values.present&&selector(rule,start,comma)){
                rule.values=values;
                sheet->rules[sheet->count++]=rule;
            }
            start=comma+(comma<open);
        }
    }
}
extern "C" void parse_declarations(Values* values,const char* css)
{
    if(!css||!*css||strlen(css)>4096)return;
    auto tokens=CSSTokenizer::tryCreate(String::fromUTF8(css));
    if(!tokens)return;
    auto range=tokens->tokenRange();
    declarations(*values,range);
}
