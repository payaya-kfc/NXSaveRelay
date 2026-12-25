#pragma once
#include "stream_restore.hpp"
#include "stream_versions.hpp"
namespace nx {
// Exactly one visible current snapshot per title/profile; retain other objects as recovery until separately authorized retention.
inline const CloudVersion* currentSlot(const CloudVersions&v,const GameKey&key){if(!v.valid||v.key.title!=key.title||v.key.profile!=key.profile||v.items.empty())return nullptr;return &v.items.front();}
// Archive markers differ per capture; content identity compares verified files, not archive header marker.
inline bool equalSlotContent(const std::vector<ArchivePart>&a,const std::vector<ArchivePart>&b){if(!sameLayout(a,b))return false;for(size_t i=0;i<a.size();++i)if(a[i].entry.size!=b[i].entry.size||a[i].hash!=b[i].hash)return false;return true;}
}
