#pragma once
#include "save_stream.hpp"
#include "stream_restore.hpp"
namespace nx {
bool gate();
struct NativeRestoreOps {
    FsFileSystem&fs;FsFile f{};bool opened=false;uint64_t targetSize=0;
    ~NativeRestoreOps(){if(opened)fsFileClose(&f);}
    bool match(const std::vector<ArchivePart>&parts){std::vector<StreamEntry>current;if(!scan(fs,"",current,0))return false;std::sort(current.begin(),current.end(),[](const auto&a,const auto&b){return a.path<b.path;});if(current.size()!=parts.size())return false;
      std::vector<unsigned char>buf(chunkSize);for(size_t i=0;i<parts.size();++i){auto&p=parts[i];auto&e=current[i];if(e.path!=p.entry.path||e.size!=p.entry.size||e.directory!=p.entry.directory)return false;if(e.directory)continue;FsFile in{};auto rc=checkedOpenFile(&fs,"/"+e.path,FsOpenMode_Read,&in);if(R_FAILED(rc))return false;StreamingHash h;bool ok=true;for(uint64_t off=0;off<e.size;){size_t n=static_cast<size_t>(std::min<uint64_t>(buf.size(),e.size-off));u64 got=0;rc=fsFileRead(&in,off,buf.data(),n,FsReadOption_None,&got);if(R_FAILED(rc)||got!=n||!h.update(buf.data(),n)){ok=false;break;}off+=n;}fsFileClose(&in);if(!ok||h.finish()!=p.hash)return false;}return true;
    }
    bool enoughSpace(uint64_t growth){FixedPath root("/");s64 free=0;Result rc=fsFsGetFreeSpace(&fs,root.data(),&free);return R_SUCCEEDED(rc)&&free>=0&&uint64_t(free)>=growth;}
    bool begin(const StreamEntry&e){if(opened||e.directory||!safePath(e.path)||!gate())return false;FsDirEntryType type{};auto rc=checkedEntryType(&fs,"/"+e.path,&type);if(R_FAILED(rc)||type!=FsDirEntryType_File)return false;rc=checkedOpenFile(&fs,"/"+e.path,FsOpenMode_Read|FsOpenMode_Write|FsOpenMode_Append,&f);if(R_FAILED(rc))return false;opened=true;targetSize=e.size;rc=fsFileSetSize(&f,e.size);if(R_FAILED(rc)){fsFileClose(&f);opened=false;return false;}return true;}
    bool write(uint64_t off,const void*p,size_t n){if(!opened||off>targetSize||n>targetSize-off||appletGetFocusState()!=AppletFocusState_InFocus)return false;auto rc=fsFileWrite(&f,off,p,n,FsWriteOption_None);return R_SUCCEEDED(rc);}
    bool end(){if(!opened)return false;auto rc=fsFileFlush(&f);fsFileClose(&f);opened=false;return R_SUCCEEDED(rc);}
    bool commit(){if(!gate())return false;auto rc=fsFsCommit(&fs);logstep("Live stream commit rc="+std::to_string(rc));return R_SUCCEEDED(rc);}
};
inline StreamRestoreResult restoreActual(const SaveRow&row,const string&work,FileArchive&target,const StreamInfo&verified){
    if(!gate()||!verified.marker)return StreamRestoreResult::Rejected;
    // No-op is verified read-only; do not mount writable FS at all if exact.
    StreamInfo current;if(!captureStream(row,verified.marker,"",current,false))return StreamRestoreResult::Rejected;
    if(current.digest==verified.digest){logstep("PASS live stream restore no-op marker="+hex64(verified.marker));return StreamRestoreResult::NoChange;}
    uint64_t mark=randomGet64();if(!mark)return StreamRestoreResult::Rejected;string rollback=work+"/rollback.bin";StreamInfo original;
    if(!captureStream(row,mark,rollback,original,true)||!gate())return StreamRestoreResult::Rejected;
    logstep("PASS durable streamed rollback archive marker="+hex64(mark)+" bytes="+std::to_string(original.archive)+" path="+rollback);
    FileArchive before;if(!before.open(rollback))return StreamRestoreResult::Rejected;
    auto targetReader=[&](uint64_t off,void*p,size_t n){return target.readAt(off,p,n);};auto beforeReader=[&](uint64_t off,void*p,size_t n){return before.readAt(off,p,n);};
    StreamInfo tcheck,rcheck;std::vector<ArchivePart> tp,rp;
    if(!verifyStream(targetReader,target.total,row.key,tcheck,&tp)||tcheck.digest!=verified.digest||!verifyStream(beforeReader,before.total,row.key,rcheck,&rp)||rcheck.digest!=original.digest||!sameLayout(tp,rp)||!gate())return StreamRestoreResult::Rejected;
    FsSaveDataAttribute attr{};attr.application_id=row.info.application_id;attr.uid=row.info.uid;attr.save_data_type=FsSaveDataType_Account;attr.save_data_rank=FsSaveDataRank_Primary;FsFileSystem fs{};auto rc=fsOpenSaveDataFileSystem(&fs,FsSaveDataSpaceId_User,&attr);if(R_FAILED(rc)){logstep("Writable stream mount failed rc="+std::to_string(rc));return StreamRestoreResult::Rejected;}
    StreamRestoreResult result;{NativeRestoreOps ops{fs};result=restoreStream(row.key,targetReader,target.total,beforeReader,before.total,ops,true);}fsFsClose(&fs);
    if(result==StreamRestoreResult::Restored||result==StreamRestoreResult::RolledBack){StreamInfo fresh;const auto&expected=result==StreamRestoreResult::Restored?verified:original;if(!gate()||!captureStream(row,expected.marker,"",fresh,false)||fresh.digest!=expected.digest)result=StreamRestoreResult::Uncertain;}
    if(result==StreamRestoreResult::Restored)logstep("PASS live stream restore committed and verified marker="+hex64(verified.marker));else if(result==StreamRestoreResult::RolledBack)logstep("PASS original rollback replay verified marker="+hex64(mark));else if(result==StreamRestoreResult::Uncertain)logstep("URGENT state unconfirmed, keep game closed, rollback retained");return result;
}
}
