#pragma once
#include "stream_live.hpp"
#include "empty_restore.hpp"
namespace nx {
struct ImportTarget{SaveRow row{};bool missing=false,allowed=true;};
inline string profileKey(AccountUid uid){return hexBytes(sha256("NXCloud account profile v1"+string(reinterpret_cast<char*>(&uid),sizeof uid)).substr(0,16));}
inline bool installedNacp(uint64_t title,NacpStruct&nacp){
    if(!title)return false;
    Result rc=nsInitialize();if(R_FAILED(rc)){logstep("Import game metadata NS init rc="+std::to_string(rc));return false;}
    // StorageOnly proves control data is accessible on installed storage or game card,
    // unlike a cached title record. Prefer it over relying on an application-list permission.
    std::unique_ptr<NsApplicationControlData>ctrl(new NsApplicationControlData{});u64 bytes=0;
    rc=nsGetApplicationControlData(NsApplicationControlSource_StorageOnly,title,ctrl.get(),sizeof(*ctrl),&bytes);
    bool ok=R_SUCCEEDED(rc)&&bytes>=sizeof(NacpStruct);
    if(!ok){
        bool found=false;for(s32 off=0;off<2048&&!found;off+=32){NsApplicationRecord records[32]{};s32 n=0;auto listRc=nsListApplicationRecord(records,32,off,&n);if(R_FAILED(listRc)||n<0||n>32){logstep("Import application list rc="+std::to_string(listRc));break;}for(s32 i=0;i<n;i++)if(records[i].application_id==title)found=true;if(n<32)break;}
        if(found){bytes=0;rc=nsGetApplicationControlData(NsApplicationControlSource_Storage,title,ctrl.get(),sizeof(*ctrl),&bytes);ok=R_SUCCEEDED(rc)&&bytes>=sizeof(NacpStruct);}
    }
    if(ok)nacp=ctrl->nacp;
    nsExit();
    if(!ok){logstep("Import game metadata unavailable rc="+std::to_string(rc));return false;}
    bool supported=nacp.user_account_save_data_size>0&&nacp.save_data_owner_id>0;
    logstep(supported?"Import game account allocation available":"Game has no supported account allocation metadata");
    return supported;
}
inline bool openAccountsForImport(){
    Result rc=accountInitialize(AccountServiceType_System);
    if(R_FAILED(rc)){logstep("System account service rc="+std::to_string(rc)+"; try application account service");rc=accountInitialize(AccountServiceType_Application);}
    if(R_FAILED(rc))logstep("Import account service unavailable rc="+std::to_string(rc));
    return R_SUCCEEDED(rc);
}
inline bool profileExists(const SaveRow&r){
    if(!openAccountsForImport())return false;
    AccountUid uids[ACC_USER_LIST_SIZE]{};s32 count=0;Result rc=accountListAllUsers(uids,ACC_USER_LIST_SIZE,&count);
    bool listed=R_SUCCEEDED(rc)&&count>=0&&count<=ACC_USER_LIST_SIZE,found=false;
    if(listed)for(int i=0;i<count;i++)if(!memcmp(&uids[i],&r.info.uid,sizeof(AccountUid))&&profileKey(uids[i])==r.key.profile)found=true;
    accountExit();logstep(found?"Import destination account verified":"Import destination account unavailable");return found;
}
inline std::vector<ImportTarget> importTargets(const GameKey&source,const std::vector<SaveRow>&existing){
    std::vector<ImportTarget>out;
    for(auto&r:existing)if(r.key.title==source.title)out.push_back({r,false,true});
    NacpStruct nacp{};bool creationAllowed=installedNacp(source.title,nacp);
    if(!openAccountsForImport())return out;
    AccountUid uids[ACC_USER_LIST_SIZE]{};s32 count=0;Result rc=accountListAllUsers(uids,ACC_USER_LIST_SIZE,&count);
    logstep("Import local user list rc="+std::to_string(rc)+" count="+std::to_string(count));
    if(R_SUCCEEDED(rc)&&count>=0&&count<=ACC_USER_LIST_SIZE){
        for(int i=0;i<count;i++){
            if(!accountUidIsValid(&uids[i]))continue;
            auto key=profileKey(uids[i]);if(std::any_of(out.begin(),out.end(),[&](auto&r){return r.row.key.profile==key;}))continue;
            SaveRow r{};r.info.application_id=source.title;r.info.uid=uids[i];r.info.save_data_space_id=FsSaveDataSpaceId_User;r.info.save_data_type=FsSaveDataType_Account;r.info.save_data_rank=FsSaveDataRank_Primary;r.key={source.title,key};r.profileName="Profile "+key.substr(0,4);
            AccountProfile p{};AccountProfileBase base{};if(R_SUCCEEDED(accountGetProfile(&p,uids[i]))){if(R_SUCCEEDED(accountProfileGet(&p,nullptr,&base))){auto name=safeLabel(base.nickname,sizeof base.nickname);if(!name.empty())r.profileName=name;}accountProfileClose(&p);}
            out.push_back({r,true,creationAllowed});
        }
    }
    accountExit();logstep("Import targets total="+std::to_string(out.size()));return out;
}
struct EmptyNativeOps : NativeRestoreOps {
    explicit EmptyNativeOps(FsFileSystem&f):NativeRestoreOps{f}{}
    bool empty(){std::vector<StreamEntry>entries;return scan(fs,"",entries,0)&&entries.empty();}
    bool mkdir(const StreamEntry&e){FixedPath p("/"+e.path);return e.directory&&gate()&&p.valid&&R_SUCCEEDED(fsFsCreateDirectory(&fs,p.data()));}
    bool begin(const StreamEntry&e){if(!gate()||e.directory||!safePath(e.path)||R_FAILED(checkedCreate(&fs,"/"+e.path,e.size)))return false;return NativeRestoreOps::begin(e);}
};
inline bool emptySave(const SaveRow&row){
    FsSaveDataAttribute attr{};attr.application_id=row.key.title;attr.uid=row.info.uid;attr.save_data_type=FsSaveDataType_Account;attr.save_data_rank=FsSaveDataRank_Primary;
    FsFileSystem f{};if(R_FAILED(fsOpenReadOnlySaveDataFileSystem(&f,FsSaveDataSpaceId_User,&attr)))return false;
    std::vector<StreamEntry>contents;bool empty=scan(f,"",contents,0)&&contents.empty();fsFsClose(&f);return empty;
}
inline StreamRestoreResult createAndRestore(const SaveRow&row,FileArchive&target,const StreamInfo&verified){
    if(!gate()||!profileExists(row))return StreamRestoreResult::Rejected;
    NacpStruct nacp{};if(!installedNacp(row.key.title,nacp))return StreamRestoreResult::Rejected;
    auto read=[&](uint64_t off,void*p,size_t n){return target.readAt(off,p,n);};StreamInfo cloud;std::vector<ArchivePart>parts;
    if(!verifyStream(read,target.total,row.key,cloud,&parts)||cloud.digest!=verified.digest||cloud.marker!=verified.marker)return StreamRestoreResult::Rejected;
    // Only normal account save, no device/system/shared saves; do not create if catalog query is incomplete.
    std::vector<SaveRow>now;if(!saveCatalog(now)||!gate())return StreamRestoreResult::Rejected;
    bool present=std::any_of(now.begin(),now.end(),[&](auto&r){return sameKey(r.key,row.key);});
    FsSaveDataAttribute attr{};attr.application_id=row.key.title;attr.uid=row.info.uid;attr.save_data_type=FsSaveDataType_Account;attr.save_data_rank=FsSaveDataRank_Primary;
    if(!present){
        constexpr uint64_t cap=512ULL*1024*1024;
        uint64_t size=nacp.user_account_save_data_size,journal=nacp.user_account_save_data_journal_size;
        // Conservative pilot: no expansion outside title's declared initial allocation.
        if(size>cap||journal>cap||cloud.raw>size||!size||!journal||!gate())return StreamRestoreResult::Rejected;
        FsSaveDataCreationInfo ci{};ci.save_data_size=size;ci.journal_size=journal;ci.available_size=0x4000;ci.owner_id=nacp.save_data_owner_id;ci.save_data_space_id=FsSaveDataSpaceId_User;
        FsSaveDataMetaInfo meta{};meta.size=0x40060;meta.type=FsSaveDataMetaType_Thumbnail;
        auto rc=fsCreateSaveDataFileSystem(&attr,&ci,&meta);logstep("Create account save area rc="+std::to_string(rc));if(R_FAILED(rc))return StreamRestoreResult::Rejected;
    }
    // If a previous attempt created an empty area, still require proof of emptiness before any write.
    FsFileSystem f{};auto rc=fsOpenReadOnlySaveDataFileSystem(&f,FsSaveDataSpaceId_User,&attr);if(R_FAILED(rc))return StreamRestoreResult::Uncertain;
    std::vector<StreamEntry>contents;bool empty=scan(f,"",contents,0)&&contents.empty();fsFsClose(&f);
    if(!empty||!gate())return StreamRestoreResult::Rejected;
    rc=fsOpenSaveDataFileSystem(&f,FsSaveDataSpaceId_User,&attr);if(R_FAILED(rc))return StreamRestoreResult::Uncertain;
    StreamRestoreResult result;{EmptyNativeOps op(f);result=restoreEmpty(row.key,read,target.total,op);}fsFsClose(&f);
    if(result==StreamRestoreResult::Restored){StreamInfo fresh;if(!gate()||!captureStream(row,cloud.marker,"",fresh,false)||fresh.digest!=cloud.digest)result=StreamRestoreResult::Uncertain;}
    logstep(result==StreamRestoreResult::Restored?"PASS new save created, committed, readback matched":"New save import not verified; source retained, do not delete existing area");return result;
}
}
