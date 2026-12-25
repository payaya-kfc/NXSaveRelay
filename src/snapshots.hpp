#pragma once
#include "archive.hpp"
namespace nx {
struct SnapMeta { string id,marker,created; };
inline bool markerValid(const string&s){return s.size()==16&&s.find_first_not_of("0123456789ABCDEF")==string::npos;}
inline string snapName(const string&marker){return "NXCloud-Snapshot-"+marker+".bin";}
inline string snapProps(const string&marker,const string&status){
    return "{\"nxcloudDiagnostic\":\"snapshot-v1\",\"nxcloudStatus\":\""+status+"\",\"nxcloudMarker\":\""+marker+"\"}";
}
struct Snapshots {
    Drive& d;
    uint64_t last=0;
    bool folder(bool create,string&dir){
        if(!d.lookup(true,"",dir))return false;
        if(!dir.empty())return true;
        if(!create)return d.fail("No NXCloud folder. Create a test snapshot first.");
        Response r;
        if(!d.call("snapshot-folder-create",r,"POST",files+"?fields=id","application/json",
            "{\"name\":\"NXCloud\",\"mimeType\":\""+folderMime+"\",\"appProperties\":{\"nxcloudDiagnostic\":\"folder-v1\"}}"))return false;
        auto j=parse(r.data);dir=str(j.get(),"id");return safeid(dir)||d.fail("Invalid folder ID.");
    }
    bool list(const string&dir,std::vector<SnapMeta>&out){
        out.clear();Response r;
        string q="trashed = false and '"+dir+"' in parents and appProperties has { key='nxcloudDiagnostic' and value='snapshot-v1' } and appProperties has { key='nxcloudStatus' and value='verified' }";
        if(!d.call("snapshot-list",r,"GET",files+"?spaces=drive&pageSize=2&orderBy="+escape("createdTime desc")+
            "&fields="+escape("nextPageToken,incompleteSearch,files(id,name,mimeType,createdTime,appProperties)")+"&q="+escape(q)))return false;
        auto j=parse(r.data);auto a=get(j.get(),"files");int n=cJSON_GetArraySize(a);
        if(!cJSON_IsArray(a)||(get(j.get(),"incompleteSearch")&&!cJSON_IsFalse(get(j.get(),"incompleteSearch")))||
           n>2||(n<2&&!str(j.get(),"nextPageToken").empty()))return d.fail("Incomplete snapshot search. Stopped.");
        for(int i=0;i<n;i++){
            auto e=cJSON_GetArrayItem(a,i);auto props=get(e,"appProperties");
            SnapMeta m{str(e,"id"),str(props,"nxcloudMarker"),str(e,"createdTime")};
            if(!safeid(m.id)||!markerValid(m.marker)||!printable(m.created,64)||str(e,"name")!=snapName(m.marker)||
                str(e,"mimeType")!=octet||str(props,"nxcloudDiagnostic")!="snapshot-v1"||str(props,"nxcloudStatus")!="verified"||
                (!out.empty()&&(m.id==out.back().id||m.marker==out.back().marker||m.created>=out.back().created)))
                return d.fail("Ambiguous snapshot metadata. Stopped.");
            out.push_back(std::move(m));
        }
        return true;
    }
    bool download(const SnapMeta&m,string&arc,uint64_t&seed){
        Response r;Entries entries;
        if(!d.call("snapshot-download",r,"GET",files+"/"+m.id+"?alt=media"))return false;
        arc=std::move(r.data);
        if(!decodeSnapshot(arc,seed,entries)||hex64(seed)!=m.marker)return d.fail("Snapshot archive failed integrity check.");
        return true;
    }
    bool backup(uint64_t seed){
        d.error.clear();last=0;
        string dir;if(!folder(true,dir))return false;
        std::vector<SnapMeta> before;if(!list(dir,before))return false;
        if(!seed)return d.fail("Invalid test marker.");
        string marker=hex64(seed),arc=encodeSnapshot(seed,sample(seed));
        if(arc.empty()||std::any_of(before.begin(),before.end(),[&](const SnapMeta&m){return m.marker==marker;}))
            return d.fail("Could not create a distinct snapshot.");
        Response r;progress("Preparing a new immutable snapshot...");
        if(!d.call("snapshot-generate-id",r,"GET",files+"/generateIds?count=1&space=drive"))return false;
        auto j=parse(r.data);auto ids=get(j.get(),"ids");
        auto id=cJSON_GetArrayItem(ids,0);string fid=cJSON_IsString(id)&&id->valuestring?id->valuestring:"";
        if(!cJSON_IsArray(ids)||cJSON_GetArraySize(ids)!=1||!safeid(fid))return d.fail("Invalid generated Drive ID.");
        string boundary="nxcloud_snapshot_"+marker;
        if(arc.find(boundary)!=string::npos)return d.fail("Archive boundary conflict.");
        string meta="{\"id\":\""+fid+"\",\"name\":\""+snapName(marker)+"\",\"parents\":[\""+dir+"\"],\"mimeType\":\""+octet+
            "\",\"appProperties\":"+snapProps(marker,"staging")+"}";
        string body="--"+boundary+"\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n"+meta+
            "\r\n--"+boundary+"\r\nContent-Type: "+octet+"\r\n\r\n"+arc+"\r\n--"+boundary+"--\r\n";
        progress("Uploading a staged snapshot...");
        if(!d.call("snapshot-stage-create",r,"POST",upload+"?uploadType=multipart&fields=id","multipart/related; boundary="+boundary,body))return false;
        j=parse(r.data);if(str(j.get(),"id")!=fid)return d.fail("Stage ID mismatch; previous snapshots retained.");
        progress("Reading back all files and checking SHA-256...");
        uint64_t verified=0;string recovered;
        if(!download({fid,marker,""},recovered,verified)||recovered!=arc)return d.fail("Stage read-back failed; not marked verified.");
        progress("Marking the verified snapshot...");
        if(!d.call("snapshot-publish",r,"PATCH",files+"/"+fid+"?fields="+escape("id,appProperties"),"application/json",
            "{\"appProperties\":"+snapProps(marker,"verified")+"}"))return false;
        j=parse(r.data);auto props=get(j.get(),"appProperties");
        if(str(j.get(),"id")!=fid||str(props,"nxcloudStatus")!="verified"||str(props,"nxcloudMarker")!=marker)return d.fail("Snapshot commit not confirmed.");
        std::vector<SnapMeta> after;if(!list(dir,after))return false;
        if(after.empty()||after[0].id!=fid||(!before.empty()&&(after.size()<2||after[1].id!=before[0].id)))
            return d.fail("Snapshot order changed. No old snapshot was overwritten.");
        last=seed;
        logstep("PASS snapshot committed marker="+marker+" files=4 bytes="+std::to_string(arc.size())+
            " prior-retained="+(before.empty()?"none":before[0].marker));
        return true;
    }
    bool restore(bool previous,uint64_t attempt,const string&base){
        d.error.clear();last=0;string dir;
        if(!folder(false,dir))return false;
        std::vector<SnapMeta> versions;if(!list(dir,versions))return false;
        size_t index=previous?1:0;
        if(versions.size()<=index)return d.fail(previous?"No previous verified snapshot.":"No verified snapshot yet.");
        progress("Downloading and verifying snapshot...");
        string arc;uint64_t seed=0;if(!download(versions[index],arc,seed))return false;
        progress("Restoring only to a new SD test directory...");
        string dest;
        if(!restoreFixture(base,arc,attempt,dest))return d.fail("Scratch restore failed; no existing directory overwritten.");
        last=seed;logstep("PASS snapshot restored marker="+hex64(seed)+" files=4 target="+dest);
        return true;
    }
};
}
