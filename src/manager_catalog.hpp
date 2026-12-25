#pragma once
#include "drive_layout.hpp"
#include <map>
namespace nx {
using SlotKey=std::pair<uint64_t,string>;
using Slots=std::map<SlotKey,CloudVersion>;
inline SlotKey slotKey(const GameKey&k){return {k.title,k.profile};}
enum class SaveState { Unknown, LocalOnly, CloudOnly, Different, Synced, ChecksumUnavailable, Waiting, Checking, EmptyLocal };
struct Actions {bool upload=false,download=false;};
inline Actions actions(SaveState s){return {s==SaveState::LocalOnly||s==SaveState::Different||s==SaveState::ChecksumUnavailable,s==SaveState::CloudOnly||s==SaveState::Different||s==SaveState::ChecksumUnavailable||s==SaveState::EmptyLocal};}
inline SaveState metadataState(const CloudVersion&v,const StreamInfo&local){
    if(!markerValid(v.marker)||hex64(local.marker)!=v.marker||!hexOnly(local.fullDigest,64))return SaveState::Unknown;
    const auto checksum=archiveChecksum(v.sha256Checksum);
    if(checksum.empty())return SaveState::ChecksumUnavailable;
    return v.bytes==local.archive&&checksum==local.fullDigest?SaveState::Synced:SaveState::Different;
}
inline bool scanCatalog(Drive&d,Slots&result,DriveLayout&layout,std::vector<LocatedArchive>*archives=nullptr,const GameKey*onlySlot=nullptr){
    result.clear();layout={};if(archives)archives->clear();
    string root;if(!d.lookup(true,"",root))return false;if(root.empty())return true;
    if(!listLayout(d,root,layout))return false;
    Slots found;std::vector<LocatedArchive> all;std::set<string> ids,pages;string page;
    string q="trashed = false and "+property("nxcloudStatus","verified")+" and ("+property("nxcloudDiagnostic","real-save-v1")+" or "+property("nxcloudDiagnostic","real-save-v2")+")";
    // A root-only catalog is accepted solely for migration; new writes are structured.
    // A mixed library is identified by private tags and validated parent IDs.
    if(layout.dirs.empty())q+=" and '"+root+"' in parents";
    for(unsigned pass=0;pass<40;pass++){
        Response r;if(!d.call("manager-catalog",r,"GET",files+"?spaces=drive&pageSize=100&fields="+escape("nextPageToken,incompleteSearch,files("+archiveFields+")")+"&q="+escape(q)+(page.empty()?"":"&pageToken="+escape(page))))return false;
        auto j=parse(r.data);auto a=get(j.get(),"files");if(!cJSON_IsArray(a)||cJSON_GetArraySize(a)>100||(get(j.get(),"incompleteSearch")&&!cJSON_IsFalse(get(j.get(),"incompleteSearch"))))return false;
        for(int i=0;i<cJSON_GetArraySize(a);i++){
            LocatedArchive entry;bool owned=false;if(!decodeLocated(cJSON_GetArrayItem(a,i),layout,entry,owned))return false;if(!owned)continue;
            auto&v=entry.version;if(!ids.insert(v.id).second)return false;
            auto k=slotKey(entry.key);auto it=found.find(k);
            if(it==found.end())found.emplace(k,v);
            else {const auto candidate=chronological(v.created),current=chronological(it->second.created);
                if(candidate==current)return false;
                if(candidate>current)it->second=v;
            }
            if(archives&&(!onlySlot||sameKey(entry.key,*onlySlot))){if(onlySlot&&all.size()>=256)return false;all.push_back(std::move(entry));}
        }
        page=str(j.get(),"nextPageToken");if(page.empty()){result=std::move(found);if(archives)*archives=std::move(all);return true;}
        if(page.size()>4096||!pages.insert(page).second)return false;
    }return false;
}
inline bool listCatalog(Drive&d,Slots&result){DriveLayout layout;return scanCatalog(d,result,layout);}
}
