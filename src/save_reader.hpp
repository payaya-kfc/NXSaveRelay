#pragma once
#include <switch.h>
#include "utf8.hpp"
#include "game_cloud.hpp"
namespace nx {
struct SaveRow { FsSaveDataInfo info; GameKey key; string label,profileName; };
inline bool verifiedEmummc(){
    u64 type=0;if(R_FAILED(splInitialize()))return false;
    Result rc=splGetConfig(static_cast<SplConfigItem>(65007),&type);splExit();
    return R_SUCCEEDED(rc)&&(type==1||type==2);
}
inline string safeLabel(const char*s,size_t n){return nxtext::label(s,n);}
inline bool saveCatalog(std::vector<SaveRow>&out){
    out.clear();if(!verifiedEmummc())return false;
    FsSaveDataInfoReader reader{};
    Result rc=fsOpenSaveDataInfoReader(&reader,FsSaveDataSpaceId_User);
    if(R_FAILED(rc)){logstep("save catalog reader rc="+std::to_string(rc));return false;}
    bool ns=R_SUCCEEDED(nsInitialize()),acc=R_SUCCEEDED(accountInitialize(AccountServiceType_Application));
    std::unique_ptr<NsApplicationControlData> control(new NsApplicationControlData{});
    FsSaveDataInfo data[16];s64 count=0;bool ok=true;
    for(;;){
        rc=fsSaveDataInfoReaderRead(&reader,data,16,&count);
        if(R_FAILED(rc)||count<0||count>16){ok=false;break;}
        if(!count)break;
        for(int i=0;i<count;i++){
            auto&f=data[i];
            if(f.save_data_space_id!=FsSaveDataSpaceId_User||f.save_data_type!=FsSaveDataType_Account||f.save_data_rank!=FsSaveDataRank_Primary||
               f.save_data_index||f.system_save_data_id||!f.application_id||!accountUidIsValid(&f.uid))continue;
            if(out.size()>=256){ok=false;break;}
            auto digest=sha256("NXCloud account profile v1"+string(reinterpret_cast<char*>(&f.uid),sizeof f.uid));
            SaveRow row{f,{f.application_id,hexBytes(digest.substr(0,16))},"Game "+hex64(f.application_id),"Profile "+hexBytes(digest.substr(0,2))};
            if(ns){
                u64 actual=0;
                if(R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage,f.application_id,control.get(),sizeof(*control),&actual))&&actual>=sizeof(NacpStruct)){
                    NacpLanguageEntry*entry=nullptr;
                    if(R_SUCCEEDED(nacpGetLanguageEntry(&control->nacp,&entry))&&entry){auto label=safeLabel(entry->name,sizeof entry->name);if(!label.empty())row.label=label;}
                }
            }
            if(acc){
                AccountProfile p{};AccountProfileBase b{};
                if(R_SUCCEEDED(accountGetProfile(&p,f.uid))){if(R_SUCCEEDED(accountProfileGet(&p,nullptr,&b))){auto name=safeLabel(b.nickname,sizeof b.nickname);if(!name.empty())row.profileName=name;}accountProfileClose(&p);}
            }
            out.push_back(std::move(row));
        }
        if(!ok)break;
    }
    if(ns)nsExit();
    if(acc)accountExit();
    fsSaveDataInfoReaderClose(&reader);
    if(!ok){out.clear();logstep("save catalog failed rc="+std::to_string(rc));return false;}
    std::sort(out.begin(),out.end(),[](const SaveRow&a,const SaveRow&b){return a.label<b.label||(a.label==b.label&&a.key.profile<b.key.profile);});
    logstep("PASS emuMMC account-save catalog count="+std::to_string(out.size()));return true;
}
inline bool readSaveDirectory(FsFileSystem&fs,const string&relative,GameEntries&entries,size_t&total,unsigned depth){
    if(depth>16)return false;
    FsDir dir{};string path="/"+relative;
    Result rc=fsFsOpenDirectory(&fs,path.c_str(),FsDirOpenMode_ReadDirs|FsDirOpenMode_ReadFiles,&dir);
    if(R_FAILED(rc)){logstep("save directory read rc="+std::to_string(rc));return false;}
    bool ok=true;s64 count=0;FsDirectoryEntry buf[8];
    while(ok){
        rc=fsDirRead(&dir,&count,8,buf);
        if(R_FAILED(rc)||count<0||count>8){ok=false;break;}
        if(!count)break;
        for(int i=0;i<count&&ok;i++){
            auto&e=buf[i];size_t n=strnlen(e.name,sizeof e.name);
            string rel=(relative.empty()?"":relative+"/")+string(e.name,n);
            if(n==sizeof e.name||!safePath(rel)||entries.size()>=realEntriesMax){ok=false;break;}
            if(e.type==FsDirEntryType_Dir){
                entries.push_back({rel,"",true});
                ok=readSaveDirectory(fs,rel,entries,total,depth+1);
            }else if(e.type==FsDirEntryType_File){
                FsFile file{};rc=fsFsOpenFile(&fs,("/"+rel).c_str(),FsOpenMode_Read,&file);
                if(R_FAILED(rc)){ok=false;break;}
                s64 len=0;rc=fsFileGetSize(&file,&len);
                if(R_FAILED(rc)||len<0||uint64_t(len)>realMax-total){fsFileClose(&file);ok=false;break;}
                string bytes(size_t(len),0);u64 got=0;
                if(len)rc=fsFileRead(&file,0,bytes.data(),bytes.size(),FsReadOption_None,&got);
                fsFileClose(&file);
                if(R_FAILED(rc)||got!=uint64_t(len)){ok=false;break;}
                total+=bytes.size();entries.push_back({rel,std::move(bytes),false});
            }else ok=false;
        }
    }
    fsDirClose(&dir);return ok;
}
inline bool readSelectedSave(const SaveRow&row,uint64_t marker,string&archive){
    archive.clear();if(!verifiedEmummc())return false;
    FsSaveDataAttribute attr{};attr.application_id=row.info.application_id;attr.uid=row.info.uid;attr.save_data_type=FsSaveDataType_Account;
    attr.save_data_rank=FsSaveDataRank_Primary;attr.save_data_index=0;
    FsFileSystem fs{};Result rc=fsOpenReadOnlySaveDataFileSystem(&fs,FsSaveDataSpaceId_User,&attr);
    if(R_FAILED(rc)){logstep("read-only save mount rc="+std::to_string(rc));return false;}
    GameEntries files1,files2;size_t size1=0,size2=0;
    bool ok=readSaveDirectory(fs,"",files1,size1,0)&&readSaveDirectory(fs,"",files2,size2,0);
    fsFsClose(&fs);
    if(!ok){logstep("Read-only save capture failed or exceeds pilot limits.");return false;}
    auto sort=[](GameEntries&v){std::sort(v.begin(),v.end(),[](const GameEntry&a,const GameEntry&b){return a.path<b.path;});};
    sort(files1);sort(files2);
    auto a=encodeGame(row.key,marker,files1),b=encodeGame(row.key,marker,files2);
    if(a.empty()||a!=b){logstep("Save changed during read or unsupported manifest.");return false;}
    archive=std::move(a);logstep("PASS read-only save capture title="+hex64(row.key.title)+" entries="+std::to_string(files1.size())+" bytes="+std::to_string(size1));
    return true;
}
}
