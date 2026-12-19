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
static void declarations(Values& result,const Token* p,const Token* end)
{
    while(p<end){
        auto stop=p;
        while(stop<end&&stop->type()!=SemicolonToken)++stop;
        auto next=[&]{while(p<stop&&white(*p))++p;return p==stop?nullptr:p++;};
        auto key=next(),colon=next(),arg=next();
        if(key&&colon&&arg&&colon->type()==ColonToken&&!next())declaration(result,*key,*arg);
        p=stop+(stop<end);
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
    auto p=range.begin(),end=range.end();
    while(p<end&&sheet->count<std::size(sheet->rules)){
        auto start=p;
        while(p<end&&p->type()!=LeftBraceToken&&p->type()!=SemicolonToken)++p;
        if(p==end)return;
        auto open=p++;
        if(open->type()==SemicolonToken)continue;
        auto prop=p;
        unsigned depth=1;
        while(p<end&&depth){
            if(p->type()==LeftBraceToken)++depth;
            if(p->type()==RightBraceToken)--depth;
            ++p;
        }
        if(depth)return;
        Values values{};
        declarations(values,prop,p-1);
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
    declarations(*values,range.begin(),range.end());
}
