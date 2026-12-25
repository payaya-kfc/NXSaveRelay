#pragma once
#include "game_cloud.hpp"
namespace nx {
constexpr uint64_t v2ArchiveMax=128ULL*1024*1024;
struct CloudVersion{string id,marker,created,kind;uint64_t bytes=0;string sha256Checksum{};};
// Drive createdTime is RFC3339 UTC. Normalize fractional seconds to keep
// 13:00:00.123Z newer than 13:00:00Z, rather than comparing those strings raw.
inline string chronological(const string&s){
    if(s.size()<20||s.size()>30||s[4]!='-'||s[7]!='-'||s[10]!='T'||s[13]!=':'||s[16]!=':'||s.back()!='Z')return {};
    for(size_t i=0;i<19;i++)if(i!=4&&i!=7&&i!=10&&i!=13&&i!=16&&(s[i]<'0'||s[i]>'9'))return {};
    if(s.size()!=20&&s[19]!='.')return {};
    string frac=s.size()==20?"":s.substr(20,s.size()-21);
    if(s.size()!=20&&(frac.empty()||frac.size()>9||frac.find_first_not_of("0123456789")!=string::npos))return {};
    frac.resize(9,'0');return s.substr(0,19)+frac;
}
inline bool sameVersion(const CloudVersion&a,const CloudVersion&b){
    return a.id==b.id&&a.marker==b.marker&&a.kind==b.kind&&a.created==b.created&&a.bytes==b.bytes&&a.sha256Checksum==b.sha256Checksum;
}
struct CloudVersions{GameKey key;std::vector<CloudVersion>items;bool valid=false;};
inline bool parseDecimal(const string&s,uint64_t&v){v=0;if(s.empty())return false;for(char c:s){if(c<'0'||c>'9'||v>(UINT64_MAX-unsigned(c-'0'))/10)return false;v=v*10+unsigned(c-'0');}return true;}
inline bool parseCloudVersions(const string&body,const GameKey&key,const string&role,std::vector<CloudVersion>&out){
    out.clear();auto j=parse(body);auto a=get(j.get(),"files");int n=cJSON_GetArraySize(a);if(!cJSON_IsArray(a)||n>2||(get(j.get(),"incompleteSearch")&&!cJSON_IsFalse(get(j.get(),"incompleteSearch")))||(n<2&&!str(j.get(),"nextPageToken").empty()))return false;
    for(int i=0;i<n;i++){auto e=cJSON_GetArrayItem(a,i);auto p=get(e,"appProperties");CloudVersion v{str(e,"id"),str(p,"nxcloudMarker"),str(e,"createdTime"),role,0};if(!safeid(v.id)||!markerValid(v.marker)||chronological(v.created).empty()||!parseDecimal(str(e,"size"),v.bytes)||v.bytes<92||v.bytes>(role=="real-save-v1"?realMax:v2ArchiveMax)||str(e,"name")!=realName(key,v.marker)||str(e,"mimeType")!=octet||str(p,"nxcloudDiagnostic")!=role||str(p,"nxcloudStatus")!="verified"||str(p,"nxcloudTitle")!=hex64(key.title)||str(p,"nxcloudProfile")!=key.profile||(!out.empty()&&(chronological(v.created)>=chronological(out.back().created)||v.id==out.back().id||v.marker==out.back().marker)))return false;out.push_back(std::move(v));}
    return true;
}
inline bool listRole(Drive&d,const string&dir,const GameKey&key,const string&role,std::vector<CloudVersion>&out){Response r;string q="trashed = false and '"+dir+"' in parents";for(auto&x:std::vector<std::pair<string,string>>{{"nxcloudDiagnostic",role},{"nxcloudStatus","verified"},{"nxcloudTitle",hex64(key.title)},{"nxcloudProfile",key.profile}})q+=" and appProperties has { key='"+x.first+"' and value='"+x.second+"' }";
 return d.call("stream-version-list",r,"GET",files+"?spaces=drive&pageSize=2&orderBy="+escape("createdTime desc")+"&fields="+escape("nextPageToken,incompleteSearch,files(id,name,mimeType,size,createdTime,appProperties)")+"&q="+escape(q))&&parseCloudVersions(r.data,key,role,out);}
inline bool listAll(Drive&d,const GameKey&key,CloudVersions&out){out={};if(d.token.empty()||!key.title||!hexOnly(key.profile,32))return false;Snapshots folders{d};string dir;std::vector<CloudVersion>a,b;if(!folders.folder(false,dir)||!listRole(d,dir,key,"real-save-v1",a)||!listRole(d,dir,key,"real-save-v2",b))return false;a.insert(a.end(),b.begin(),b.end());std::set<string>ids,markers;for(auto&v:a)if(!ids.insert(v.id).second||!markers.insert(v.marker).second)return false;std::sort(a.begin(),a.end(),[](const auto&x,const auto&y){auto a=chronological(x.created),b=chronological(y.created);return a>b||(a==b&&x.marker<y.marker);});out.key=key;out.items=std::move(a);out.valid=true;return true;}
}
