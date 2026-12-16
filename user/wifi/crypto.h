#ifndef WYZAR_WIFI_CRYPTO_H
#define WYZAR_WIFI_CRYPTO_H
#include <stdint.h>
#include <stddef.h>
#include "psa/crypto.h"
// WPA2-Personal/CCMP-128 only. Crypto primitives come from the pinned TF-PSA
// library. These helpers neither send frames nor install radio keys.
namespace native_wifi {
inline void erase(void* p,size_t bytes){for(size_t i=0;i<bytes;++i)((volatile uint8_t*)p)[i]=0;}
inline bool equal_secret(const uint8_t* a,const uint8_t* b,size_t bytes){unsigned different=0;for(size_t i=0;i<bytes;++i)different|=a[i]^b[i];return !different;}
struct Key {
    mbedtls_svc_key_id_t id=0;
    Key()=default;Key(const Key&)=delete;Key& operator=(const Key&)=delete;
    ~Key(){if(id)psa_destroy_key(id);}
    bool import(const uint8_t* bytes,size_t size,psa_key_type_t type,psa_algorithm_t algorithm,psa_key_usage_t usage){
        psa_key_attributes_t attributes=PSA_KEY_ATTRIBUTES_INIT;
        psa_set_key_type(&attributes,type);psa_set_key_bits(&attributes,size*8);
        psa_set_key_algorithm(&attributes,algorithm);psa_set_key_usage_flags(&attributes,usage);
        auto status=psa_import_key(&attributes,bytes,size,&id);psa_reset_key_attributes(&attributes);return status==PSA_SUCCESS;
    }
};
inline bool derive_pmk(const uint8_t* passphrase,unsigned passphrase_bytes,const uint8_t* ssid,unsigned ssid_bytes,uint8_t output[32]){
    if(!output)return false;
    erase(output,32);
    if(!passphrase||!ssid||passphrase_bytes<8||passphrase_bytes>63||!ssid_bytes||ssid_bytes>32)return false;
    for(unsigned i=0;i<passphrase_bytes;++i)if(passphrase[i]<32||passphrase[i]>126)return false;
    psa_key_derivation_operation_t operation=PSA_KEY_DERIVATION_OPERATION_INIT;
    bool good=psa_key_derivation_setup(&operation,PSA_ALG_PBKDF2_HMAC(PSA_ALG_SHA_1))==PSA_SUCCESS&&
        psa_key_derivation_input_integer(&operation,PSA_KEY_DERIVATION_INPUT_COST,4096)==PSA_SUCCESS&&
        psa_key_derivation_input_bytes(&operation,PSA_KEY_DERIVATION_INPUT_SALT,ssid,ssid_bytes)==PSA_SUCCESS&&
        psa_key_derivation_input_bytes(&operation,PSA_KEY_DERIVATION_INPUT_PASSWORD,passphrase,passphrase_bytes)==PSA_SUCCESS&&
        psa_key_derivation_output_bytes(&operation,output,32)==PSA_SUCCESS;
    psa_key_derivation_abort(&operation);if(!good)erase(output,32);return good;
}
inline bool hmac_sha1(const uint8_t* key,unsigned key_bytes,const uint8_t* input,size_t bytes,uint8_t output[20]){
    if(!output)return false;erase(output,20);Key imported;size_t written=0;
    bool good=key&&input&&imported.import(key,key_bytes,PSA_KEY_TYPE_HMAC,PSA_ALG_HMAC(PSA_ALG_SHA_1),PSA_KEY_USAGE_SIGN_MESSAGE)&&
        psa_mac_compute(imported.id,PSA_ALG_HMAC(PSA_ALG_SHA_1),input,bytes,output,20,&written)==PSA_SUCCESS&&written==20;
    if(!good)erase(output,20);return good;
}
inline bool less(const uint8_t* a,const uint8_t* b,unsigned bytes){for(unsigned i=0;i<bytes;++i)if(a[i]!=b[i])return a[i]<b[i];return false;}
inline bool derive_ptk(const uint8_t pmk[32],const uint8_t ap[6],const uint8_t station[6],const uint8_t anonce[32],const uint8_t snonce[32],uint8_t output[48]){
    if(!output)return false;erase(output,48);if(!pmk||!ap||!station||!anonce||!snonce)return false;
    uint8_t input[100]{},digest[20]{};
    const char label[]="Pairwise key expansion";unsigned at=0;
    for(unsigned i=0;i<sizeof(label);++i)input[at++]=(uint8_t)label[i];
    bool order=less(ap,station,6);const uint8_t* first=order?ap:station;const uint8_t* second=order?station:ap;
    for(unsigned i=0;i<6;++i)input[at++]=first[i];for(unsigned i=0;i<6;++i)input[at++]=second[i];
    order=less(anonce,snonce,32);first=order?anonce:snonce;second=order?snonce:anonce;
    for(unsigned i=0;i<32;++i)input[at++]=first[i];for(unsigned i=0;i<32;++i)input[at++]=second[i];
    bool good=true;unsigned used=0;
    for(unsigned counter=0;used<48&&good;++counter){input[at]=(uint8_t)counter;good=hmac_sha1(pmk,32,input,at+1,digest);
        for(unsigned i=0;i<20&&used<48&&good;++i)output[used++]=digest[i];}
    erase(input,sizeof(input));erase(digest,sizeof(digest));if(!good)erase(output,48);return good;
}
inline bool eapol_mic(const uint8_t kck[16],const uint8_t* frame,unsigned bytes,uint8_t output[16]){
    if(!output)return false;erase(output,16);if(!kck||!frame||bytes<99||bytes>1024)return false;
    uint8_t copy[1024]{},digest[20]{};for(unsigned i=0;i<bytes;++i)copy[i]=frame[i];erase(copy+81,16);
    bool good=hmac_sha1(kck,16,copy,bytes,digest);if(good)for(unsigned i=0;i<16;++i)output[i]=digest[i];
    erase(copy,sizeof(copy));erase(digest,sizeof(digest));return good;
}
inline bool unwrap_key_data(const uint8_t kek[16],const uint8_t* wrapped,unsigned bytes,uint8_t* output,unsigned capacity,unsigned& written){
    written=0;if(output)erase(output,capacity);
    if(!kek||!wrapped||!output||bytes<24||bytes>512||(bytes&7)||capacity<bytes-8)return false;
    uint8_t blocks[512]{},block[16]{},decoded[16]{};for(unsigned i=0;i<bytes;++i)blocks[i]=wrapped[i];
    Key key;bool good=key.import(kek,16,PSA_KEY_TYPE_AES,PSA_ALG_ECB_NO_PADDING,PSA_KEY_USAGE_DECRYPT);unsigned n=bytes/8-1;
    for(int round=5;round>=0&&good;--round)for(unsigned i=n;i&&good;--i){
        uint64_t counter=(uint64_t)n*round+i;
        for(unsigned j=0;j<8;++j){block[j]=blocks[j]^((counter>>((7-j)*8))&255);block[j+8]=blocks[i*8+j];}
        size_t count=0;good=psa_cipher_decrypt(key.id,PSA_ALG_ECB_NO_PADDING,block,16,decoded,16,&count)==PSA_SUCCESS&&count==16;
        for(unsigned j=0;j<8&&good;++j){blocks[j]=decoded[j];blocks[i*8+j]=decoded[j+8];}
    }
    unsigned invalid=0;for(unsigned i=0;i<8;++i)invalid|=blocks[i]^0xa6;good&=!invalid;
    if(good){written=bytes-8;for(unsigned i=0;i<written;++i)output[i]=blocks[8+i];}
    erase(blocks,sizeof(blocks));erase(block,sizeof(block));erase(decoded,sizeof(decoded));return good;
}
// Per-key packet numbers. RX state advances only after successful CCM tag
// validation; a retry must reuse its previously built ciphertext, not encrypt
// a different plaintext with a previously allocated packet number.
struct CcmpKey {
    uint8_t tk[16]{};uint64_t transmit=0,receive[17]{};bool installed=false;
    CcmpKey()=default;CcmpKey(const CcmpKey&)=delete;CcmpKey& operator=(const CcmpKey&)=delete;
    ~CcmpKey(){clear();}
    void clear(){erase(tk,sizeof(tk));erase(receive,sizeof(receive));transmit=0;installed=false;}
    bool install(const uint8_t next[16]){
        if(!next)return false;
        // Identical-key installation must never reset packet numbers (KRACK).
        if(installed&&equal_secret(tk,next,16))return false;
        clear();for(unsigned i=0;i<16;++i)tk[i]=next[i];installed=true;return true;
    }
    static void nonce(uint8_t output[13],const uint8_t transmitter[6],unsigned tid,uint64_t pn){
        output[0]=tid==16?0:tid;for(unsigned i=0;i<6;++i){output[1+i]=transmitter[i];output[7+i]=(uint8_t)(pn>>((5-i)*8));}
    }
    bool encrypt(const uint8_t transmitter[6],unsigned tid,const uint8_t* aad,unsigned aad_bytes,const uint8_t* plain,unsigned bytes,uint8_t* output,unsigned capacity,unsigned& written,uint64_t& pn){
        written=0;pn=0;
        if(!installed||!transmitter||tid>16||!aad||(aad_bytes!=22&&aad_bytes!=24)||!plain||bytes>2304||!output||capacity<bytes+8||transmit>=0xffffffffffffull)return false;
        uint64_t next=++transmit;uint8_t iv[13]{};nonce(iv,transmitter,tid,next);Key key;size_t count=0;
        bool good=key.import(tk,16,PSA_KEY_TYPE_AES,PSA_ALG_AEAD_WITH_SHORTENED_TAG(PSA_ALG_CCM,8),PSA_KEY_USAGE_ENCRYPT)&&
            psa_aead_encrypt(key.id,PSA_ALG_AEAD_WITH_SHORTENED_TAG(PSA_ALG_CCM,8),iv,13,aad,aad_bytes,plain,bytes,output,capacity,&count)==PSA_SUCCESS&&count==bytes+8;
        erase(iv,sizeof(iv));if(good){written=count;pn=next;}else erase(output,capacity);return good;
    }
    bool decrypt(const uint8_t transmitter[6],unsigned tid,uint64_t pn,const uint8_t* aad,unsigned aad_bytes,const uint8_t* cipher,unsigned bytes,uint8_t* output,unsigned capacity,unsigned& written){
        written=0;if(output)erase(output,capacity);
        if(!installed||!transmitter||tid>16||!pn||pn>0xffffffffffffull||pn<=receive[tid]||!aad||(aad_bytes!=22&&aad_bytes!=24)||!cipher||bytes<8||bytes>2312||!output||capacity<bytes-8)return false;
        uint8_t iv[13]{};nonce(iv,transmitter,tid,pn);Key key;size_t count=0;
        bool good=key.import(tk,16,PSA_KEY_TYPE_AES,PSA_ALG_AEAD_WITH_SHORTENED_TAG(PSA_ALG_CCM,8),PSA_KEY_USAGE_DECRYPT)&&
            psa_aead_decrypt(key.id,PSA_ALG_AEAD_WITH_SHORTENED_TAG(PSA_ALG_CCM,8),iv,13,aad,aad_bytes,cipher,bytes,output,capacity,&count)==PSA_SUCCESS&&count==bytes-8;
        erase(iv,sizeof(iv));if(good){written=count;receive[tid]=pn;}else erase(output,capacity);return good;
    }
};
}
#endif
