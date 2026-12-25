#pragma once
#include "game_cloud.hpp"
namespace nx {
inline bool allowReadTransport(const string&method,const string&url,const string&token,const string&body){
    if(method=="POST"&&url==oauth+"token"&&token.empty()&&body.rfind("client_id=",0)==0&&body.size()>=24&&body.substr(body.size()-24)=="grant_type=refresh_token")return true;
    if(method!="GET"||token.empty()||!body.empty())return false;
    if(url.rfind(files+"?spaces=drive&",0)==0)return true;
    if(url.rfind(files+"/",0)!=0||url.size()<=files.size()+11||url.substr(url.size()-10)!="?alt=media")return false;
    return safeid(url.substr(files.size()+1,url.size()-files.size()-11));
}
// Backend adapter contract: resolve identity and immutable versions, then explicit operation.
inline bool panelTransport(bool permitBackup,const string&m,const string&u,const string&t,const string&token,const string&body){
    if(allowReadTransport(m,u,token,body))return true;
    if(!permitBackup||token.empty())return false;
    if(m=="GET"&&u==files+"/generateIds?count=1&space=drive"&&body.empty())return true;
    // Folder creation deliberately blocked: proven NXCloud folder must exist.
    if(m=="POST"&&u==upload+"?uploadType=multipart&fields=id"&&t.rfind("multipart/related; boundary=",0)==0&&!body.empty())return true;
    if(m!="PATCH"||t!="application/json"||body.empty()||u.rfind(files+"/",0)!=0)return false;
    const string suffix="?fields="+escape("id,appProperties");
    if(u.size()<=files.size()+1+suffix.size()||u.substr(u.size()-suffix.size())!=suffix)return false;
    return safeid(u.substr(files.size()+1,u.size()-files.size()-1-suffix.size()));
}
}
