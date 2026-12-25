#pragma once
#include "stream_restore.hpp"
#include <dirent.h>
#include <unistd.h>
namespace nx {
// Test-only ops; the production save filesystem is NOT used by this program.
struct ScratchOps {
    string base;FILE*output=nullptr;uint64_t faultAfter=0,written=0;bool faulted=false;unsigned commits=0;
    ~ScratchOps(){if(output)fclose(output);}
    bool begin(const StreamEntry&e){if(output||e.directory||!safePath(e.path))return false;string p=base+"/"+e.path;struct stat st{};if(stat(p.c_str(),&st)||!S_ISREG(st.st_mode))return false;output=fopen(p.c_str(),"wb");return output!=nullptr;}
    bool write(uint64_t offset,const void*p,size_t n){if(!output||fseeko(output,offset,SEEK_SET))return false;if(faultAfter&&!faulted&&written+n>faultAfter){size_t partial=n/2;if(partial&&fwrite(p,1,partial,output)!=partial)return false;faulted=true;return false;}if(fwrite(p,1,n,output)!=n)return false;written+=n;return true;}
    bool end(){if(!output)return false;bool ok=fflush(output)==0;ok=fclose(output)==0&&ok;output=nullptr;return ok;}
    bool match(const std::vector<ArchivePart>&parts){DIR*d=opendir(base.c_str());if(!d)return false;size_t count=0;while(auto*e=readdir(d)){string n=e->d_name;if(n=="."||n=="..")continue;++count;}closedir(d);if(count!=parts.size())return false;
       std::vector<unsigned char> buf(chunkSize);for(auto&p:parts){if(p.entry.directory||p.entry.path.find('/')!=string::npos)return false;string name=base+"/"+p.entry.path;struct stat st{};if(stat(name.c_str(),&st)||!S_ISREG(st.st_mode)||st.st_size<0||uint64_t(st.st_size)!=p.entry.size)return false;FILE*f=fopen(name.c_str(),"rb");if(!f)return false;StreamingHash h;bool ok=true;for(uint64_t left=p.entry.size;left;){size_t n=static_cast<size_t>(std::min<uint64_t>(left,buf.size()));if(fread(buf.data(),1,n,f)!=n||!h.update(buf.data(),n)){ok=false;break;}left-=n;}ok=ok&&fgetc(f)==EOF&&!ferror(f);if(fclose(f)||!ok||h.finish()!=p.hash)return false;}return true;}
    bool enoughSpace(uint64_t){return true;} // only fixed-size synthetic files; production must query actual capacity.
    bool commit(){++commits;
#ifdef __SWITCH__
       return R_SUCCEEDED(fsdevCommitDevice("sdmc"));
#else
       return true; // host simulation; Switch test uses real SD commit.
#endif
    }
};
inline bool fileReadAt(FILE*f,uint64_t off,void*p,size_t n){return f&&!fseeko(f,off,SEEK_SET)&&fread(p,1,n,f)==n;}
inline bool pattern(uint64_t seed,uint64_t off,void*p,size_t n){auto*b=static_cast<unsigned char*>(p);for(size_t i=0;i<n;i++)b[i]=static_cast<unsigned char>((off+i)*17+((off+i)>>8)+seed);return true;}
inline bool initialScratch(const string&dir,const std::vector<StreamEntry>&entries,uint64_t seed){if(mkdir(dir.c_str(),0700))return false;std::vector<unsigned char> buf(chunkSize);for(auto&e:entries){string path=dir+"/"+e.path;struct stat st{};if(!stat(path.c_str(),&st)||errno!=ENOENT)return false;FILE*f=fopen(path.c_str(),"wb");if(!f)return false;bool ok=true;for(uint64_t off=0;off<e.size;){size_t n=static_cast<size_t>(std::min<uint64_t>(buf.size(),e.size-off));pattern(seed,off,buf.data(),n);if(fwrite(buf.data(),1,n,f)!=n){ok=false;break;}off+=n;}ok=ok&&fflush(f)==0;if(fclose(f)||!ok)return false;}return true;}
inline bool writeArchive(const string&path,const GameKey&key,uint64_t marker,const std::vector<StreamEntry>&entries,const string&disk,uint64_t seed,uint64_t&len){struct stat st{};if(!stat(path.c_str(),&st)||errno!=ENOENT)return false;FILE*f=fopen(path.c_str(),"wb");if(!f)return false;StreamInfo result;auto read=[&](const StreamEntry&e,uint64_t off,void*p,size_t n){if(disk.empty())return pattern(seed,off,p,n);FILE*in=fopen((disk+"/"+e.path).c_str(),"rb");if(!in)return false;bool ok=fileReadAt(in,off,p,n);return fclose(in)==0&&ok;};bool ok=encodeStream(key,marker,entries,read,[&](const void*p,size_t n){return fwrite(p,1,n,f)==n;},result)&&fflush(f)==0;ok=fclose(f)==0&&ok;if(!ok)return false;len=result.archive;return true;}
struct ScratchReport{bool rejected=false,rolledBack=false,restored=false,noOp=false;unsigned commits=0;};
inline bool exerciseScratch(const string&root,ScratchReport&report){
    report={};if(mkdir(root.c_str(),0700))return false;string live=root+"/live",original=root+"/original.bin",target=root+"/target.bin";GameKey key{1,string(32,'A')};std::vector<StreamEntry>entries{{"large.bin",false,8ULL*1024*1024},{"small.bin",false,1024}};
    if(!initialScratch(live,entries,9))return false;
    uint64_t olen=0,tlen=0;if(!writeArchive(original,key,1,entries,live,0,olen)||!writeArchive(target,key,2,entries,"",71,tlen))return false;
    ScratchOps ops{live};if(!ops.commit())return false; // Commit both staged archives before accepting any mutation.
    FILE*o=fopen(original.c_str(),"rb"),*t=fopen(target.c_str(),"rb");if(!o||!t){if(o)fclose(o);if(t)fclose(t);return false;}
    auto before=[&](uint64_t off,void*p,size_t n){return fileReadAt(o,off,p,n);};auto after=[&](uint64_t off,void*p,size_t n){return fileReadAt(t,off,p,n);};
    report.rejected=restoreStream(key,after,tlen,before,olen,ops,false)==StreamRestoreResult::Rejected;
    ops.faultAfter=1024*1024;report.rolledBack=restoreStream(key,after,tlen,before,olen,ops,true)==StreamRestoreResult::RolledBack&&ops.faulted;
    ops.faultAfter=0;report.restored=report.rolledBack&&restoreStream(key,after,tlen,before,olen,ops,true)==StreamRestoreResult::Restored;
    report.noOp=report.restored&&restoreStream(key,after,tlen,before,olen,ops,true)==StreamRestoreResult::NoChange;report.commits=ops.commits;
    fclose(o);fclose(t);bool ok=report.rejected&&report.rolledBack&&report.restored&&report.noOp;
    // Only known synthetic paths created within this unique run directory. Retain them on any failure.
    if(ok){for(auto&e:entries)if(remove((live+"/"+e.path).c_str()))ok=false;if(ok&&rmdir(live.c_str()))ok=false;if(ok&&remove(original.c_str()))ok=false;if(ok&&remove(target.c_str()))ok=false;if(ok&&rmdir(root.c_str()))ok=false;if(ok)ok=ops.commit();}
    return ok;
}
}
