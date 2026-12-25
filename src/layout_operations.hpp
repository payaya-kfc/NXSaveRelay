#pragma once
#include "manager_catalog.hpp"
#include "resumable.hpp"
namespace nx {
// Only callers with an explicit organization operation or a verified new
// backup invoke these metadata writes. No delete, upload or permission changes.
template<class Request>
bool ensureLayoutSlot(DriveLayout&l,const GameKey&key,Request request){
    if(!l.validate()||!key.title||!hexOnly(key.profile,32))return false;
    string parent=l.root;
    for(auto kind:{"game","profile","history"}){
        GameKey k{key.title,string(kind)=="game"?"":key.profile};
        auto f=l.find(k.title,k.profile,kind);
        if(f){if(f->parent!=parent)return false;parent=f->id;continue;}
        auto body=layoutFolderBody(l,k,kind,parent,"");if(body.empty())return false;
        Wire r=request("POST",files+"?fields="+escape(folderFields),body);
        if(r.net||(r.http!=200&&r.http!=201))return false;
        auto j=parse(r.body);LayoutFolder folder;
        if(!decodeLayoutFolder(j.get(),l.root,folder)||!sameKey(k,folder.key)||folder.kind!=kind||folder.parent!=parent||folder.name!=desiredFolderName(k,kind,""))return false;
        parent=folder.id;if(!l.add(std::move(folder))||!l.validate())return false;
    }return true;
}
// A new staging object may only use the structured profile folder.
template<class Request>
string ensureUploadParent(DriveLayout&l,const GameKey&key,Request request){
    if(!ensureLayoutSlot(l,key,request))return {};
    auto p=l.find(key.title,key.profile,"profile");
    return p&&p->id!=l.root?p->id:string{};
}
inline bool needsOrganization(const DriveLayout&l,const Slots&current,const std::vector<LocatedArchive>&archives){
    for(auto&a:archives){
        auto it=current.find(slotKey(a.key));string parent,name;
        if(it==current.end()||!desiredArchive(l,a,it->second.id==a.version.id,parent,name)||a.parent!=parent||a.name!=name)return true;
    }
    return false;
}
template<class Request>
bool relocateArchive(const DriveLayout&l,LocatedArchive&a,bool latest,Request request){
    string parent,name;
    if(!l.validate()||!l.belongs(a.parent,a.key)||!safeid(a.version.id)||!desiredArchive(l,a,latest,parent,name)||parent==l.root)return false;
    if(a.parent==parent&&a.name==name)return true;
    // Metadata-only move; require a checksum to verify the payload is unchanged.
    if(!hexOnly(a.version.sha256Checksum,64))return false;
    string url=files+"/"+a.version.id+"?fields="+escape(archiveFields);
    if(a.parent!=parent)url+="&addParents="+escape(parent)+"&removeParents="+escape(a.parent);
    auto r=request("PATCH",url,"{\"name\":"+quoted(name)+"}");
    if(r.net||r.http!=200)return false;
    auto j=parse(r.body);LocatedArchive after;bool owned=false;
    if(!decodeLocated(j.get(),l,after,owned)||!owned||!sameArchive(a,after)||after.parent!=parent||after.name!=name)return false;
    a=std::move(after);return true;
}
template<class Request>
bool organizeArchives(DriveLayout&l,const Slots&current,std::vector<LocatedArchive>&archives,Request request,size_t&changed){
    changed=0;if(!l.validate())return false;
    std::set<SlotKey> needed,haveLatest;for(auto&a:archives){
        auto it=current.find(slotKey(a.key));if(it==current.end()||!l.belongs(a.parent,a.key))return false;
        if(!hexOnly(a.version.sha256Checksum,64))return false; // full preflight before writes
        needed.insert(slotKey(a.key));
        if(it->second.id==a.version.id){if(!sameVersion(it->second,a.version)||!haveLatest.insert(slotKey(a.key)).second)return false;}
    }
    if(haveLatest!=needed)return false;
    for(auto&k:needed)if(!ensureLayoutSlot(l,{k.first,k.second},request))return false;
    // Archive older objects first so the active profile folder ends with exactly one Latest.bin.
    for(bool latest:{false,true})for(auto&a:archives){
        auto it=current.find(slotKey(a.key));if((it->second.id==a.version.id)!=latest)continue;
        auto p=a.parent,n=a.name;if(!relocateArchive(l,a,latest,request))return false;
        if(p!=a.parent||n!=a.name)++changed;
    }
    return true;
}
}
