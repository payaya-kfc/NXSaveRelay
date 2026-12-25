#pragma once
#include <string>
#include <vector>
#include <memory>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cstdlib>
#include <algorithm>
#include "cJSON.h"
namespace nx {
using std::string;
using Json=std::unique_ptr<cJSON,decltype(&cJSON_Delete)>;
inline Json parse(const string &s){
    return Json(s.find('\0')==string::npos?cJSON_ParseWithOpts(s.c_str(),nullptr,1):nullptr,cJSON_Delete);
}
inline cJSON* get(const cJSON*o,const char*k){return cJSON_GetObjectItemCaseSensitive(o,k);}
inline string str(const cJSON*o,const char*k){auto p=get(o,k);return cJSON_IsString(p)&&p->valuestring?p->valuestring:"";}
inline int num(const cJSON*o,const char*k,int def=0){auto p=get(o,k);return cJSON_IsNumber(p)?p->valueint:def;}
inline bool printable(const string&s,size_t max){return !s.empty() && s.size()<=max && std::all_of(s.begin(),s.end(),[](unsigned char c){return c>=33 && c<=126;});}
inline bool safeid(const string&s){return printable(s,200)&&s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==string::npos;}
inline void clear(string&s){volatile char*p=s.data();for(size_t i=0;i<s.size();i++)p[i]=0;s.clear();}
inline string escape(const string&s){
    const char h[]="0123456789ABCDEF";string b;
    for(unsigned char c:s){
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~')b+=c;
        else {b+='%';b+=h[c>>4];b+=h[c&15];}
    }return b;
}
const string scope="https://www.googleapis.com/auth/drive.file";
const string oauth="https://oauth2.googleapis.com/";
const string files="https://www.googleapis.com/drive/v3/files";
const string upload="https://www.googleapis.com/upload/drive/v3/files";
const string folderMime="application/vnd.google-apps.folder";
const string octet="application/octet-stream";
const string probe="NXCloud-Drive-Test.bin";
const string prefix="NXCloud diagnostic v1\n";
constexpr size_t bytes=65536;
struct Response{long http=0;int net=0;string data;};
Response transport(const string&method,const string&url,const string&type,const string&body,const string&token);
void logstep(const string&safe);
void progress(const string&safe);
inline string hex64(uint64_t x){char buf[24];snprintf(buf,sizeof(buf),"%016llX",(unsigned long long)x);return buf;}
inline string fixture(uint64_t seed){
    string s=prefix+hex64(seed)+"\n";
    s.reserve(bytes);
    // Non-secret deterministic test pattern. No save or user data.
    while(s.size()<bytes){seed=seed*6364136223846793005ULL+1442695040888963407ULL;s+=char(seed>>56);}
    return s;
}
inline bool valid(const string&s,uint64_t&seed){
    if(s.size()!=bytes||s.compare(0,prefix.size(),prefix)!=0)return false;
    auto h=s.substr(prefix.size(),16);
    if(h.find_first_not_of("0123456789ABCDEF")!=string::npos)return false;
    seed=strtoull(h.c_str(),nullptr,16);return s==fixture(seed);
}
struct Drive {
    string id,secret,device,token,refreshToken,code,verify,error;
    int interval=5,ttl=0,life=0;
    bool waiting=false;
    uint64_t last=0;
    void cancel(){clear(device);clear(code);verify.clear();waiting=false;}
    void logout(){cancel();clear(token);clear(refreshToken);life=0;last=0;}
    ~Drive(){logout();clear(secret);}
    bool fail(string msg){error=msg;logstep("FAIL "+msg);return false;}
    bool config(const string&raw){
        auto json=parse(raw);auto o=get(json.get(),"installed");if(!o)o=json.get();
        id=str(o,"client_id");secret=str(o,"client_secret");
        const string end=".apps.googleusercontent.com";
        return printable(id,256)&&id.size()>end.size()&&id.compare(id.size()-end.size(),end.size(),end)==0&&printable(secret,256);
    }
    bool call(const string&step,Response&r,const string&method,const string&url,const string&type="",const string&body="",bool auth=true){
        if(auth&&(!printable(token,8192)||url.rfind("https://www.googleapis.com/",0)!=0))return fail("Link Google first.");
        if(!auth&&url!=oauth+"device/code"&&url!=oauth+"token")return fail("Unexpected OAuth URL.");
        r=transport(method,url,type,body,auth?token:"");
        logstep(step+" HTTP="+std::to_string(r.http)+" curl="+std::to_string(r.net));
        if(r.net)return fail("Network or TLS error "+std::to_string(r.net)+". Check Wi-Fi and system time.");
        if(r.http==200||r.http==201)return true;
        if(!auth)return false;
        if(r.http==401){logout();return fail("Authorization expired. Link again.");}
        if(r.http==403)return fail("Access denied. Check Drive API, scope and quota.");
        return fail("Drive HTTP "+std::to_string(r.http)+". No automatic retry.");
    }
    bool oauthFailure(const string&stage,long http,const cJSON *json){
        // Only display known enum values. Never copy arbitrary server text to the report.
        string tag=json?"unknown JSON error":"non-JSON response";
        auto code=str(json,"error");
        auto nested=get(json,"error");
        if(cJSON_IsObject(nested)){
            tag="nested API error";
            code=str(nested,"status");
        }
        if(json){
            string shape="JSON fields";
            for(auto key:{"error","error_description","error_code","status","statusCode","code","message","detail","path","timestamp","success","errors","ok","data","result"})
                if(get(json,key))shape+=" "+string(key);
            logstep(stage+" "+shape);
            auto detail=str(json,"detail"),msg=str(json,"message"),desc=str(json,"error_description");
            if(detail=="Not Found"||msg=="Not Found"||code=="Not Found")tag="route not found";
            if(desc=="The OAuth client was not found.")tag="client not found";
            if(desc.find("client type")!=string::npos)tag="check client type";
        }
        for(auto known:{"NOT_FOUND","UNAUTHENTICATED","PERMISSION_DENIED","INVALID_ARGUMENT","RESOURCE_EXHAUSTED","not_found","invalid_client","unauthorized_client","invalid_scope","invalid_request",
            "access_denied","invalid_grant","expired_token","invalid_device_code","invalid_user_code",
            "rate_limit_exceeded","temporarily_unavailable","server_error","deleted_client",
            "disabled_client","org_internal","admin_policy_enforced","unsupported_grant_type"})
            if(code==known)tag=known;
        if(http>=300&&http<400)tag="redirect blocked";
        if(http==429)tag="rate limited";
        return fail(stage+" HTTP "+std::to_string(http)+" / "+tag);
    }
    bool begin(){
        logout();error.clear();Response r;
        if(!call("device",r,"POST",oauth+"device/code","application/x-www-form-urlencoded",
            "client_id="+escape(id)+"&scope="+escape(scope),false)){
            if(r.net)return false;
            auto j=parse(r.data);
            return oauthFailure("Device",r.http,j.get());
        }
        auto j=parse(r.data);device=str(j.get(),"device_code");code=str(j.get(),"user_code");
        verify=str(j.get(),"verification_url");if(verify.empty())verify=str(j.get(),"verification_uri");
        ttl=num(j.get(),"expires_in");interval=num(j.get(),"interval",5);
        bool trusted=false;
        for(const char*base:{"https://www.google.com/","https://google.com/","https://accounts.google.com/"})
            if(verify.rfind(base,0)==0)trusted=true;
        if(!trusted||!printable(verify,70)||!printable(device,4096)||!printable(code,40)||ttl<1||ttl>3600||interval<1||interval>ttl){
            cancel();return fail("Unexpected Google device response.");
        }
        waiting=true;return true;
    }
    bool poll(){
        if(!waiting)return false;
        Response r;
        string form="client_id="+escape(id)+"&client_secret="+escape(secret)+"&device_code="+escape(device)+
                    "&grant_type=urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code";
        bool ok=call("approval",r,"POST",oauth+"token","application/x-www-form-urlencoded",form,false);
        clear(form);auto j=parse(r.data);clear(r.data);
        if(!ok){
            if(r.net){cancel();return false;}
            string e=str(j.get(),"error");
            if(e=="authorization_pending")return false;
            if(e=="slow_down"){interval+=5;return false;}
            cancel();return oauthFailure("Approval",r.http,j.get());
        }
        cancel();token=str(j.get(),"access_token");life=num(j.get(),"expires_in");
        string granted=str(j.get(),"scope");
        if(!printable(token,8192)||life<30||life>86400||str(j.get(),"token_type")!="Bearer"||
            (!granted.empty()&&granted!=scope)){
            logout();return fail("Check the OAuth scope and token response.");
        }
        refreshToken=str(j.get(),"refresh_token");
        if(!printable(refreshToken,8192))clear(refreshToken);
        logstep(refreshToken.empty()?"Linked for this session; no refresh token":"Linked for this session; refresh token available");return true;
    }
    bool refreshWith(const string&saved){
        logout();error.clear();
        if(!printable(saved,8192))return fail("Saved login invalid.");
        string form="client_id="+escape(id)+"&client_secret="+escape(secret)+"&refresh_token="+escape(saved)+"&grant_type=refresh_token";
        Response r;bool ok=call("saved-login",r,"POST",oauth+"token","application/x-www-form-urlencoded",form,false);
        clear(form);auto j=parse(r.data);clear(r.data);
        if(!ok){if(r.net)return false;return oauthFailure("Saved login",r.http,j.get());}
        token=str(j.get(),"access_token");life=num(j.get(),"expires_in");
        string granted=str(j.get(),"scope");
        if(!printable(token,8192)||life<30||life>86400||str(j.get(),"token_type")!="Bearer"||
           (!granted.empty()&&granted!=scope)){logout();return fail("Saved login scope or token invalid.");}
        refreshToken=str(j.get(),"refresh_token");
        if(refreshToken.empty())refreshToken=saved;
        if(!printable(refreshToken,8192)){logout();return fail("Refresh token invalid.");}
        logstep("PASS saved login refreshed");return true;
    }
    bool lookup(bool folder,const string&parent,string&out){
        out.clear();
        const string role=folder?"folder-v1":"probe-v1",mime=folder?folderMime:octet,name=folder?"NXCloud":probe;
        string q="trashed = false and appProperties has { key='nxcloudDiagnostic' and value='"+role+"' }";
        if(!folder)q+=" and '"+parent+"' in parents";
        Response r;
        if(!call(folder?"find-folder":"find-probe",r,"GET",files+"?spaces=drive&pageSize=2&fields="+
            escape("nextPageToken,incompleteSearch,files(id,name,mimeType)")+"&q="+escape(q)))return false;
        auto j=parse(r.data);auto list=get(j.get(),"files");
        if(!cJSON_IsArray(list)||cJSON_IsTrue(get(j.get(),"incompleteSearch"))||!str(j.get(),"nextPageToken").empty()||
            cJSON_GetArraySize(list)>1)return fail("Ambiguous or incomplete Drive search. Stopped.");
        if(!cJSON_GetArraySize(list))return true;
        auto file=cJSON_GetArrayItem(list,0);
        if(str(file,"mimeType")!=mime||str(file,"name")!=name)return fail("Tagged item was renamed or changed. Stopped.");
        out=str(file,"id");return safeid(out)||fail("Invalid Drive ID.");
    }
    bool read(const string&file,string&body){
        Response r;
        if(!call("download",r,"GET",files+"/"+file+"?alt=media"))return false;
        body=std::move(r.data);
        uint64_t verified=0;
        if(!valid(body,verified))return fail("Invalid test file. Verification stopped.");
        last=verified;
        return true;
    }
    bool write(string&file,const string&dir,uint64_t seed){
        last=0;
        bool create=file.empty();
        string expected=fixture(seed),boundary="nxcloud_test_"+hex64(seed);
        string path=upload+(create?"":"/"+file)+"?uploadType="+(create?"multipart":"media")+"&fields=id";
        string body=expected,type=octet;
        if(create){
            type="multipart/related; boundary="+boundary;
            body="--"+boundary+"\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n"+
                "{\"name\":\""+probe+"\",\"parents\":[\""+dir+"\"],\"mimeType\":\""+octet+
                "\",\"appProperties\":{\"nxcloudDiagnostic\":\"probe-v1\"}}\r\n--"+boundary+
                "\r\nContent-Type: "+octet+"\r\n\r\n"+expected+"\r\n--"+boundary+"--\r\n";
        }
        Response r;
        if(!call(create?"create-probe":"update-probe",r,create?"POST":"PATCH",path,type,body))return false;
        auto j=parse(r.data);auto result=str(j.get(),"id");
        if(!safeid(result)||(!create&&result!=file))return fail("Unexpected Drive file ID. Stop and verify.");
        file=result;
        string got;if(!read(file,got))return false;
        if(got!=expected){last=0;return fail("Read-back mismatch. Stop and verify.");}
        logstep("PASS 65536 bytes seed="+hex64(seed));return true;
    }
    bool run(bool writable,uint64_t seed){
        error.clear();last=0;
        string dir,file,data;
        progress("Looking for the NXCloud test folder...");
        if(!lookup(true,"",dir))return false;
        if(dir.empty()){
            if(!writable)return fail("Test folder not found for this Google account and app.");
            Response r;
            if(!call("create-folder",r,"POST",files+"?fields=id","application/json",
                "{\"name\":\"NXCloud\",\"mimeType\":\""+folderMime+"\",\"appProperties\":{\"nxcloudDiagnostic\":\"folder-v1\"}}"))return false;
            auto j=parse(r.data);dir=str(j.get(),"id");if(!safeid(dir))return fail("No valid folder ID.");
        }
        if(!lookup(false,dir,file))return false;
        if(!file.empty()){
            progress("Checking the existing test file...");
            if(!read(file,data))return false;
            logstep("PASS prior test seed="+hex64(last));
            if(!writable)return true;
            if(last==seed)seed++;
        }else if(!writable)return fail("No test file found. No changes made.");
        progress("Pass 1 of 2: writing and checking 64 KiB...");
        if(!write(file,dir,seed))return false;
        progress("Pass 2 of 2: updating the same file and checking again...");
        if(!write(file,dir,seed+1))return false;
        logstep("PASS same-file update and download");return true;
    }
};
}
