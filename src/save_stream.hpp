#pragma once
#include "stream_codec.hpp"
#include "save_reader.hpp"
#include "fs_paths.hpp"
namespace nx {
using CancelCheck=bool(*)();
static bool scan(FsFileSystem&fs,const string&relative,std::vector<StreamEntry>&v,unsigned depth,CancelCheck canceled=nullptr){
    if(depth>16||(canceled&&canceled()))return false;
    FsDir dir{};auto path="/"+relative;Result rc=checkedOpenDir(&fs,path,FsDirOpenMode_ReadDirs|FsDirOpenMode_ReadFiles,&dir);if(R_FAILED(rc))return false;
    bool ok=true;s64 count=0;FsDirectoryEntry buf[8];while(ok){if(canceled&&canceled()){ok=false;break;}rc=fsDirRead(&dir,&count,8,buf);if(R_FAILED(rc)||count<0||count>8){ok=false;break;}if(!count)break;
      for(s64 i=0;i<count&&ok;++i){if(canceled&&canceled()){ok=false;break;}auto&e=buf[i];size_t n=strnlen(e.name,sizeof e.name);string rel=(relative.empty()?"":relative+"/")+string(e.name,n);if(n==sizeof e.name||!safePath(rel)||v.size()>=streamEntriesMax){ok=false;break;}
       if(e.type==FsDirEntryType_Dir){v.push_back({rel,true,0});ok=scan(fs,rel,v,depth+1,canceled);}else if(e.type==FsDirEntryType_File){FsFile f{};rc=checkedOpenFile(&fs,"/"+rel,FsOpenMode_Read,&f);if(R_FAILED(rc)){ok=false;break;}s64 size=0;rc=fsFileGetSize(&f,&size);fsFileClose(&f);if(R_FAILED(rc)||size<0){ok=false;break;}v.push_back({rel,false,uint64_t(size)});}else ok=false;
      }
    }fsDirClose(&dir);return ok;
}
static bool sameManifest(const std::vector<StreamEntry>&a,const std::vector<StreamEntry>&b){if(a.size()!=b.size())return false;for(size_t i=0;i<a.size();++i)if(a[i].path!=b[i].path||a[i].size!=b[i].size||a[i].directory!=b[i].directory)return false;return true;}

}
namespace nx {
inline string nativeSdPath(const string&path){return path.rfind("sdmc:/config/NXCloudManager/run-",0)==0?path.substr(5):string();}
struct FileArchive {
    FsFileSystem sd{};mutable FsFile file{};bool mounted=false,opened=false;uint64_t total=0;
    ~FileArchive(){close();}FileArchive()=default;FileArchive(const FileArchive&)=delete;
    void close(){if(opened)fsFileClose(&file);if(mounted)fsFsClose(&sd);opened=mounted=false;total=0;}
    bool open(const string&path){close();string name=nativeSdPath(path);if(name.empty())return false;Result rc=fsOpenSdCardFileSystem(&sd);if(R_FAILED(rc)){logstep("Stage open SD rc="+std::to_string(rc));return false;}mounted=true;rc=checkedOpenFile(&sd,name,FsOpenMode_Read,&file);if(R_FAILED(rc)){logstep("Stage open read rc="+std::to_string(rc));close();return false;}opened=true;s64 n=0;rc=fsFileGetSize(&file,&n);if(R_FAILED(rc)||n<92||uint64_t(n)>streamMax){logstep("Stage size rc="+std::to_string(rc)+" bytes="+std::to_string(n));close();return false;}total=n;return true;}
    bool readAt(uint64_t at,void*p,size_t n)const{if(!opened||at>total||n>total-at)return false;u64 got=0;auto rc=fsFileRead(&file,at,p,n,FsReadOption_None,&got);if(R_FAILED(rc)||got!=n){logstep("Stage read rc="+std::to_string(rc)+" offset="+std::to_string(at)+" got="+std::to_string(got));return false;}return true;}
};
struct SdWriter {
    FsFileSystem sd{};FsFile f{};bool mounted=false,opened=false;uint64_t total=0,offset=0;
    ~SdWriter(){close();}SdWriter()=default;SdWriter(const SdWriter&)=delete;
    void close(){if(opened)fsFileClose(&f);if(mounted)fsFsClose(&sd);opened=mounted=false;}
    bool create(const string&path,uint64_t bytes){string name=nativeSdPath(path);if(name.empty()||!bytes||bytes>streamMax)return false;Result rc=fsOpenSdCardFileSystem(&sd);if(R_FAILED(rc)){logstep("Writer SD open rc="+std::to_string(rc));return false;}mounted=true;FsDirEntryType type{};rc=checkedEntryType(&sd,name,&type);if(R_SUCCEEDED(rc)){logstep("Writer refuses existing stage");return false;}if(R_MODULE(rc)!=2||R_DESCRIPTION(rc)!=1){logstep("Writer stage lookup unexpected rc="+std::to_string(rc));return false;}rc=checkedCreate(&sd,name,bytes);if(R_FAILED(rc)){logstep("Writer create rc="+std::to_string(rc));return false;}rc=checkedOpenFile(&sd,name,FsOpenMode_Write,&f);if(R_FAILED(rc)){logstep("Writer open rc="+std::to_string(rc));return false;}opened=true;total=bytes;offset=0;return true;}
    bool write(const void*p,size_t n){if(!opened||offset>total||n>total-offset)return false;Result rc=fsFileWrite(&f,offset,p,n,FsWriteOption_None);if(R_FAILED(rc)){logstep("Writer rc="+std::to_string(rc)+" offset="+std::to_string(offset));return false;}offset+=n;return true;}
    bool finish(){if(!opened||offset!=total){logstep("Writer incomplete offset="+std::to_string(offset));return false;}Result flush=fsFileFlush(&f);fsFileClose(&f);opened=false;Result commit=R_SUCCEEDED(flush)?fsFsCommit(&sd):flush;logstep("Stage flush rc="+std::to_string(flush)+" commit rc="+std::to_string(commit)+" bytes="+std::to_string(offset));close();return R_SUCCEEDED(flush)&&R_SUCCEEDED(commit);}
};
inline bool captureStream(const SaveRow&row,uint64_t marker,const string&archive,StreamInfo&info,bool emitFile,CancelCheck canceled=nullptr){
    if((canceled&&canceled())||!verifiedEmummc()||hosversionGet()!=MAKEHOSVERSION(23,0,1))return false;
    FsSaveDataAttribute attr{};attr.application_id=row.info.application_id;attr.uid=row.info.uid;attr.save_data_type=FsSaveDataType_Account;attr.save_data_rank=FsSaveDataRank_Primary;
    FsFileSystem fs{};Result rc=fsOpenReadOnlySaveDataFileSystem(&fs,FsSaveDataSpaceId_User,&attr);if(R_FAILED(rc)){logstep("Read-only mount failed "+std::to_string(rc));return false;}
    std::vector<StreamEntry>a,b;auto sort=[](auto&v){std::sort(v.begin(),v.end(),[](auto&x,auto&y){return x.path<y.path;});};bool ok=scan(fs,"",a,0,canceled);sort(a);
    auto read=[&](const StreamEntry&e,uint64_t offset,void*data,size_t n){if(canceled&&canceled())return false;FsFile f{};auto r=checkedOpenFile(&fs,"/"+e.path,FsOpenMode_Read,&f);if(R_FAILED(r))return false;s64 len=0;u64 got=0;r=fsFileGetSize(&f,&len);bool good=R_SUCCEEDED(r)&&len>=0&&uint64_t(len)==e.size&&R_SUCCEEDED(fsFileRead(&f,offset,data,n,FsReadOption_None,&got))&&got==n;fsFileClose(&f);return good;};
    StreamInfo predicted;SdWriter out;
    if(!ok||!manifest(a,predicted)){fsFsClose(&fs);logstep("Capture manifest failed");return false;}
    if(emitFile&&!out.create(archive,predicted.archive)){fsFsClose(&fs);logstep("Capture stage create failed");return false;}
    auto sink=[&](const void*p,size_t n){return !(canceled&&canceled())&&(!emitFile||out.write(p,n));};auto ignore=[&](const void*,size_t){return !(canceled&&canceled());};StreamInfo other;
    bool first=encodeStream(row.key,marker,a,read,sink,info);bool scan2=first&&scan(fs,"",b,0,canceled);sort(b);bool layout=scan2&&sameManifest(a,b);std::vector<StreamEntry>().swap(a);bool second=layout&&encodeStream(row.key,marker,b,read,ignore,other);ok=second&&other.digest==info.digest&&!(canceled&&canceled());std::vector<StreamEntry>().swap(b);fsFsClose(&fs);
    logstep("Capture passes first="+std::to_string(first)+" scan2="+std::to_string(scan2)+" layout="+std::to_string(layout)+" second="+std::to_string(second)+" exact="+std::to_string(ok));
    if(emitFile){bool committed=out.finish();if(!ok||!committed)return false;FileArchive file;StreamInfo actual;bool opened=file.open(archive);bool verified=opened&&verifyStream([&](uint64_t at,void*p,size_t n){return file.readAt(at,p,n);},file.total,row.key,actual);ok=verified&&actual.digest==info.digest&&actual.marker==marker;logstep("Stage reopen="+std::to_string(opened)+" archive verified="+std::to_string(verified)+" digest/marker exact="+std::to_string(ok));}
    return ok;
}
}
