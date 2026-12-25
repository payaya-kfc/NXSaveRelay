#pragma once
#include "stream_codec.hpp"
namespace nx {
enum class StreamRestoreResult{Rejected,NoChange,Restored,RolledBack,Uncertain};
inline bool sameLayout(const std::vector<ArchivePart>&a,const std::vector<ArchivePart>&b){if(a.size()!=b.size())return false;for(size_t i=0;i<a.size();++i)if(a[i].entry.path!=b[i].entry.path||a[i].entry.directory!=b[i].entry.directory)return false;return true;}
inline uint64_t growthBytes(const std::vector<ArchivePart>&a,const std::vector<ArchivePart>&b){uint64_t growth=0;for(size_t i=0;i<a.size();++i)if(b[i].entry.size>a[i].entry.size)growth+=b[i].entry.size-a[i].entry.size;return growth;}
// Ops contract: exact match includes paths, types, size and file hash. begin/write/end only existing files.
// Caller must provide a durable, newly verified rollback archive BEFORE permitting writes.
template<class Reader,class Ops>
bool applyStream(Reader read,const std::vector<ArchivePart>&parts,Ops&ops){
    std::vector<unsigned char> buf(chunkSize);
    for(auto&p:parts){if(p.entry.directory)continue;if(!ops.begin(p.entry))return false;StreamingHash h;bool ok=true;
        for(uint64_t off=0;off<p.entry.size;){size_t n=static_cast<size_t>(std::min<uint64_t>(buf.size(),p.entry.size-off));if(!read(p.dataOffset+off,buf.data(),n)||!h.update(buf.data(),n)||!ops.write(off,buf.data(),n)){ok=false;break;}off+=n;}
        bool closed=ops.end();if(!ok||!closed||h.finish()!=p.hash)return false;
    }return true;
}
template<class Target,class Rollback,class Ops>
StreamRestoreResult restoreStream(const GameKey&key,Target target,uint64_t targetLen,Rollback rollback,uint64_t rollbackLen,Ops&ops,bool durableRollback){
    StreamInfo ti,ri;std::vector<ArchivePart>t,r;
    if(!durableRollback||!verifyStream(target,targetLen,key,ti,&t)||!verifyStream(rollback,rollbackLen,key,ri,&r)||!sameLayout(r,t))return StreamRestoreResult::Rejected;
    if(ops.match(t))return StreamRestoreResult::NoChange;
    if(!ops.match(r)||!ops.enoughSpace(growthBytes(r,t)))return StreamRestoreResult::Rejected;
    if(applyStream(target,t,ops)&&ops.match(t)&&ops.commit())return ops.match(t)?StreamRestoreResult::Restored:StreamRestoreResult::Uncertain;
    // If apply or precommit verification/commit fails, replay the verified original; revalidate rollback first.
    StreamInfo fresh;std::vector<ArchivePart>original;
    if(!verifyStream(rollback,rollbackLen,key,fresh,&original)||fresh.digest!=ri.digest||!applyStream(rollback,original,ops)||!ops.match(r)||!ops.commit()||!ops.match(r))return StreamRestoreResult::Uncertain;
    return StreamRestoreResult::RolledBack;
}
}
