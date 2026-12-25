#pragma once
#include "drive.hpp"
#include <mbedtls/md.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/gcm.h>
#include <mbedtls/platform_util.h>
#include <sys/stat.h>
#include <cerrno>
namespace nx {
constexpr unsigned vaultIterations=600000;
constexpr size_t vaultHeader=8+16+12,vaultTag=16,vaultMax=vaultHeader+8192+vaultTag;
inline bool passValid(const string&p){return p.size()>=10&&p.size()<=128&&p.find('\0')==string::npos;}
inline const unsigned char* bytesOf(const string&s){return reinterpret_cast<const unsigned char*>(s.data());}
inline unsigned char* bytesOf(string&s){return reinterpret_cast<unsigned char*>(s.data());}
inline bool deriveVaultKey(const string&pass,const string&salt,unsigned char key[32]){
    mbedtls_md_context_t ctx;mbedtls_md_init(&ctx);
    auto*info=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    int rc=info?mbedtls_md_setup(&ctx,info,1):-1;
    if(!rc)rc=mbedtls_pkcs5_pbkdf2_hmac(&ctx,bytesOf(pass),pass.size(),bytesOf(salt),salt.size(),vaultIterations,32,key);
    mbedtls_md_free(&ctx);return rc==0;
}
inline string sealVault(const string&pass,const string&client,const string&token,const string&salt,const string&nonce){
    if(!passValid(pass)||!printable(client,256)||!printable(token,8192)||salt.size()!=16||nonce.size()!=12)return {};
    string header="NXCAUTH1"+salt+nonce,aad=header+client,out(token.size(),0),tag(vaultTag,0);
    unsigned char key[32]{};if(!deriveVaultKey(pass,salt,key)){mbedtls_platform_zeroize(key,sizeof key);return {};}
    mbedtls_gcm_context ctx;mbedtls_gcm_init(&ctx);int rc=mbedtls_gcm_setkey(&ctx,MBEDTLS_CIPHER_ID_AES,key,256);
    if(!rc)rc=mbedtls_gcm_crypt_and_tag(&ctx,MBEDTLS_GCM_ENCRYPT,token.size(),bytesOf(nonce),nonce.size(),
            bytesOf(aad),aad.size(),bytesOf(token),bytesOf(out),tag.size(),bytesOf(tag));
    mbedtls_gcm_free(&ctx);mbedtls_platform_zeroize(key,sizeof key);
    if(rc){clear(out);return {};}return header+out+tag;
}
inline bool openVault(const string&pass,const string&client,const string&sealed,string&token){
    clear(token);
    if(!passValid(pass)||!printable(client,256)||sealed.size()<=vaultHeader+vaultTag||sealed.size()>vaultMax||
       sealed.compare(0,8,"NXCAUTH1")!=0)return false;
    string salt=sealed.substr(8,16),nonce=sealed.substr(24,12),aad=sealed.substr(0,vaultHeader)+client;
    size_t n=sealed.size()-vaultHeader-vaultTag;string plain(n,0);
    unsigned char key[32]{};if(!deriveVaultKey(pass,salt,key)){mbedtls_platform_zeroize(key,sizeof key);return false;}
    mbedtls_gcm_context ctx;mbedtls_gcm_init(&ctx);int rc=mbedtls_gcm_setkey(&ctx,MBEDTLS_CIPHER_ID_AES,key,256);
    if(!rc)rc=mbedtls_gcm_auth_decrypt(&ctx,n,bytesOf(nonce),nonce.size(),bytesOf(aad),aad.size(),
            bytesOf(sealed)+vaultHeader+n,vaultTag,bytesOf(sealed)+vaultHeader,bytesOf(plain));
    mbedtls_gcm_free(&ctx);mbedtls_platform_zeroize(key,sizeof key);
    if(rc||!printable(plain,8192)){clear(plain);return false;}
    token=std::move(plain);return true;
}
inline bool readVault(const string&path,string&sealed){
    sealed.clear();FILE*f=fopen(path.c_str(),"rb");if(!f)return false;
    string buf(vaultMax+1,0);size_t n=fread(buf.data(),1,buf.size(),f);
    bool ok=!ferror(f)&&n>vaultHeader+vaultTag&&n<=vaultMax;
    if(fclose(f)||!ok)return false;
    buf.resize(n);sealed=std::move(buf);return true;
}
// Use uniquely named temp and backup; never overwrite an unrelated file.
inline bool storeVault(const string&path,const string&sealed,const string&suffix,bool replace){
    if(sealed.size()<=vaultHeader+vaultTag||sealed.size()>vaultMax||suffix.empty()||
       suffix.find_first_not_of("0123456789ABCDEF")!=string::npos)return false;
    struct stat st{};bool exists=stat(path.c_str(),&st)==0;
    if(exists&&!replace)return false;
    if(!exists&&errno!=ENOENT)return false;
    if(exists&&!S_ISREG(st.st_mode))return false;
    string temp=path+".tmp-"+suffix,backup=path+".bak-"+suffix;
    if(stat(temp.c_str(),&st)==0||errno!=ENOENT||stat(backup.c_str(),&st)==0||errno!=ENOENT)return false;
    FILE*f=fopen(temp.c_str(),"wb");if(!f)return false;
    bool ok=fwrite(sealed.data(),1,sealed.size(),f)==sealed.size()&&fflush(f)==0;
    if(fclose(f)||!ok){remove(temp.c_str());return false;}
    string check;if(!readVault(temp,check)||check!=sealed){remove(temp.c_str());return false;}
    if(exists&&rename(path.c_str(),backup.c_str())){remove(temp.c_str());return false;}
    if(rename(temp.c_str(),path.c_str())){
        if(exists)rename(backup.c_str(),path.c_str());
        remove(temp.c_str());return false;
    }
    if(exists)remove(backup.c_str());
    return true;
}
}
