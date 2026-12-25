#pragma once
#include "stream_restore.hpp"
namespace nx {
// An empty destination has no previous file payload to preserve. Never apply to a nonempty one.
// On any failure, keep the verified source/staging archive, and do not delete the save area.
template<class Reader,class Ops>
StreamRestoreResult restoreEmpty(const GameKey&key,Reader read,uint64_t len,Ops&ops){
    StreamInfo info;std::vector<ArchivePart>parts;
    if(!verifyStream(read,len,key,info,&parts)||!ops.empty()||!ops.enoughSpace(info.raw))return StreamRestoreResult::Rejected;
    for(auto&p:parts)if(p.entry.directory){if(!ops.mkdir(p.entry))return StreamRestoreResult::Uncertain;}
    if(!applyStream(read,parts,ops)||!ops.match(parts)||!ops.commit()||!ops.match(parts))return StreamRestoreResult::Uncertain;
    return StreamRestoreResult::Restored;
}
}
