#include "upload_checkpoint.hpp"
#include "job_identity.hpp"
#include "vault.hpp"
#include <cassert>
#include <iostream>
namespace nx {
void logstep(const string&){} void progress(const string&){}
static UploadIdentity id{{0x010074F013262000ULL,string(32,'A')},"FILE","ROOT","ABCDEF0123456789",4096,string(64,'A')};
static Wire object(const string&checksum,const string&status="staging"){
 Wire r;r.http=200;r.body="{\"id\":"+quoted(id.id)+",\"name\":"+quoted(realName(id.key,id.marker))+",\"mimeType\":"+quoted(octet)+",\"parents\":["+quoted(id.parent)+"],\"size\":\"4096\",\"ownedByMe\":true,\"trashed\":false,\"appProperties\":{\"nxcloudDiagnostic\":\"real-save-v2\",\"nxcloudStatus\":"+quoted(status)+",\"nxcloudTitle\":"+quoted(hex64(id.key.title))+",\"nxcloudProfile\":"+quoted(id.key.profile)+",\"nxcloudMarker\":"+quoted(id.marker)+",\"sha256Checksum\":"+quoted(id.digest)+"}"+(checksum.empty()?"":",\"sha256Checksum\":"+quoted(checksum))+"}";return r;
}
static Wire altered(Wire r,const char*field,cJSON*value){
 auto j=parse(r.body);cJSON_ReplaceItemInObject(j.get(),field,value);char*p=cJSON_PrintUnformatted(j.get());assert(p);r.body=p;cJSON_free(p);return r;
}
}
int main(){using namespace nx;const string hash(64,'a');
 assert(uploadMetadataProof(object(hash),id,"staging")==UploadProof::Match);
 assert(uploadMetadataProof(object(string(64,'B')),id,"staging")==UploadProof::Rejected);
 assert(uploadMetadataProof(object("not-a-sha"),id,"staging")==UploadProof::Rejected);
 assert(uploadMetadataProof(object(""),id,"staging")==UploadProof::ChecksumUnavailable); // appProperty spoof ignored
 assert(uploadMetadataProof(object(hash,"verified"),id,"staging")==UploadProof::Rejected);
 assert(uploadMetadataProof(object(hash,"verified"),id,"verified")==UploadProof::Match);
 for(auto field:{"id","name","size","mimeType"})assert(uploadMetadataProof(altered(object(hash),field,cJSON_CreateString("WRONG")),id,"staging")==UploadProof::Rejected);
 const char*wrong="ELSEWHERE";assert(uploadMetadataProof(altered(object(hash),"parents",cJSON_CreateStringArray(&wrong,1)),id,"staging")==UploadProof::Rejected);
 assert(uploadMetadataProof(altered(object(hash),"trashed",cJSON_CreateTrue()),id,"staging")==UploadProof::Rejected);
 assert(uploadMetadataProof(altered(object(hash),"ownedByMe",cJSON_CreateFalse()),id,"staging")==UploadProof::Rejected);
 assert(uploadMetadataProof(altered(object(hash),"sha256Checksum",cJSON_CreateNumber(1)),id,"staging")==UploadProof::Rejected);
 auto error=object(hash);error.http=404;assert(uploadMetadataProof(error,id,"staging")==UploadProof::Rejected);
 int gets=0,pauses=0;auto request=[&](const string&url){assert(url==files+"/"+id.id+"?fields="+escape(uploadProofFields)&&url.find("alt=media")==string::npos);++gets;return object(hash);};
 assert(verifyUploaded(id,request,[&]{++pauses;})==UploadProof::Match&&gets==1&&pauses==0);
 gets=pauses=0;assert(verifyUploaded(id,[&](const string&url){assert(url.find("alt=media")==string::npos);++gets;return object("");},[&]{++pauses;})==UploadProof::ChecksumUnavailable&&gets==3&&pauses==2);
 gets=pauses=0;assert(verifyUploaded(id,[&](const string&){++gets;return object(string(64,'B'));},[&]{++pauses;})==UploadProof::Rejected&&gets==1&&pauses==0);
 gets=pauses=0;assert(verifyUploaded(id,[&](const string&){return ++gets==2?object(hash):object("");},[&]{++pauses;})==UploadProof::Match&&gets==2&&pauses==1);
 assert(publishProofAccepted(UploadProof::Match,false));assert(!publishProofAccepted(UploadProof::ChecksumUnavailable,false));assert(publishProofAccepted(UploadProof::ChecksumUnavailable,true));assert(!publishProofAccepted(UploadProof::Rejected,true));
 UploadCheckpoint original{id,"PREVIOUS"},decoded;auto encoded=encodeCheckpoint(original);
 assert(!encoded.empty()&&decodeCheckpoint(encoded,id.key,decoded)&&encodeCheckpoint(decoded)==encoded);
 assert(!decodeCheckpoint(encoded,{id.key.title,string(32,'B')},decoded)&&!decodeCheckpoint(encoded.substr(0,encoded.size()-1),id.key,decoded));
 auto corrupt=original;corrupt.identity.id="../OTHER";assert(encodeCheckpoint(corrupt).empty());
 StreamInfo local;local.marker=strtoull(id.marker.c_str(),nullptr,16);local.archive=id.bytes;local.fullDigest=id.digest;
 assert(checkpointMatches(original,local));local.fullDigest=string(64,'B');assert(!checkpointMatches(original,local));
 Wire missing;missing.http=404;assert(recoverUploaded(missing,id)==RecoveryState::Missing);missing.net=28;assert(recoverUploaded(missing,id)==RecoveryState::Blocked);
 assert(recoverUploaded(object(hash),id)==RecoveryState::Uploaded&&recoverUploaded(object(""),id)==RecoveryState::Uploaded);
 assert(recoverUploaded(object(hash,"verified"),id)==RecoveryState::Published);
 assert(recoverUploaded(object(string(64,'B')),id)==RecoveryState::Blocked);
 GameKey queued{};string stem=hex64(id.key.title)+"-"+id.key.profile;
 assert(parseJob("job-"+stem+".pending",queued)&&sameKey(queued,id.key));
 assert(parseManual("manual-"+stem+".pending",queued)&&sameKey(queued,id.key));
 for(auto suffix:{".json",".json.tmp",".session",".session.tmp"})assert(parseCheckpoint("upload-"+stem+suffix,queued)&&sameKey(queued,id.key));
 assert(!parseCheckpoint("upload-"+stem+".bak",queued)&&!parseManual("manual-"+stem+".tmp",queued));
 const string uri=upload+"?uploadType=resumable&upload_id=TEST",key(64,'A'),context="checkpoint-A",salt(16,'S'),nonce(12,'N');string reopened;
 auto sealed=sealVault(key,context,uri,salt,nonce);assert(!sealed.empty()&&sealed.find(uri)==string::npos&&openVault(key,context,sealed,reopened)&&reopened==uri&&safeSession(reopened));
 assert(!openVault(key,"checkpoint-B",sealed,reopened));sealed.back()^=1;assert(!openVault(key,context,sealed,reopened));
 std::cout<<"PASS Drive metadata exact SHA256 full archive, size, identity and status; malformed/mismatch never media fallback; absent checksum retries bounded; no normal media download; publish requires proof; durable checkpoint rejects wrong identity and reconciles missing/staged/published/network failure\n";
}
