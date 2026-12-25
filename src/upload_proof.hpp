#pragma once
#include "drive_layout.hpp"
#include "resumable.hpp"
namespace nx {
enum class UploadProof { Match, ChecksumUnavailable, Rejected };
struct UploadIdentity{GameKey key;string id,parent,marker;uint64_t bytes=0;string digest;};
inline const string uploadProofFields=archiveFields+",trashed,ownedByMe";
inline UploadProof uploadMetadataProof(const Wire&r,const UploadIdentity&i,const string&expectedStatus){
    if(r.net||r.http!=200||!i.key.title||!hexOnly(i.key.profile,32)||!safeid(i.id)||!safeid(i.parent)||!markerValid(i.marker)||i.bytes<92||i.bytes>v2ArchiveMax||!hexOnly(i.digest,64)||(expectedStatus!="staging"&&expectedStatus!="verified"))return UploadProof::Rejected;
    auto j=parse(r.body);const auto*e=j.get();const auto*p=get(e,"appProperties");uint64_t bytes=0;
    if(!j||str(e,"id")!=i.id||parentId(e)!=i.parent||str(e,"mimeType")!=octet||str(e,"name")!=realName(i.key,i.marker)||!cJSON_IsFalse(get(e,"trashed"))||!cJSON_IsTrue(get(e,"ownedByMe"))||str(p,"nxcloudDiagnostic")!="real-save-v2"||str(p,"nxcloudStatus")!=expectedStatus||str(p,"nxcloudTitle")!=hex64(i.key.title)||str(p,"nxcloudProfile")!=i.key.profile||str(p,"nxcloudMarker")!=i.marker||!parseDecimal(str(e,"size"),bytes)||bytes!=i.bytes)return UploadProof::Rejected;
    // The Drive sha256Checksum field is output-only. It covers all archive
    // bytes, not the marker/trailer digest alone, and is not appProperties.
    auto checksum=get(e,"sha256Checksum");
    if(!checksum||cJSON_IsNull(checksum)||(cJSON_IsString(checksum)&&str(e,"sha256Checksum").empty()))return UploadProof::ChecksumUnavailable;
    if(!cJSON_IsString(checksum))return UploadProof::Rejected;
    const string digest=archiveChecksum(str(e,"sha256Checksum"));
    return !digest.empty()&&digest==i.digest?UploadProof::Match:UploadProof::Rejected;
}
template<class Request,class Pause>
UploadProof verifyUploaded(UploadIdentity const&i,Request request,Pause pause){
    const string url=files+"/"+i.id+"?fields="+escape(uploadProofFields);
    for(int attempt=0;attempt<3;++attempt){
        auto proof=uploadMetadataProof(request(url),i,"staging");
        if(proof!=UploadProof::ChecksumUnavailable)return proof;
        if(attempt<2)pause();
    }
    return UploadProof::ChecksumUnavailable;
}
// Never turn a mismatch into a media retry. Only lack of a checksum after
// validating exact identity/size is eligible for the byte-for-byte fallback.
inline bool publishProofAccepted(UploadProof proof,bool mediaVerified){
    return proof==UploadProof::Match||(proof==UploadProof::ChecksumUnavailable&&mediaVerified);
}
}
