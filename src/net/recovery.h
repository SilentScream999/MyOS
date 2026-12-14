#ifndef WYZAR_NETWORK_RECOVERY_H
#define WYZAR_NETWORK_RECOVERY_H
#include <stdint.h>
namespace net {
struct InterruptHealth {
    unsigned unclaimed=0,silent=0;uint64_t last=0;
    void claimed(){unclaimed=0;}
    bool stray(){return ++unclaimed>=8;}
    bool watchdog(bool arrived,uint64_t count){
        if(count!=last)silent=0;else if(arrived)++silent;last=count;return silent>=3;
    }
};
struct Recovery {
    bool requested=false,busy=false,suspended=false,exhausted=false;
    unsigned attempts=0;uint64_t retry_at=0,successes=0,failures=0;
    void request(){if(!busy){requested=true;exhausted=false;attempts=0;retry_at=0;}}
    void fault(uint64_t now){if(!requested&&!busy&&!exhausted){requested=true;attempts=0;retry_at=now+1000;}}
    bool due(uint64_t now)const{return requested&&!busy&&!suspended&&now>=retry_at;}
    bool begin(uint64_t now){if(!due(now))return false;busy=true;requested=false;++attempts;return true;}
    void finish(bool success,uint64_t now){busy=false;if(success){++successes;attempts=0;exhausted=false;return;}
        ++failures;if(attempts>=3){exhausted=true;requested=false;}else{requested=true;retry_at=now+(1000ull<<attempts);}}
};
}
#endif
