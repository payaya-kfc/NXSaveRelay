#pragma once
#include "manager_catalog.hpp"
namespace nx {
inline bool hasComparison(SaveState s){
    return s==SaveState::Synced||s==SaveState::Different||s==SaveState::ChecksumUnavailable||s==SaveState::EmptyLocal;
}
inline bool sameCloudSnapshot(const CloudVersion&a,const CloudVersion&b){
    return a.id==b.id&&a.marker==b.marker&&a.sha256Checksum==b.sha256Checksum&&a.bytes==b.bytes;
}
inline SaveState initialComparison(bool local,const CloudVersion&cloud,bool refresh,SaveState cached,const CloudVersion&previous){
    if(!local)return SaveState::CloudOnly;
    if(cloud.id.empty())return SaveState::LocalOnly;
    if(!refresh&&hasComparison(cached)&&sameCloudSnapshot(cloud,previous))return cached;
    return SaveState::Waiting;
}
}
