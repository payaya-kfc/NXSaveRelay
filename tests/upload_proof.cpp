#include "upload_proof.hpp"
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
 std::cout<<"PASS Drive metadata exact SHA256 full archive, size, identity and status; malformed/mismatch never media fallback; absent checksum retries bounded; no normal media download; publish requires proof\n";
}
