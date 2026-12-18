#include "user/tls/download.h"
#include "user/native_platform.h"
#include "build/tls/roots.h"
#include TLS_TEST_CONFIG
volatile uint32_t tls_probe_result=1,tls_probe_stage=0,tls_probe_detail=0,tls_probe_flags=0;
char tls_probe_message[192];
static constinit native_https::Download transfer;
static void finish(unsigned code){native_copy(tls_probe_message,sizeof(tls_probe_message),transfer.message);tls_probe_result=code;for(;;)native_call(35,100);}
static void check(bool value,unsigned code){if(!value)finish(code);}
static void bytes_equal(const char* path,bool patterned){
    file_info info{};check(sys_stat(path,&info)==0&&info.type==1&&info.size==(patterned?131117:7),600);
    int64_t fd=(int64_t)sys_open(path,0);check(fd>=0,601);char data[4096];uint64_t at=0;
    for(;;){uint64_t n=sys_read(fd,data,sizeof(data));check(n<=sizeof(data),602);if(!n)break;
        for(unsigned i=0;i<n;++i)check((uint8_t)data[i]==(patterned?(uint8_t)((at+i)*13):"WYZ!abc"[at+i]),603);at+=n;}
    sys_close(fd);check(at==info.size,604);
}
static bool partial_exists(const char* prefix,uint64_t minimum=0){
    for(unsigned index=0;index<256;++index){char name[256];uint64_t size,type;
        int64_t result=(int64_t)native_call(40,(uint64_t)"/home",index,(uint64_t)name,(uint64_t)&size,(uint64_t)&type);if(result<=0)break;
        unsigned i=0;while(prefix[i]&&prefix[i]==name[i])++i;if(!prefix[i]&&size>=minimum)return true;}
    return false;
}
extern "C" void _start(){
    sys_mkdir("/home",0);file_info home{};check(sys_stat("/home",&home)==0&&home.type==2,9);
    check(native_clock_save(360,1)==0,10);NetworkInfo info{};
    for(unsigned i=0;i<1500;++i){check(native_https::Download::net(NET_INFO,&info,sizeof(info))==0,11);if(info.address)break;native_call(35,10);}
    check(info.available&&info.address,12);PlatformRandomInfo random{};check(native_random_info(&random)==0,13);
    bool entropy=random.flags&(PLATFORM_RANDOM_RDRAND|PLATFORM_RANDOM_RDSEED);
    if(!entropy){
        char url[128];wyzar_tls_snprintf(url,sizeof(url),"https://10.0.2.2:%u/fixed",tls_cases[0].port);
        transfer.begin(url,"/home/no-entropy.bin",tls_test_roots,sizeof(tls_test_roots));
        for(unsigned i=0;i<6000&&transfer.active();++i){transfer.step();native_call(35,5);}
        tls_probe_detail=(uint32_t)transfer.tls_error;
        check(transfer.stage==native_https::Download::Error&&wyzar_tls_entropy_error()!=0,14);
        check(!partial_exists("no-entropy.bin.part."),15);finish(0x7202);
    }
    native_tls::Client public_store;
    int result=public_store.begin("example.org",tls_roots,sizeof(tls_roots),nullptr,
        [](void*,const unsigned char*,size_t){return MBEDTLS_ERR_SSL_WANT_WRITE;},
        [](void*,unsigned char*,size_t){return MBEDTLS_ERR_SSL_WANT_READ;});
    tls_probe_detail=(uint32_t)result;check(result==0,16);public_store.close();
    check(native_clock_save(360,0)==0,17);
    check(public_store.begin("example.org",tls_roots,sizeof(tls_roots),nullptr,
        [](void*,const unsigned char*,size_t){return 0;},[](void*,unsigned char*,size_t){return 0;})==native_tls::ClockError,18);
    check(native_clock_save(360,1)==0,19);
    uint32_t a,b,c,d;asm volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1),"c"(0));bool hardware_aes=c&(1u<<25);
    for(unsigned test=0;test<sizeof(tls_cases)/sizeof(tls_cases[0]);++test){
        tls_probe_stage=test+1;auto fixture=tls_cases[test];char address[256],path[256];
        wyzar_tls_snprintf(address,sizeof(address),"https://10.0.2.2:%u%s",fixture.port,fixture.path);
        wyzar_tls_snprintf(path,sizeof(path),"/home/tls-case-%u.bin",test);sys_unlink(path);
        char page[11]={};
        bool reader=fixture.mode>=5;
        unsigned capacity=fixture.mode==6?9:10;
        page[capacity]='!';
        bool started=reader?transfer.begin_page(address,page,capacity,tls_test_roots,sizeof(tls_test_roots)):
                            transfer.begin(address,path,tls_test_roots,sizeof(tls_test_roots));
        check(started,100+test);
        if(fixture.mode==1)native_copy(transfer.url.host,sizeof(transfer.url.host),"native-test.invalid");
        if(fixture.mode==2)transfer.cancel();
        bool changed=false;
        for(unsigned i=0;i<10000&&transfer.active();++i){
            if(!changed&&fixture.mode==3&&transfer.stage==native_https::Download::Body){check(sys_replace(path,"keep",4)==0,200+test);changed=true;}
            if(!changed&&fixture.mode==4&&transfer.stage==native_https::Download::Handshake){check(native_clock_save(360,1)==0,250+test);changed=true;}
            transfer.step();native_call(35,2);
        }
        tls_probe_detail=(uint32_t)transfer.tls_error;tls_probe_flags=transfer.verify_flags;
        check(transfer.stage==(fixture.mode==2?native_https::Download::Cancelled:fixture.success?native_https::Download::Complete:native_https::Download::Error),300+test);
        if(fixture.flags)check(transfer.tls_error==MBEDTLS_ERR_X509_CERT_VERIFY_FAILED&&(transfer.verify_flags&fixture.flags),350+test);
        if(fixture.mode==4)check(transfer.tls_error==native_tls::ClockError,375+test);
        if(reader){
            file_info stat{};
            check(page[capacity]=='!'&&sys_stat(path,&stat)!=0,400+test);
            if(fixture.success)check(!__builtin_memcmp(page,"<p>Hi</p>",10)&&
                transfer.response.received==9&&transfer.redirects==1,425+test);
        }else if(fixture.success)bytes_equal(path,fixture.patterned);
        else{file_info stat{};if(fixture.mode==3)check(sys_stat(path,&stat)==0&&stat.size==4,400+test);else check(sys_stat(path,&stat)!=0,400+test);}
        check(transfer.partial[0]==0&&transfer.file==-1&&transfer.socket==0&&!transfer.dns_owned,450+test);
        char partial_prefix[64];wyzar_tls_snprintf(partial_prefix,sizeof(partial_prefix),"tls-case-%u.bin.part.",test);
        check(!partial_exists(partial_prefix),475+test);
        check(wyzar_tls_heap_committed()<=8*1024*1024,500+test);
        if(!hardware_aes)finish(0x7203);
    }
    // Existing destinations are rejected before creating a partial file.
    check(sys_replace("/home/kept.bin","keep",4)==0,550);
    check(!transfer.begin("https://example.org/","/home/kept.bin",tls_test_roots,sizeof(tls_test_roots)),551);
    check(!partial_exists("kept.bin.part."),552);
    check((int64_t)native_call(213,(uint64_t)"/bin/https.wiz",1)>0,553);tls_probe_stage=100;
    for(unsigned i=0;i<20000;++i){file_info stat{};if(sys_stat("/home/gui-download.bin",&stat)==0){bytes_equal("/home/gui-download.bin",true);break;}check(i<19999,554);native_call(35,5);}
    tls_probe_stage=101;
    for(unsigned i=0;i<10000&&!partial_exists("gui-cancel.bin.part.",1024);++i){check(i<9999,555);native_call(35,5);}
    tls_probe_stage=102;
    for(unsigned i=0;i<10000&&partial_exists("gui-cancel.bin.part.");++i){check(i<9999,556);native_call(35,5);}
    file_info stat{};check(sys_stat("/home/gui-cancel.bin",&stat)!=0,557);
    check(native_random_info(&random)==0&&random.generated_bytes>0&&!random.health_failures,558);finish(0x7201);
}
