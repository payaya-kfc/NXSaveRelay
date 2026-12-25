#pragma once
#include "single_slot.hpp"
#include <map>
#include <tuple>
namespace nx {
inline constexpr const char* layoutRole="layout-v2";
inline const string folderFields="id,name,mimeType,parents,appProperties";
inline const string archiveFields="id,name,mimeType,parents,size,createdTime,sha256Checksum,appProperties";
inline string quoted(const string&s){
    Json j(cJSON_CreateString(s.c_str()),cJSON_Delete);if(!j)return {};
    char*p=cJSON_PrintUnformatted(j.get());if(!p)return {};
    string r=p;cJSON_free(p);return r;
}
inline string property(const string&key,const string&value){
    return "appProperties has { key='"+key+"' and value='"+value+"' }";
}
inline string parentId(const cJSON*e){
    auto parents=get(e,"parents");if(!cJSON_IsArray(parents)||cJSON_GetArraySize(parents)!=1)return {};
    auto v=cJSON_GetArrayItem(parents,0);string p=cJSON_IsString(v)&&v->valuestring?v->valuestring:"";return safeid(p)?p:string{};
}
struct LayoutFolder {string id,parent,name,kind;GameKey key;};
using FolderKey=std::tuple<uint64_t,string,string>;
inline FolderKey layoutKey(const LayoutFolder&f){return {f.key.title,f.key.profile,f.kind};}
struct DriveLayout {
    string root;std::map<string,LayoutFolder> dirs;std::map<FolderKey,string> keys;
    const LayoutFolder* find(uint64_t title,const string&profile,const string&kind)const{
        auto i=keys.find({title,profile,kind});if(i==keys.end())return nullptr;
        auto j=dirs.find(i->second);return j==dirs.end()?nullptr:&j->second;
    }
    bool add(LayoutFolder f){
        if(dirs.size()>=1024||!safeid(f.id)||!safeid(f.parent)||f.id==root||f.id==f.parent||!f.key.title||dirs.count(f.id)||keys.count(layoutKey(f)))return false;
        if(f.kind=="game"){if(!f.key.profile.empty())return false;}
        else if((f.kind!="profile"&&f.kind!="history")||!hexOnly(f.key.profile,32))return false;
        keys.emplace(layoutKey(f),f.id);dirs.emplace(f.id,std::move(f));return true;
    }
    bool validate()const{
        if(!safeid(root))return false;
        for(const auto&kv:dirs){auto&f=kv.second;
            if(f.kind=="game"){if(f.parent!=root)return false;}
            else if(f.kind=="profile"){auto p=find(f.key.title,"","game");if(!p||p->id!=f.parent)return false;}
            else {auto p=find(f.key.title,f.key.profile,"profile");if(!p||p->id!=f.parent)return false;}
        }
        return true;
    }
    bool belongs(const string&parent,const GameKey&key)const{
        if(parent==root)return true;
        auto p=dirs.find(parent);return p!=dirs.end()&&(p->second.kind=="profile"||p->second.kind=="history")&&sameKey(p->second.key,key);
    }
};
inline bool decodeLayoutFolder(const cJSON*e,const string&root,LayoutFolder&out){
    const auto*p=get(e,"appProperties");string title=str(p,"nxcloudTitle");out={str(e,"id"),parentId(e),str(e,"name"),str(p,"nxcloudKind"),{0,str(p,"nxcloudProfile")}};
    if(str(e,"mimeType")!=folderMime||str(p,"nxcloudDiagnostic")!=layoutRole||str(p,"nxcloudRoot")!=root||!hexOnly(title,16)||out.name.empty()||out.name.size()>240)return false;
    out.key.title=strtoull(title.c_str(),nullptr,16);return out.key.title!=0&&safeid(out.id)&&safeid(out.parent);
}
inline bool listLayout(Drive&d,const string&root,DriveLayout&out){
    out={};if(!safeid(root))return false;DriveLayout tmp;tmp.root=root;
    string q="trashed = false and "+property("nxcloudDiagnostic",layoutRole)+" and "+property("nxcloudRoot",root),page;std::set<string>pages;
    for(unsigned pass=0;pass<20;pass++){
        Response r;if(!d.call("layout-folders",r,"GET",files+"?spaces=drive&pageSize=100&fields="+escape("nextPageToken,incompleteSearch,files("+folderFields+")")+"&q="+escape(q)+(page.empty()?"":"&pageToken="+escape(page))))return false;
        auto j=parse(r.data);auto a=get(j.get(),"files");if(!cJSON_IsArray(a)||cJSON_GetArraySize(a)>100||(get(j.get(),"incompleteSearch")&&!cJSON_IsFalse(get(j.get(),"incompleteSearch"))))return false;
        for(int i=0;i<cJSON_GetArraySize(a);i++){LayoutFolder f;if(!decodeLayoutFolder(cJSON_GetArrayItem(a,i),root,f)||!tmp.add(std::move(f)))return false;}
        page=str(j.get(),"nextPageToken");if(page.empty()){if(!tmp.validate())return false;out=std::move(tmp);return true;}
        if(page.size()>4096||!pages.insert(page).second)return false;
    }return false;
}
inline string desiredFolderName(const GameKey&k,const string&kind,const string&){
    if(kind=="game")return hex64(k.title);
    if(kind=="profile")return k.profile;
    return "History";
}
inline string layoutFolderBody(const DriveLayout&l,const GameKey&k,const string&kind,const string&parent,const string&label){
    if(!l.validate()||l.root.size()>100||!safeid(parent)||!k.title||(kind!="game"&&kind!="profile"&&kind!="history")||(kind=="game"?!k.profile.empty():!hexOnly(k.profile,32)))return {};
    const string name=desiredFolderName(k,kind,label);
    return "{\"name\":"+quoted(name)+",\"mimeType\":"+quoted(folderMime)+",\"parents\":["+quoted(parent)+"],\"appProperties\":{\"nxcloudDiagnostic\":\"layout-v2\",\"nxcloudRoot\":"+quoted(l.root)+",\"nxcloudKind\":"+quoted(kind)+",\"nxcloudTitle\":"+quoted(hex64(k.title))+(kind=="game"?"":",\"nxcloudProfile\":"+quoted(k.profile))+"}}";
}
inline string historyName(const CloudVersion&v){
    // Stable marker is always present, even if server date format changes.
    string date;for(char c:v.created){if((c>='0'&&c<='9')||c=='-'||c=='T')date+=c;else if(c==':')date+='-';else if(c=='.'||c=='Z')break;}
    if(date.empty()||date.size()>32)date="Save";
    return date+" ["+v.marker+"].bin";
}
struct LocatedArchive {GameKey key;CloudVersion version;string parent,name;};
inline bool sameArchive(const LocatedArchive&a,const LocatedArchive&b){
    return sameKey(a.key,b.key)&&sameVersion(a.version,b.version);
}
inline string archiveChecksum(string s){for(char&c:s)if(c>='a'&&c<='f')c=char(c-'a'+'A');return hexOnly(s,64)?s:string{};}
inline bool decodeLocated(const cJSON*e,const DriveLayout&l,LocatedArchive&out,bool&owned){
    owned=false;out={};const auto*p=get(e,"appProperties");string kind=str(p,"nxcloudDiagnostic");
    if(kind!="real-save-v1"&&kind!="real-save-v2")return true;
    out.parent=parentId(e);
    if(out.parent.empty())return false;
    if(out.parent!=l.root&&!l.dirs.count(out.parent))return true; // unrelated locations never moved
    owned=true;string title=str(p,"nxcloudTitle"),profile=str(p,"nxcloudProfile");
    if(!hexOnly(title,16)||!hexOnly(profile,32))return false;
    out.key={strtoull(title.c_str(),nullptr,16),profile};if(!out.key.title||!l.belongs(out.parent,out.key))return false;
    out.version={str(e,"id"),str(p,"nxcloudMarker"),str(e,"createdTime"),kind,0};
    auto&v=out.version;out.name=str(e,"name");v.sha256Checksum=archiveChecksum(str(e,"sha256Checksum"));
    return safeid(v.id)&&markerValid(v.marker)&&!chronological(v.created).empty()&&parseDecimal(str(e,"size"),v.bytes)&&v.bytes>=92&&v.bytes<=(kind=="real-save-v1"?realMax:v2ArchiveMax)&&str(e,"mimeType")==octet&&str(p,"nxcloudStatus")=="verified"&&
        (out.name==realName(out.key,v.marker)||(out.parent!=l.root&&(out.name=="Latest.bin"||out.name==historyName(v))));
}
inline bool desiredArchive(const DriveLayout&l,const LocatedArchive&a,bool latest,string&parent,string&name){
    auto f=l.find(a.key.title,a.key.profile,latest?"profile":"history");if(!f)return false;parent=f->id;name=latest?"Latest.bin":historyName(a.version);return true;
}
}
