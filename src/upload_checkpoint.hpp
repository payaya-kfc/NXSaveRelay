#pragma once
#include "upload_proof.hpp"
namespace nx {
struct UploadCheckpoint{UploadIdentity identity;string previous;};
inline bool checkpointValid(const UploadCheckpoint&c){
    const auto&i=c.identity;return i.key.title&&hexOnly(i.key.profile,32)&&safeid(i.id)&&safeid(i.parent)&&markerValid(i.marker)&&i.marker!="0000000000000000"&&i.bytes>=92&&i.bytes<=v2ArchiveMax&&hexOnly(i.digest,64)&&(c.previous.empty()||safeid(c.previous));
}
inline string encodeCheckpoint(const UploadCheckpoint&c){
    if(!checkpointValid(c))return {};
    const auto&i=c.identity;
    return "{\"version\":1,\"title\":"+quoted(hex64(i.key.title))+",\"profile\":"+quoted(i.key.profile)+",\"id\":"+quoted(i.id)+",\"parent\":"+quoted(i.parent)+",\"marker\":"+quoted(i.marker)+",\"bytes\":"+quoted(std::to_string(i.bytes))+",\"sha256\":"+quoted(i.digest)+",\"previous\":"+quoted(c.previous)+"}";
}
inline bool decodeCheckpoint(const string&raw,const GameKey&key,UploadCheckpoint&out){
    out={};if(raw.empty()||raw.size()>1024)return false;auto j=parse(raw);if(!j||num(j.get(),"version")!=1||str(j.get(),"title")!=hex64(key.title)||str(j.get(),"profile")!=key.profile)return false;
    auto&i=out.identity;i.key=key;i.id=str(j.get(),"id");i.parent=str(j.get(),"parent");i.marker=str(j.get(),"marker");i.digest=str(j.get(),"sha256");out.previous=str(j.get(),"previous");
    return parseDecimal(str(j.get(),"bytes"),i.bytes)&&checkpointValid(out);
}
inline bool checkpointMatches(const UploadCheckpoint&c,const StreamInfo&local){return c.identity.marker==hex64(local.marker)&&c.identity.bytes==local.archive&&c.identity.digest==local.fullDigest;}
// 404 means no visible completed object; a resumable session may still exist.
// Never treat an ambiguous network error or a mismatched object as missing.
enum class RecoveryState{Missing,Uploaded,Published,Blocked};
inline RecoveryState recoverUploaded(const Wire&r,const UploadIdentity&i){
    if(!r.net&&r.http==404)return RecoveryState::Missing;
    if(uploadMetadataProof(r,i,"staging")!=UploadProof::Rejected)return RecoveryState::Uploaded;
    if(uploadMetadataProof(r,i,"verified")!=UploadProof::Rejected)return RecoveryState::Published;
    return RecoveryState::Blocked;
}
}
