#ifndef WYZAR_LEDGER_H
#define WYZAR_LEDGER_H
#include <stdint.h>

namespace ledger {
constexpr int columns=26, rows=100, capacity=64, count=rows*columns;
using Cell=char[capacity];
constexpr unsigned csv_limit=count*(2*capacity+3);
struct Sheet {
    Cell cells[count];
    uint16_t styles[count];

    // Parse into a spare sheet. Never publish a partial or truncated import.
    bool read(const char* bytes,unsigned length){
        for(auto& style:styles)style=0;
        for(auto& cell:cells)cell[0]=0;
        unsigned i=0;
        int row=0,col=0;
        while(i<length){
            if(row>=rows||col>=columns)return false;
            char* cell=cells[row*columns+col];
            unsigned n=0;
            bool quoted=bytes[i]=='"';
            if(quoted)++i;
            while(i<length){
                char c=bytes[i];
                if(c=='"'){
                    if(!quoted)return false;
                    if(++i==length||bytes[i]!='"'){quoted=false;break;}
                }else if(!quoted&&(c==','||c=='\r'||c=='\n'))break;
                if(c<32||c>126||n>=capacity-1)return false;
                cell[n++]=c;++i;
            }
            cell[n]=0;
            if(quoted)return false;
            if(i==length)break;
            char separator=bytes[i++];
            if(separator==','){if(++col>=columns)return false;}
            else if(separator=='\r'||separator=='\n'){
                if(separator=='\r'&&i<length&&bytes[i]=='\n')++i;
                ++row;col=0;
            }else return false;
        }
        return true;
    }
    unsigned write(char (&bytes)[csv_limit])const{
        int last=-1,width=0;
        for(int i=0;i<count;++i)if(cells[i][0]){
            last=i/columns;
            if(width<=i%columns)width=i%columns+1;
        }
        unsigned n=0;
        for(int r=0;r<=last;++r){
            for(int c=0;c<width;++c){
                if(c)bytes[n++]=',';
                const char* value=cells[r*columns+c];
                bool quote=false;
                for(auto p=value;*p;++p)if(*p==','||*p=='"')quote=true;
                if(quote)bytes[n++]='"';
                for(auto p=value;*p;++p){
                    if(*p=='"')bytes[n++]='"';
                    bytes[n++]=*p;
                }
                if(quote)bytes[n++]='"';
            }
            bytes[n++]='\n';
        }
        return n;
    }
};

struct Calculator {
    const Sheet* sheet;
    enum State : unsigned char { New, Visiting, Valid, Invalid };
    State state[count];
    double values[count];
    void reset(const Sheet& source){
        sheet=&source;
        for(auto& s:state)s=New;
    }
    struct Parser {
        Calculator& calc;
        const char* p;
        int depth;
        bool ok=true;
        void spaces(){while(*p==' ')++p;}
        bool take(char c){spaces();if(*p!=c)return false;++p;return true;}
        static char upper(char c){return c>='a'&&c<='z'?c-32:c;}
        static bool digit(char c){return c>='0'&&c<='9';}
        int reference(){
            spaces();
            take('$');
            int col=upper(*p)-'A';
            if(col<0||col>=columns){ok=false;return 0;}
            ++p;take('$');
            int row=0;
            while(digit(*p)&&row<=rows)row=row*10+*p++-'0';
            if(!row||row>rows){ok=false;return 0;}
            return (row-1)*columns+col;
        }
        double number(){
            spaces();
            double n=0;
            bool any=false;
            while(digit(*p)){any=true;n=n*10+(*p++-'0');}
            if(*p=='.'){
                ++p;
                double factor=0.1;
                while(digit(*p)){any=true;n+=(*p++-'0')*factor;factor*=0.1;}
            }
            if(!any)ok=false;
            return n;
        }
        double lookup(int index){
            if(!ok||!calc.evaluate(index,depth+1)){ok=false;return 0;}
            return calc.values[index];
        }
        double atom(){
            spaces();
            if(take('(')){
                if(++depth>=32){ok=false;return 0;}
                double v=expression();
                --depth;
                if(!take(')'))ok=false;
                return v;
            }
            const char* functions[]={"SUM","AVERAGE","MIN","MAX","COUNT"};
            for(int function=0;function<5;++function){
                unsigned len=0;
                while(functions[function][len]&&upper(p[len])==functions[function][len])++len;
                if(functions[function][len])continue;
                p+=len;
                if(!take('(')){ok=false;return 0;}
                int a=reference(),b=take(':')?reference():a;
                if(!take(')')||b/columns<a/columns||b%columns<a%columns)ok=false;
                double sum=0,small=0,large=0;int seen=0;
                for(int r=a/columns;ok&&r<=b/columns;++r){
                    for(int c=a%columns;ok&&c<=b%columns;++c){
                        int i=r*columns+c;
                        if(!calc.sheet->cells[i][0])continue;
                        if(!calc.evaluate(i,depth+1)){
                            if(calc.sheet->cells[i][0]=='=')ok=false;
                            continue;
                        }
                        double v=calc.values[i];sum+=v;
                        if(!seen||small>v)small=v;
                        if(!seen||large<v)large=v;
                        ++seen;
                    }
                }
                if(function==1&&!seen)ok=false;
                return function==1&&seen?sum/seen:function==2?small:function==3?large:function==4?seen:sum;
            }
            if(*p=='$'||(upper(*p)>='A'&&upper(*p)<='Z'))return lookup(reference());
            return number();
        }
        double factor(){bool neg=take('-');if(!neg)take('+');double v=atom();return neg?-v:v;}
        double term(){
            double result=factor();
            while(ok){
                if(take('*'))result*=factor();
                else if(take('/')){double d=factor();if(d==0)ok=false;else result/=d;}
                else break;
            }
            return result;
        }
        double expression(){
            double result=term();
            while(ok){
                if(take('+'))result+=term();
                else if(take('-'))result-=term();
                else break;
            }
            return result;
        }
    };
    bool evaluate(int i,int depth=0){
        if(state[i]!=New)return state[i]==Valid;
        if(depth>=32)return false;
        state[i]=Visiting;
        Parser parser{*this,sheet->cells[i],depth};
        double v=0;
        if(*parser.p=='='){++parser.p;v=parser.expression();}
        else if(*parser.p){
            bool neg=parser.take('-');
            if(!neg)parser.take('+');
            v=parser.number();
            if(neg)v=-v;
        }
        parser.spaces();
        values[i]=v;
        state[i]=parser.ok&&!*parser.p&&v>=-1e12&&v<=1e12?Valid:Invalid;
        return state[i]==Valid;
    }
};
}
#endif
