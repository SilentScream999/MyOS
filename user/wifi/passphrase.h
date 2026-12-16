#ifndef WYZAR_WIFI_PASSPHRASE_H
#define WYZAR_WIFI_PASSPHRASE_H
#include <stdint.h>
namespace native_wifi {
// No clipboard, history or rendering callback can read these bytes implicitly.
// The caller receives the bytes solely to derive the PMK, then clears them.
class Passphrase {
    char text_[64]{};unsigned length_=0,position_=0,anchor_=0;
public:
    Passphrase()=default;Passphrase(const Passphrase&)=delete;Passphrase& operator=(const Passphrase&)=delete;
    ~Passphrase(){clear();}
    void clear(){for(unsigned i=0;i<64;++i)((volatile char*)text_)[i]=0;length_=position_=anchor_=0;}
    const uint8_t* bytes()const{return (const uint8_t*)text_;}unsigned length()const{return length_;}
    unsigned position()const{return position_;}unsigned anchor()const{return anchor_;}
    void mask(char out[64])const{for(unsigned i=0;i<length_;++i)out[i]='*';for(unsigned i=length_;i<64;++i)out[i]=0;}
    bool key(unsigned key,unsigned mods){
        if(mods&4)return false;bool shift=mods&2,ctrl=mods&1;
        if(ctrl){if(key!='a'&&key!='A')return false;position_=length_;anchor_=0;return true;}
        if(key==0x1043||key==0x1044||key==0x1100||key==0x1101){
            if(key==0x1100)position_=0;else if(key==0x1101)position_=length_;
            else if(!shift&&position_!=anchor_)position_=key==0x1043?(position_>anchor_?position_:anchor_):(position_<anchor_?position_:anchor_);
            else if(key==0x1043&&position_<length_)++position_;else if(key==0x1044&&position_)--position_;
            if(!shift)anchor_=position_;return true;
        }
        unsigned first=position_<anchor_?position_:anchor_,last=position_>anchor_?position_:anchor_;
        bool insert=key>=32&&key<=126;
        if(!insert&&key!=8&&key!=127&&key!=0x1102)return false;
        if(!insert&&first==last){if(key==0x1102){if(last==length_)return false;++last;}else{if(!first)return false;--first;}}
        unsigned kept=length_-(last-first);if(insert&&kept==63)return false;
        unsigned added=insert?1:0;
        if(first+added>last){for(unsigned i=length_;i>last;--i)text_[first+added+i-1-last]=text_[i-1];}
        else for(unsigned i=last;i<length_;++i)text_[first+added+i-last]=text_[i];
        if(insert)text_[first]=(char)key;length_=kept+added;position_=anchor_=first+added;
        for(unsigned i=length_;i<64;++i)((volatile char*)text_)[i]=0;return true;
    }
};
}
#endif
