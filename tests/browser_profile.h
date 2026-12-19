#pragma once
// Disposable, storage-free ISO only. Fail before creating the UI if
// encrypted file round trips or authentication fail.
static unsigned profileProbe(){
    file_info info{};
    if(sys_stat(profile.path,&info)==0)return 1;
    auto unlock=[](char first){
        profile.reset();
        profile.type(first);
        for(unsigned i=1;i<32;++i)profile.type('a');
        return profile.open();
    };
    PlatformClockInfo clock{};
    if(native_clock_info(&clock)||!(clock.flags&PLATFORM_CLOCK_UTC_VALID))return 2;
    if(!unlock('1'))return 3;
    cookies_store("fixture.invalid",443,"/","saved=yes; Secure; Max-Age=3600",clock.utc_seconds);
    cookies_store("fixture.invalid",443,"/","session=private; Secure",clock.utc_seconds);
    auto* saved=profile.plain.local.find("https://fixture.invalid/",true);
    if(!saved)return 9;
    saved->count=1;
    saved->items[0].keys=1;
    saved->items[0].key[0]='x';
    if(!profile.blocked("https://fixture.invalid/",true)||!profile.save())return 4;
    cookies_clear();
    if(unlock('2')||!unlock('1'))return 5;
    saved=profile.plain.local.find("https://fixture.invalid/path",false);
    if(!saved||saved->count!=1||saved->items[0].key[0]!='x'||
       profile.plain.local.find("https://fixture.invalid:444/",false))return 10;
    char out[64];
    if(!cookies_get("fixture.invalid",443,"/",clock.utc_seconds,out,sizeof(out))||
       !native_https::equal(out,native_length(out),"saved=yes")||
       !profile.blocked("https://fixture.invalid/")||profile.blocked("https://fixture.invalid:444/"))return 6;
    profile.disk.sealed[0]^=1;
    if(profile.crypt(false))return 7;
    profile.reset();
    cookies_clear();
    return sys_unlink(profile.path)?8:0;
}
