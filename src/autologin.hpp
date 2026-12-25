#pragma once
#include "vault.hpp"
#include "game_archive.hpp"
namespace nx {
// Convenience-only SD cache. The randomly generated passphrase is on the same SD;
// it does NOT protect the account against someone who can read the card.
inline bool existsPath(const string&p){struct stat st{};return stat(p.c_str(),&st)==0;}
inline bool readAutoKey(const string&path,string&key){return readVault(path,key)&&hexOnly(key,64);}
inline bool openAutomatic(const string&keyFile,const string&vaultFile,const string&client,string&token){
    clear(token);string key,sealed;bool ok=readAutoKey(keyFile,key)&&readVault(vaultFile,sealed)&&openVault(key,client,sealed,token);clear(key);clear(sealed);if(!ok)clear(token);return ok;
}
inline bool saveAutomatic(const string&keyFile,const string&vaultFile,const string&client,const string&token,const string&keyRandom,const string&salt,const string&nonce,const string&suffix){
    string key;
    bool hadKey=existsPath(keyFile),hadVault=existsPath(vaultFile);
    if(hadKey){if(!readAutoKey(keyFile,key)){clear(key);return false;}}
    else{if(hadVault||!hexOnly(keyRandom,64))return false;key=keyRandom;if(!storeVault(keyFile,key,suffix,false)){clear(key);return false;}}
    string sealed=sealVault(key,client,token,salt,nonce);clear(key);
    if(sealed.empty()){if(!hadKey)remove(keyFile.c_str());return false;}
    bool ok=storeVault(vaultFile,sealed,suffix,hadVault);clear(sealed);
    if(!ok){if(!hadKey)remove(keyFile.c_str());return false;}
    string check;ok=openAutomatic(keyFile,vaultFile,client,check)&&check==token;clear(check);return ok;
}
inline bool clearAutomatic(const string&keyFile,const string&vaultFile){
    // Remove only the convenience cache; never touch the original protected session.vault.
    bool ok=true;if(existsPath(vaultFile)&&remove(vaultFile.c_str()))ok=false;if(existsPath(keyFile)&&remove(keyFile.c_str()))ok=false;return ok&&!existsPath(vaultFile)&&!existsPath(keyFile);
}
}
