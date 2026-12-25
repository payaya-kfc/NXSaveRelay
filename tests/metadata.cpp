#include "manager_catalog.hpp"
#include <cassert>
#include <iostream>
namespace nx {void logstep(const string&){} void progress(const string&){} string sha256(const string&s){StreamingHash h;return h.update(s.data(),s.size())?h.finish():string();}}
int main(){using namespace nx;GameKey key{0x100000000000001ULL,string(32,'A')};uint64_t marker=42;const string payload="synthetic save";GameEntries entries={{"save",payload,false}};std::vector<StreamEntry> manifest={{"save",false,payload.size()}};string encoded;StreamInfo out;
assert(encodeStream(key,marker,manifest,[&](const StreamEntry&,uint64_t at,void*p,size_t n){memcpy(p,payload.data()+at,n);return true;},[&](const void*p,size_t n){encoded.append(static_cast<const char*>(p),n);return true;},out));
auto legacy=encodeGame(key,marker,entries);assert(legacy==encoded);auto hash=hexBytes(sha256(legacy));assert(hash==out.fullDigest&&hash!=out.digest);StreamInfo verified;assert(verifyStream([&](uint64_t at,void*p,size_t n){memcpy(p,legacy.data()+at,n);return true;},legacy.size(),key,verified)&&verified.fullDigest==hash);
CloudVersion cloud{"id",hex64(marker),"2026-12-24","real-save-v1",encoded.size(),lowerPath(hash)};assert(metadataState(cloud,out)==SaveState::Synced);assert(!actions(metadataState(cloud,out)).upload&&!actions(metadataState(cloud,out)).download);
cloud.bytes++;assert(metadataState(cloud,out)==SaveState::Different);cloud.bytes--;cloud.sha256Checksum[0]=cloud.sha256Checksum[0]=='a'?'b':'a';assert(metadataState(cloud,out)==SaveState::Different);cloud.sha256Checksum="";assert(metadataState(cloud,out)==SaveState::ChecksumUnavailable&&actions(SaveState::ChecksumUnavailable).download);cloud.marker=hex64(43);assert(metadataState(cloud,out)==SaveState::Unknown);assert(archiveChecksum("garbage").empty());
std::cout<<"PASS full archive SHA256 includes trailer, legacy/v2 identical, lowercase Drive checksum accepted, changed size/content detected, missing checksum never synchronized, wrong marker blocked\n";}
