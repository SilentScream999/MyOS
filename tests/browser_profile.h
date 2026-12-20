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
    // Exercise the real HTTP header builder without contacting the provider.
    const char* path="/search?q=fixture";
    char assignment[1000]="temporary=";
    for(unsigned i=10;i<940;++i)assignment[i]='x';
    native_copy(assignment+940,60,"; Path=/; Secure; Domain=.google.com");
    auto sent=[&](const HttpsTransport& transport,const char* host,const char* target){
        char buf[6144]{};
        auto n=transport.request(buf,sizeof(buf),target,host,443,1);
        if(n>=sizeof(buf))return false;
        for(unsigned i=0;i+940<=n;++i)
            if(!__builtin_memcmp(buf+i,assignment,940))return true;
        return false;
    };
    if(!browser_search_stage(path,assignment) ||
        sent(browser_resources,"www.google.com",path) ||
        !sent(browser_network,"www.google.com",path) ||
        sent(browser_network,"www.google.com",path))return 14;
    if(!browser_search_stage(path,assignment)||sent(browser_network,"other.invalid",path)||
        !browser_search_stage(path,assignment)||sent(browser_network,"www.google.com","/search?q=other"))return 15;
    if(browser_search_stage(path,"a=b\r\nOther: value")||
        browser_search_stage(path,"a=b; HttpOnly")||
        browser_search_stage(path,"a=b; Domain=.other.invalid"))return 16;
    cookies_store("www.google.com",443,path,"temporary=server; Path=/; HttpOnly; Secure",clock.utc_seconds);
    if(!browser_search_stage(path,assignment)||sent(browser_network,"www.google.com",path))return 17;
    cookies_clear();
    if(!unlock('1'))return 3;
    cookies_store("fixture.invalid",443,"/","saved=yes; Secure; Max-Age=3600",clock.utc_seconds);
    cookies_store("fixture.invalid",443,"/","session=private; Secure",clock.utc_seconds);
    auto* saved=profile.plain.local.find("https://fixture.invalid/",true);
    if(!saved)return 9;
    saved->count=1;
    saved->items[0].keys=1;
    saved->items[0].key[0]='x';
    auto& links=profile.plain.links;
    links.saved=links.tabs=1;
    native_copy(links.bookmarks[0].url,2049,"https://fixture.invalid/manual");
    native_copy(links.session[0].url,2049,"https://fixture.invalid/resume");
    if(!profile.blocked("https://fixture.invalid/",true)||!profile.save())return 4;
    cookies_clear();
    if(unlock('2')||!unlock('1'))return 5;
    if(links.saved!=1||links.tabs!=1||
       !native_https::equal(links.bookmarks[0].url,native_length(links.bookmarks[0].url),"https://fixture.invalid/manual")||
       !native_https::equal(links.session[0].url,native_length(links.session[0].url),"https://fixture.invalid/resume"))return 11;
    links.tabs=6;
    if(links.valid())return 12;
    links.tabs=1;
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
