#pragma once
#include "layout_operations.hpp"
namespace nx {
inline constexpr size_t historyLimit=3;
struct RetireAction{const LocatedArchive*latest;const LocatedArchive*old;};
inline bool planHistory(const DriveLayout&l,const Slots&current,const std::vector<LocatedArchive>&archives,std::vector<RetireAction>&plan){
    plan.clear();if(!l.validate())return false;
    std::map<SlotKey,std::vector<const LocatedArchive*>> groups;std::set<string> ids;
    for(auto&a:archives){
        if(!l.belongs(a.parent,a.key)||!safeid(a.version.id)||!markerValid(a.version.marker)||!hexOnly(a.version.sha256Checksum,64)||chronological(a.version.created).empty()||!ids.insert(a.version.id).second)return false;
        groups[slotKey(a.key)].push_back(&a);
    }
    if(groups.size()!=current.size())return false;
    std::vector<RetireAction> pending;
    for(auto&kv:groups){
        auto found=current.find(kv.first);if(found==current.end())return false;auto&v=kv.second;
        std::set<string>times,markers;const LocatedArchive*latest=nullptr;std::vector<const LocatedArchive*>history;
        for(auto*a:v){
            if(!times.insert(chronological(a->version.created)).second||!markers.insert(a->version.marker).second)return false;
            bool newest=a->version.id==found->second.id;string parent,name;
            if(!desiredArchive(l,*a,newest,parent,name)||a->parent!=parent||a->name!=name)return false;
            if(newest){if(!sameVersion(a->version,found->second)||latest)return false;latest=a;}
            else history.push_back(a);
        }
        if(!latest)return false;
        string newestTime=chronological(latest->version.created);
        for(auto*a:history)if(chronological(a->version.created)>=newestTime)return false;
        std::sort(history.begin(),history.end(),[](auto*a,auto*b){return chronological(a->version.created)>chronological(b->version.created);});
        for(size_t i=historyLimit;i<history.size();i++)pending.push_back({latest,history[i]});
    }
    plan=std::move(pending);return true;
}
inline const string retentionFields=archiveFields+",trashed,ownedByMe,capabilities(canTrash)";
inline bool retentionIdentity(const Wire&r,const DriveLayout&l,const LocatedArchive&expected,bool trashed,bool needTrash){
    if(r.net||r.http!=200)return false;
    auto j=parse(r.body);auto t=get(j.get(),"trashed");
    if(trashed?!cJSON_IsTrue(t):!cJSON_IsFalse(t))return false;
    if(!cJSON_IsTrue(get(j.get(),"ownedByMe")))return false;
    if(needTrash&&!cJSON_IsTrue(get(get(j.get(),"capabilities"),"canTrash")))return false;
    LocatedArchive actual;bool owned=false;return decodeLocated(j.get(),l,actual,owned)&&owned&&sameArchive(expected,actual)&&expected.name==actual.name&&expected.parent==actual.parent;
}
// Re-read current and victim independently just before each reversible metadata
// update. Never issue DELETE or emptyTrash, or act on a file outside History.
template<class Request>
bool applyHistory(const DriveLayout&l,const Slots&current,const std::vector<LocatedArchive>&archives,Request request,size_t&retired){
    retired=0;std::vector<RetireAction>plan;if(!planHistory(l,current,archives,plan))return false;
    for(auto&a:plan){
        const string latestUrl=files+"/"+a.latest->version.id+"?fields="+escape(retentionFields);
        const string oldUrl=files+"/"+a.old->version.id+"?fields="+escape(retentionFields);
        if(!retentionIdentity(request("GET",latestUrl,""),l,*a.latest,false,false)||!retentionIdentity(request("GET",oldUrl,""),l,*a.old,false,true))return false;
        auto r=request("PATCH",oldUrl,"{\"trashed\":true}");
        if(!retentionIdentity(r,l,*a.old,true,false))return false;
        ++retired;
    }return true;
}
// Worker only retrieves metadata for one exact slot; never allocate every
// historical object for the whole library on the 6 MiB heap.
inline bool listRetentionSlot(Drive&d,const DriveLayout&l,const GameKey&k,std::vector<LocatedArchive>&out){
    out.clear();if(!l.validate()||!k.title||!hexOnly(k.profile,32))return false;
    auto p=l.find(k.title,k.profile,"profile"),h=l.find(k.title,k.profile,"history");if(!p||!h)return false;
    std::vector<LocatedArchive>result;std::set<string>pages;
    string q="trashed = false and "+property("nxcloudStatus","verified")+" and "+property("nxcloudTitle",hex64(k.title))+" and "+property("nxcloudProfile",k.profile)+" and ("+property("nxcloudDiagnostic","real-save-v1")+" or "+property("nxcloudDiagnostic","real-save-v2")+")",page;
    for(unsigned pass=0;pass<8;pass++){
        Response r;if(!d.call("history-slot-list",r,"GET",files+"?spaces=drive&pageSize=100&fields="+escape("nextPageToken,incompleteSearch,files("+archiveFields+")")+"&q="+escape(q)+(page.empty()?"":"&pageToken="+escape(page))))return false;
        auto j=parse(r.data);auto a=get(j.get(),"files");
        if(!cJSON_IsArray(a)||cJSON_GetArraySize(a)>100||(get(j.get(),"incompleteSearch")&&!cJSON_IsFalse(get(j.get(),"incompleteSearch"))))return false;
        for(int i=0;i<cJSON_GetArraySize(a);i++){LocatedArchive entry;bool owned=false;
            if(!decodeLocated(cJSON_GetArrayItem(a,i),l,entry,owned)||!owned||!sameKey(k,entry.key)||result.size()>=256)return false;
            result.push_back(std::move(entry));
        }
        page=str(j.get(),"nextPageToken");if(page.empty()){out=std::move(result);return true;}
        if(page.size()>4096||!pages.insert(page).second)return false;
    }return false;
}
}
