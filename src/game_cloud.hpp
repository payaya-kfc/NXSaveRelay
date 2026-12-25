#pragma once
#include "game_archive.hpp"
#include "snapshots.hpp"
namespace nx {
inline string realName(const GameKey&k,const string&marker){return "NXCloud-Save-"+hex64(k.title)+"-"+marker+".bin";}
inline string realProps(const GameKey&k,const string&marker,const string&status){
    return "{\"nxcloudDiagnostic\":\"real-save-v1\",\"nxcloudStatus\":\""+status+"\",\"nxcloudTitle\":\""+hex64(k.title)+
       "\",\"nxcloudProfile\":\""+k.profile+"\",\"nxcloudMarker\":\""+marker+"\"}";
}
struct GameCloud {
    Drive&d;uint64_t last=0;
    bool list(const string&dir,const GameKey&k,std::vector<SnapMeta>&out){
        out.clear();Response r;
        string q="trashed = false and '"+dir+"' in parents";
        for(auto&x:std::vector<std::pair<string,string>>{{"nxcloudDiagnostic","real-save-v1"},{"nxcloudStatus","verified"},{"nxcloudTitle",hex64(k.title)},{"nxcloudProfile",k.profile}})
            q+=" and appProperties has { key='"+x.first+"' and value='"+x.second+"' }";
        if(!d.call("real-save-list",r,"GET",files+"?spaces=drive&pageSize=2&orderBy="+escape("createdTime desc")+
            "&fields="+escape("nextPageToken,incompleteSearch,files(id,name,mimeType,createdTime,appProperties)")+"&q="+escape(q)))return false;
        auto j=parse(r.data);auto a=get(j.get(),"files");int n=cJSON_GetArraySize(a);
        if(!cJSON_IsArray(a)||(get(j.get(),"incompleteSearch")&&!cJSON_IsFalse(get(j.get(),"incompleteSearch")))||n>2||
            (n<2&&!str(j.get(),"nextPageToken").empty()))return d.fail("Incomplete game backup search.");
        for(int i=0;i<n;i++){
            auto e=cJSON_GetArrayItem(a,i);auto props=get(e,"appProperties");
            SnapMeta m{str(e,"id"),str(props,"nxcloudMarker"),str(e,"createdTime")};
            if(!safeid(m.id)||!markerValid(m.marker)||!printable(m.created,64)||str(e,"name")!=realName(k,m.marker)||
                str(e,"mimeType")!=octet||str(props,"nxcloudDiagnostic")!="real-save-v1"||str(props,"nxcloudStatus")!="verified"||
                str(props,"nxcloudTitle")!=hex64(k.title)||str(props,"nxcloudProfile")!=k.profile||
                (!out.empty()&&(m.id==out.back().id||m.marker==out.back().marker||m.created>=out.back().created)))
                return d.fail("Ambiguous or wrong-profile game backup.");
            out.push_back(std::move(m));
        }
        return true;
    }
    bool download(const GameKey&k,const SnapMeta&m,string&arc,uint64_t&marker){
        Response r;GameEntries decoded;
        if(!d.call("real-save-download",r,"GET",files+"/"+m.id+"?alt=media"))return false;
        arc=std::move(r.data);
        return (decodeGame(arc,k,marker,decoded)&&hex64(marker)==m.marker)||d.fail("Game archive integrity or identity mismatch.");
    }
    bool backup(const GameKey&k,uint64_t marker,const string&arc){
        d.error.clear();last=0;uint64_t checked=0;GameEntries decoded;
        if(!decodeGame(arc,k,checked,decoded)||checked!=marker)return d.fail("Invalid local save archive.");
        Snapshots folders{d};string dir;if(!folders.folder(true,dir))return false;
        std::vector<SnapMeta> before;if(!list(dir,k,before))return false;
        string mark=hex64(marker);if(std::any_of(before.begin(),before.end(),[&](const SnapMeta&m){return m.marker==mark;}))return d.fail("Duplicate save marker.");
        Response r;progress("Preparing a new game backup...");
        if(!d.call("real-save-generate-id",r,"GET",files+"/generateIds?count=1&space=drive"))return false;
        auto j=parse(r.data);auto ids=get(j.get(),"ids");auto id=cJSON_GetArrayItem(ids,0);
        string fid=cJSON_IsString(id)&&id->valuestring?id->valuestring:"";
        if(!cJSON_IsArray(ids)||cJSON_GetArraySize(ids)!=1||!safeid(fid))return d.fail("Invalid Drive ID.");
        string boundary="nxcloud_real_save_"+mark;if(arc.find(boundary)!=string::npos)return d.fail("Archive boundary conflict.");
        string meta="{\"id\":\""+fid+"\",\"name\":\""+realName(k,mark)+"\",\"parents\":[\""+dir+"\"],\"mimeType\":\""+octet+"\",\"appProperties\":"+realProps(k,mark,"staging")+"}";
        string body="--"+boundary+"\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n"+meta+
            "\r\n--"+boundary+"\r\nContent-Type: "+octet+"\r\n\r\n"+arc+"\r\n--"+boundary+"--\r\n";
        progress("Uploading save copy to your Drive...");
        if(!d.call("real-save-stage-create",r,"POST",upload+"?uploadType=multipart&fields=id","multipart/related; boundary="+boundary,body))return false;
        j=parse(r.data);if(str(j.get(),"id")!=fid)return d.fail("Stage ID mismatch.");
        progress("Verifying the cloud copy against local bytes...");
        string got;uint64_t verified=0;
        if(!download(k,{fid,mark,""},got,verified)||got!=arc)return d.fail("Cloud read-back failed; stage not published.");
        if(!d.call("real-save-publish",r,"PATCH",files+"/"+fid+"?fields="+escape("id,appProperties"),"application/json",
             "{\"appProperties\":"+realProps(k,mark,"verified")+"}"))return false;
        j=parse(r.data);auto props=get(j.get(),"appProperties");
        if(str(j.get(),"id")!=fid||str(props,"nxcloudStatus")!="verified"||str(props,"nxcloudMarker")!=mark||
           str(props,"nxcloudTitle")!=hex64(k.title)||str(props,"nxcloudProfile")!=k.profile)return d.fail("Game backup commit not confirmed.");
        std::vector<SnapMeta> after;if(!list(dir,k,after))return false;
        if(after.empty()||after[0].id!=fid||(!before.empty()&&(after.size()<2||after[1].id!=before[0].id)))
            return d.fail("Backup order changed; old version not overwritten.");
        last=marker;logstep("PASS real backup title="+hex64(k.title)+" marker="+mark+" entries="+std::to_string(decoded.size())+
            " archive-bytes="+std::to_string(arc.size())+" prior-retained="+(before.empty()?"none":before[0].marker));
        return true;
    }
    bool scratch(const GameKey&k,uint64_t attempt,const string&base){
        d.error.clear();last=0;Snapshots folders{d};string dir;if(!folders.folder(false,dir))return false;
        std::vector<SnapMeta> versions;if(!list(dir,k,versions))return false;
        if(versions.empty())return d.fail("No verified game backup for this profile.");
        progress("Downloading and checking the game backup...");
        string arc;uint64_t marker=0;if(!download(k,versions[0],arc,marker))return false;
        string dest;progress("Restoring to a NEW SD test directory only...");
        if(!realScratch(base,k,arc,attempt,dest))return d.fail("Scratch restore failed, real save untouched.");
        last=marker;logstep("PASS real backup scratch restore title="+hex64(k.title)+" marker="+hex64(marker));return true;
    }
};
}
