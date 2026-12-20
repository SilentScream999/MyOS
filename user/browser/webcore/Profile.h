#pragma once
#include "user/native_platform.h"
#include "user/tls/client.h"
#include "user/tls/http.h"
extern "C" {
#include "user/browser/services.h"
}

namespace WebFrame {
// Explicit opt-in. A separate 128-bit random profile key is entered at
// startup and never stored on the USB. No passphrase or key derivation.
struct Profile {
#ifdef WYZAR_ASSET_TEST_PORT
    static constexpr const char* path="/browser-fixture";
#else
    static constexpr const char* path="/home/.browser-profile";
#endif
    static constexpr unsigned char version[]="Wyzar browser profile 1";
    struct Site { char host[254]; uint16_t port; };
    struct Links {
        struct Link { char url[2049]; };
        unsigned saved, tabs;
        Link bookmarks[24], session[5];
        bool valid() const {
            if(saved>24||tabs>5)return false;
            native_https::Url target;
            for(unsigned i=0;i<saved;++i)
                if(bookmarks[i].url[2048]||!target.parse(bookmarks[i].url))return false;
            for(unsigned i=0;i<tabs;++i)
                if(session[i].url[2048]||!target.parse(session[i].url))return false;
            return true;
        }
    };
    struct Plain { Site blocked[16]; unsigned char cookies[COOKIE_SNAPSHOT_BYTES]; Origins local; Links links; };
    struct Envelope { unsigned char nonce[12],sealed[sizeof(Plain)+16]; };
    Plain plain;
    Envelope disk;
    unsigned char key[16];
    unsigned digits;
    bool unlocked,prompt;

    static void erase(void* data,unsigned length){
        auto* p=static_cast<volatile unsigned char*>(data);
        while(length--)*p++=0;
    }
    void reset(){erase(this,sizeof(*this));}
    void type(unsigned k){
        if(k==8&&digits){--digits;key[digits/2]&=digits%2?0xf0:0;return;}
        if(digits>=32)return;
        if(k>='A'&&k<='F')k+=32;
        if(k>='0'&&k<='9')k-='0';
        else if(k>='a'&&k<='f')k=k-'a'+10;
        else return;
        key[digits/2]|=k<<(digits%2?0:4);
        ++digits;
    }
    // TLS owns the PSA runtime while a connection is open.
    bool crypt(bool save,unsigned bytes=sizeof(Plain)){
        if(native_tls::crypto_owned||psa_crypto_init()!=PSA_SUCCESS)return false;
        auto attrs=psa_key_attributes_init();
        psa_set_key_type(&attrs,PSA_KEY_TYPE_AES);
        psa_set_key_algorithm(&attrs,PSA_ALG_GCM);
        psa_set_key_usage_flags(&attrs,save?PSA_KEY_USAGE_ENCRYPT:PSA_KEY_USAGE_DECRYPT);
        psa_key_id_t id{};
        bool ok=psa_import_key(&attrs,key,sizeof(key),&id)==PSA_SUCCESS;
        psa_reset_key_attributes(&attrs);
        if(ok){
            size_t n=0;
            auto* data=reinterpret_cast<unsigned char*>(&plain);
            if(save)ok=psa_generate_random(disk.nonce,sizeof(disk.nonce))==PSA_SUCCESS&&
                psa_aead_encrypt(id,PSA_ALG_GCM,disk.nonce,sizeof(disk.nonce),version,sizeof(version),
                    data,sizeof(plain),disk.sealed,sizeof(disk.sealed),&n)==PSA_SUCCESS&&n==sizeof(disk.sealed);
            else ok=psa_aead_decrypt(id,PSA_ALG_GCM,disk.nonce,sizeof(disk.nonce),version,sizeof(version),
                    disk.sealed,bytes+16,data,sizeof(plain),&n)==PSA_SUCCESS&&n==bytes;
            psa_destroy_key(id);
        }
        native_tls::release_crypto_if_idle();
        return ok;
    }
    bool save(){
        PlatformClockInfo clock{};
        if(!unlocked||native_clock_info(&clock)||!(clock.flags&PLATFORM_CLOCK_UTC_VALID))return false;
        cookies_export(plain.cookies,clock.utc_seconds);
        bool ok=crypt(true)&&sys_replace(path,&disk,sizeof(disk))==0;
        erase(plain.cookies,sizeof(plain.cookies));
        return ok;
    }
    bool open(){
        file_info info{};
        if(digits!=32)return false;
        prompt=false;
        if(sys_stat(path,&info)!=0){
            // Exclusive creation prevents an unreadable profile being overwritten.
            int64_t fd=sys_open(path,0xc1);
            if(fd<0)return false;
            sys_close(fd);
            unlocked=true;
            if(save())return true;
            sys_unlink(path);
            return false;
        }
        // Both older authenticated lengths are exact prefixes. Missing
        // sections start empty and are written on the next profile save.
        constexpr unsigned previous=sizeof(disk)-sizeof(Links);
        if(info.type!=1||(info.size!=sizeof(disk)&&info.size!=previous&&info.size!=previous-sizeof(Origins)))return false;
        erase(&plain,sizeof(plain));
        unsigned size=info.size;
        int64_t fd=sys_open(path,0);
        if(fd<0)return false;
        unsigned used=0;
        while(used<size){
            auto n=sys_read(fd,reinterpret_cast<char*>(&disk)+used,size-used);
            if(!n||n>size-used)break;
            used+=n;
        }
        sys_close(fd);
        PlatformClockInfo clock{};
        if(used!=size||!crypt(false,size-28)||!plain.local.valid()||!plain.links.valid()||native_clock_info(&clock)||!(clock.flags&PLATFORM_CLOCK_UTC_VALID))return false;
        for(auto& site:plain.blocked)if(site.host[253])return false;
        unlocked=cookies_import(plain.cookies,clock.utc_seconds);
        erase(plain.cookies,sizeof(plain.cookies));
        return unlocked;
    }
    bool blocked(const char* url,bool toggle=false){
        native_https::Url origin;
        if(!origin.parse(url))return true;
        Site* slot=nullptr;
        for(auto& site:plain.blocked){
            if(!site.port)slot=&site;
            if(site.port==origin.port&&native_https::equal(site.host,native_length(site.host),origin.host)){
                if(toggle)site={};
                return !toggle;
            }
        }
        if(toggle&&slot){
            native_copy(slot->host,sizeof(slot->host),origin.host);
            slot->port=origin.port;
            return true;
        }
        return false;
    }
};
}
