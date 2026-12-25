#include <switch.h>
#include <curl/curl.h>
#include <sys/stat.h>
#include <cerrno>
#include <atomic>
#include <malloc.h>
#include "diagnostics.hpp"
#include "batch_check.hpp"
#include "auto_policy.hpp"
#include "panel_adapter.hpp"
#include "resumable.hpp"
#include "save_stream.hpp"
#include "stream_restore.hpp"
#include "stream_versions.hpp"
#include "stream_live.hpp"
#include "single_slot.hpp"
#include "save_reader.hpp"
#include "vault.hpp"
#include "autologin.hpp"
#include "manager_catalog.hpp"
#include "layout_operations.hpp"
#include "history_retention.hpp"
#include "upload_checkpoint.hpp"
#include "notify.hpp"
#include "worker_shared.hpp"
#ifndef NX_WORKER
#include "manager_ui.hpp"
#include "borealis_manager.hpp"
#include "portable_save.hpp"
#include "create_save.hpp"
#include "export_check.hpp"
#endif
#define ROOT "sdmc:/config/NXCloudManager"
#define CLIENT "sdmc:/config/NXCloudDrive/google-client.json"
#define VAULT "sdmc:/config/NXCloudDrive/session.vault"
#ifdef NX_WORKER
#define REPORT ROOT "/worker.log"
#else
#define REPORT ROOT "/manager.log"
#endif
#define LEGACY_KEY "sdmc:/config/NXCloudDrive/session.auto-key"
#define LEGACY_VAULT "sdmc:/config/NXCloudDrive/session.auto-vault"
#define AUTO_KEY ROOT "/session.auto-key"
#define AUTO_VAULT ROOT "/session.auto-vault"
#define MANAGED ROOT "/account.managed"
#define SIGNED_OUT ROOT "/signed-out.flag"
namespace nx {
static_assert(streamMax==v2ArchiveMax);
static Drive drive;static bool sockets=false,nifm=false,online=false,permitBackup=false;
static uint64_t expiry=0;
static uint64_t seconds(){return armTicksToNs(armGetSystemTick())/1000000000ULL;}
string sha256(const string&s){unsigned char out[32];sha256CalculateHash(out,s.data(),s.size());return string(reinterpret_cast<char*>(out),32);}
static constexpr const char* diagnosticsFlag=ROOT "/diagnostics.enabled";
static bool diagnosticsEnabled(){return diagnosticsEnabledAt(diagnosticsFlag);}
void logstep(const string&s){appendDiagnostic(diagnosticsFlag,REPORT,seconds(),s);}
static void memoryReport(const string&prefix){
    if(!diagnosticsEnabled())return;
    u64 used=0,total=0;auto a=svcGetInfo(&used,InfoType_UsedMemorySize,CUR_PROCESS_HANDLE,0);
    auto b=svcGetInfo(&total,InfoType_TotalMemorySize,CUR_PROCESS_HANDLE,0);
    auto heap=mallinfo();
    logstep(prefix+" process_memory_bytes="+(R_SUCCEEDED(a)?std::to_string(used):"unknown")+" process_limit_bytes="+(R_SUCCEEDED(b)?std::to_string(total):"unknown")+" heap_allocated_bytes="+std::to_string(heap.uordblks)+" heap_free_arena_bytes="+std::to_string(heap.fordblks));
}
#ifndef NX_WORKER
static bool diagnosticsDisplay=false;
static bool toggleDiagnostics(){
    if(diagnosticsEnabled())return remove(diagnosticsFlag)==0&&R_SUCCEEDED(fsdevCommitDevice("sdmc"));
    return durableFlag(diagnosticsFlag)&&diagnosticsEnabled();
}
#endif
#ifndef NX_WORKER
static brls::Box* managerUiRoot=nullptr;
static bool uiRunning=false,showSettings=false,drawerOpen=false;
static size_t drawerCursor=0,settingsCursor=0;
static uint64_t drawerOpenedNs=0;
static bool drawerNeedsFrame=false;
static OperationLock appLock;static bool waitingLock=false;
static string busy;
static void drawManager();
void progress(const string&s){busy=s;drawManager();}
#else
static bool workerTransfer=false,workerPublished=false,workerSsl=false;
void progress(const string&s){
    if(s.rfind("2/4 Upload",0)==0){memoryReport("Upload start");workerTransfer=true;logstep(ultraNotify("Uploading save to Google Drive...")?"Worker upload start notification queued":"Worker upload start notification unavailable");}
    logstep(s);
}
#endif
static bool network(){
#ifdef NX_WORKER
    // System process uses BSD system service. No NIFM request is needed to
    // use an existing configured Wi-Fi network. Keep reduced transfer buffers.
    if(!sockets){
        auto c=*socketGetDefaultInitConfig();c.tcp_tx_buf_max_size=0x20000;c.tcp_rx_buf_max_size=0x20000;c.sb_efficiency=2;c.num_bsd_sessions=2;c.bsd_service_type=BsdServiceType_System;
        logstep("Worker socket init (bsd:s) starting");Result rc=socketInitialize(&c);
        logstep("Worker socket init rc="+std::to_string(rc)+" module="+std::to_string(R_MODULE(rc))+" desc="+std::to_string(R_DESCRIPTION(rc)));
        sockets=R_SUCCEEDED(rc);if(!sockets)return false;
    }
    if(!workerSsl){
        logstep("Worker ssl:s init starting");Result rc=sslInitialize(2);
        logstep("Worker SSL init rc="+std::to_string(rc)+" module="+std::to_string(R_MODULE(rc))+" desc="+std::to_string(R_DESCRIPTION(rc)));
        workerSsl=R_SUCCEEDED(rc);if(!workerSsl)return false;
    }
    if(!online){logstep("Worker curl init starting");auto rc=curl_global_init(CURL_GLOBAL_DEFAULT);logstep("Worker curl init rc="+std::to_string(rc));online=rc==CURLE_OK;if(!online)curl_global_cleanup();}
#else
    if(!sockets)sockets=R_SUCCEEDED(socketInitializeDefault());
    if(sockets&&!nifm)nifm=R_SUCCEEDED(nifmInitialize(NifmServiceType_User));
    if(nifm&&!online)online=curl_global_init(CURL_GLOBAL_DEFAULT)==CURLE_OK;
#endif
    return online;
}
struct Collector{string *s;size_t limit;};
static size_t collect(char*ptr,size_t size,size_t n,void*v){auto&c=*static_cast<Collector*>(v);if(!size||c.s->size()>c.limit||n>(c.limit-c.s->size())/size)return 0;c.s->append(ptr,size*n);return size*n;}
Response transport(const string&m,const string&u,const string&t,const string&body,const string&token){
    Response r;if(!online||!(panelTransport(permitBackup,m,u,t,token,body)||(m=="POST"&&token.empty()&&t=="application/x-www-form-urlencoded"&&(u==oauth+"device/code"||u==oauth+"token"))||(permitBackup&&m=="POST"&&u==files+"?fields=id"&&t=="application/json"))){r.net=CURLE_FAILED_INIT;logstep("Blocked transport outside approved operation");return r;}
    CURL*c=curl_easy_init();if(!c){r.net=CURLE_FAILED_INIT;return r;}
    curl_slist*h=nullptr;auto add=[&](const string&v){auto*p=curl_slist_append(h,v.c_str());if(p)h=p;else r.net=CURLE_OUT_OF_MEMORY;};
    add("Expect:");add("Cache-Control: no-cache");if(!token.empty())add("Authorization: Bearer "+token);if(!t.empty())add("Content-Type: "+t);
#define OPT(k,v) do{if(!r.net)r.net=curl_easy_setopt(c,CURLOPT_##k,v);}while(0)
    OPT(URL,u.c_str());OPT(SSL_VERIFYPEER,1L);OPT(SSL_VERIFYHOST,2L);OPT(FOLLOWLOCATION,0L);OPT(PROTOCOLS,(long)CURLPROTO_HTTPS);OPT(NOSIGNAL,1L);OPT(TIMEOUT,20L);OPT(CONNECTTIMEOUT,8L);OPT(USERAGENT,"NXSaveRelay/0.19.3");
    Collector ctx{&r.data,(m=="GET"&&u.size()>=10&&u.substr(u.size()-10)=="?alt=media")?realMax:size_t(131072)};
    OPT(WRITEFUNCTION,collect);OPT(WRITEDATA,&ctx);OPT(HTTPHEADER,h);
    if(m!="GET"){OPT(POSTFIELDS,body.data());OPT(POSTFIELDSIZE,(long)body.size());if(m=="POST"){OPT(POST,1L);}else{OPT(CUSTOMREQUEST,m.c_str());}}
#undef OPT
    if(!r.net){r.net=curl_easy_perform(c);}
    curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&r.http);curl_easy_cleanup(c);curl_slist_free_all(h);return r;
}
static bool config(){FILE*f=fopen(CLIENT,"rb");if(!f)return false;string raw(16385,0);size_t n=fread(raw.data(),1,raw.size(),f);bool ok=!ferror(f)&&n<raw.size();fclose(f);raw.resize(n);ok=ok&&drive.config(raw);clear(raw);return ok;}
static bool storeAuto(){
    string randomKey(32,0),salt(16,0),nonce(12,0);randomGet(randomKey.data(),randomKey.size());randomGet(salt.data(),salt.size());randomGet(nonce.data(),nonce.size());string key=hexBytes(randomKey);clear(randomKey);
    bool ok=saveAutomatic(AUTO_KEY,AUTO_VAULT,drive.id,drive.refreshToken,key,salt,nonce,hex64(randomGet64()));clear(key);return ok;
}
static bool markAccount(const char*path){
    if(existsPath(path))return R_SUCCEEDED(fsdevCommitDevice("sdmc"));
    FILE*f=fopen(path,"wb");if(!f)return false;
    bool ok=fwrite("NXACCOUNT1",1,10,f)==10&&fflush(f)==0;
    if(fclose(f))ok=false;
    return ok&&existsPath(path)&&R_SUCCEEDED(fsdevCommitDevice("sdmc"));
}
static bool automaticLogin(){
    if(existsPath(SIGNED_OUT))return false;
    #ifdef NX_WORKER
    bool legacy=false;
#else
    bool legacy=!existsPath(MANAGED)&&!existsPath(AUTO_KEY)&&!existsPath(AUTO_VAULT);
#endif
    const char*k=legacy?LEGACY_KEY:AUTO_KEY,*v=legacy?LEGACY_VAULT:AUTO_VAULT;
    if(!existsPath(k)||!existsPath(v))return false;
    string token;if(!config()||!openAutomatic(k,v,drive.id,token)){clear(token);logstep("Automatic cache unavailable or invalid");return false;}
    progress("Signing in automatically...");if(!network()){clear(token);logstep("Network initialization failed before OAuth; account kept");return false;}if(!drive.refreshWith(token)){clear(token);logstep("OAuth refresh request failed; account kept");return false;}
    expiry=seconds()+drive.life-15;
    if(legacy||drive.refreshToken!=token){
        if(!storeAuto()||!markAccount(MANAGED)){clear(token);logstep("Unable to persist isolated manager account; current session only");return true;}
    }
    clear(token);expiry=seconds()+drive.life-15;logstep("PASS automatic sign-in, no password prompt");return true;
}
#ifndef NX_WORKER
static bool rememberManager(){
    if(drive.refreshToken.empty()||!storeAuto()||!markAccount(MANAGED))return false;
    if(existsPath(SIGNED_OUT)){if(!clearAccountQueues())return false;return remove(SIGNED_OUT)==0&&R_SUCCEEDED(fsdevCommitDevice("sdmc"));}
    return true;
}
static bool signOutManager(){
    if(!markAccount(MANAGED)||!markAccount(SIGNED_OUT))return false;
    drive.logout();expiry=0;
    bool ok=clearAutomatic(AUTO_KEY,AUTO_VAULT);
    logstep(ok?"PASS manager signed out; original Drive login untouched":"Manager signed out; cache removal incomplete, auto login disabled");
    return true;
}
#endif
// Private resumable URI exists only in memory; do not log it, headers, token or metadata body.
static size_t header(char*ptr,size_t size,size_t n,void*v){
    if(!size||n>8192/size){return 0;}size_t count=size*n;string line(ptr,count);auto&ctx=*static_cast<Wire*>(v);
    auto colon=line.find(':');if(colon!=string::npos){string key=line.substr(0,colon);for(char&c:key)if(c>='A'&&c<='Z')c+=32;string val=line.substr(colon+1);while(!val.empty()&&(val.front()==' '||val.front()=='\t'))val.erase(0,1);while(!val.empty()&&(val.back()=='\r'||val.back()=='\n'||val.back()==' '))val.pop_back();if(key=="location")ctx.location=val;else if(key=="range")ctx.range=val;}return count;
}
struct Compare{const FileArchive*src;SdWriter*dest=nullptr;uint64_t offset=0;bool ok=true;std::vector<unsigned char> expected=std::vector<unsigned char>(src?65536:0);};
static size_t compareBody(char*p,size_t sz,size_t n,void*opaque){
    auto&c=*static_cast<Compare*>(opaque);if(!sz||n>65536/sz){c.ok=false;return 0;}size_t len=sz*n;if(c.src&&(!c.src->readAt(c.offset,c.expected.data(),len)||memcmp(c.expected.data(),p,len))){c.ok=false;return 0;}if(!c.dest||!c.dest->write(p,len)){c.ok=false;return 0;}c.offset+=len;return len;
}
static Wire wire(const string&method,const string&url,const string&body,const std::vector<string>&custom,Compare*compare=nullptr){Wire r;
    if(!online||drive.token.empty()||url.rfind("https://www.googleapis.com/",0)!=0){r.net=CURLE_FAILED_INIT;return r;}
    CURL*c=curl_easy_init();if(!c){r.net=CURLE_FAILED_INIT;return r;}curl_slist*h=nullptr;auto add=[&](const string&v){auto*p=curl_slist_append(h,v.c_str());if(p)h=p;else r.net=CURLE_OUT_OF_MEMORY;};add("Authorization: Bearer "+drive.token);add("Expect:");add("Cache-Control: no-cache");for(auto&v:custom)add(v);
#define OPT(k,v) do{if(!r.net)r.net=curl_easy_setopt(c,CURLOPT_##k,v);}while(0)
    OPT(URL,url.c_str());OPT(SSL_VERIFYPEER,1L);OPT(SSL_VERIFYHOST,2L);OPT(FOLLOWLOCATION,0L);OPT(PROTOCOLS,(long)CURLPROTO_HTTPS);OPT(NOSIGNAL,1L);OPT(TIMEOUT,60L);OPT(CONNECTTIMEOUT,8L);OPT(HTTPHEADER,h);OPT(HEADERFUNCTION,header);OPT(HEADERDATA,&r);
    Collector collectBody{&r.body,65536};if(compare){OPT(WRITEFUNCTION,compareBody);OPT(WRITEDATA,compare);}else{OPT(WRITEFUNCTION,collect);OPT(WRITEDATA,&collectBody);}
    if(method!="GET"){OPT(POSTFIELDS,body.data());OPT(POSTFIELDSIZE,(long)body.size());OPT(CUSTOMREQUEST,method.c_str());}
#undef OPT
    if(!r.net){r.net=curl_easy_perform(c);}curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&r.http);curl_easy_cleanup(c);curl_slist_free_all(h);return r;
}
static ApplicationAccess currentApplicationAccess(){
    if(R_FAILED(pmdmntInitialize()))return ApplicationAccess::Blocked;
    u64 pid=0,self=0;auto rc=pmdmntGetApplicationProcessId(&pid);pmdmntExit();
    bool override=false,selfOk=false;
#ifndef NX_WORKER
    // Full-RAM title override hosts NXSaveRelay itself, not the original game.
    override=appletGetAppletType()==AppletType_Application;
    if(override&&R_SUCCEEDED(rc)&&pid)selfOk=R_SUCCEEDED(svcGetProcessId(&self,CUR_PROCESS_HANDLE));
#endif
    return applicationAccess(rc==MAKERESULT(15,1),R_SUCCEEDED(rc),pid,override,selfOk,self);
}
bool gate(){
    if(!supportedEnvironment())return false;
#ifdef NX_WORKER
    if(!pathExists(workerEnabled)||pathExists(SIGNED_OUT))return false;
#else
    if(appletGetFocusState()!=AppletFocusState_InFocus)return false;
#endif
    auto access=currentApplicationAccess();
    logstep(access==ApplicationAccess::Idle?"PASS no application process running":access==ApplicationAccess::Self?"PASS NXSaveRelay owns full-RAM application PID":"Gate blocked: unrelated application or PM query unavailable");
    return access!=ApplicationAccess::Blocked;
}
static Wire layoutRequest(const string&method,const string&url,const string&body){
    if(!gate()||drive.token.empty()||seconds()>=expiry){Wire blocked;blocked.net=CURLE_ABORTED_BY_CALLBACK;return blocked;}
    return wire(method,url,body,{"Content-Type: application/json"});
}
#ifndef NX_WORKER
static bool organizeScanned(Slots&before,DriveLayout&layout,std::vector<LocatedArchive>&objects){
    if(!gate()||drive.token.empty())return false;
    if(objects.empty())return true;
    size_t changed=0;progress("Organizing verified cloud files; no content or save writes...");
    if(!organizeArchives(layout,before,objects,layoutRequest,changed))return false;
    Slots after;DriveLayout checked;std::vector<LocatedArchive> result;
    if(!scanCatalog(drive,after,checked,&result)||before.size()!=after.size()||objects.size()!=result.size())return false;
    std::map<string,const LocatedArchive*> byId;for(auto&obj:result)byId.emplace(obj.version.id,&obj);
    for(auto&obj:objects){auto it=byId.find(obj.version.id);if(it==byId.end()||!sameArchive(obj,*it->second)||obj.name!=it->second->name||obj.parent!=it->second->parent)return false;}
    for(auto&kv:before){auto it=after.find(kv.first);if(it==after.end()||it->second.id!=kv.second.id)return false;}
    logstep("PASS organized cloud archive count="+std::to_string(changed));
    {
        size_t retired=0;if(!applyHistory(checked,after,result,layoutRequest,retired))return false;
        if(retired){
            Slots finalSlots;DriveLayout finalLayout;std::vector<LocatedArchive> finalRows;std::vector<RetireAction> pending;
            if(!scanCatalog(drive,finalSlots,finalLayout,&finalRows)||finalSlots.size()!=after.size()||!planHistory(finalLayout,finalSlots,finalRows,pending)||!pending.empty())return false;
            for(auto&kv:after){auto it=finalSlots.find(kv.first);if(it==finalSlots.end()||!sameVersion(kv.second,it->second))return false;}
        }
        logstep("PASS history retained latest + up to 3; moved to Drive Trash="+std::to_string(retired));
    }
    return true;
}
static bool organizeLibrary(){
    Slots before;DriveLayout layout;std::vector<LocatedArchive> objects;
    return scanCatalog(drive,before,layout,&objects)&&organizeScanned(before,layout,objects);
}
#endif
// Checkpoint metadata has no OAuth token or resumable bearer URL. Persist
// the latter separately, sealed with the existing remembered-account key.
static bool loadCheckpoint(const GameKey&key,UploadCheckpoint&c){
    FILE*f=fopen(checkpointPath(key).c_str(),"rb");if(!f)return false;
    string bytes(1025,0);size_t n=fread(bytes.data(),1,bytes.size(),f);bool ok=!ferror(f)&&n<bytes.size();if(fclose(f))ok=false;bytes.resize(n);
    return ok&&decodeCheckpoint(bytes,key,c);
}
static bool saveCheckpoint(const UploadCheckpoint&c){
    string path=checkpointPath(c.identity.key),tmp=path+".tmp",raw=encodeCheckpoint(c);if(raw.empty()||pathExists(path)||!eraseState(tmp))return false;
    FILE*f=fopen(tmp.c_str(),"wb");if(!f)return false;bool ok=fwrite(raw.data(),1,raw.size(),f)==raw.size()&&fflush(f)==0;if(fclose(f))ok=false;
    if(!ok||R_FAILED(fsdevCommitDevice("sdmc"))||rename(tmp.c_str(),path.c_str())||R_FAILED(fsdevCommitDevice("sdmc")))return false;
    UploadCheckpoint check;return loadCheckpoint(c.identity.key,check)&&encodeCheckpoint(check)==raw;
}
static string sessionContext(const UploadCheckpoint&c){return hexBytes(sha256("NXSaveRelay resumable v1"+drive.id+encodeCheckpoint(c)));}
static bool persistUploadSession(const UploadCheckpoint&c,const string&url){
    if(!safeSession(url))return false;
    string key;if(!readAutoKey(AUTO_KEY,key))return false;
    string salt(16,0),nonce(12,0);randomGet(salt.data(),salt.size());randomGet(nonce.data(),nonce.size());string sealed=sealVault(key,sessionContext(c),url,salt,nonce);clear(key);
    string path=uploadSessionPath(c.identity.key),tmp=path+".tmp";bool ok=false;
    if(!sealed.empty()&&!pathExists(path)&&eraseState(tmp)){FILE*f=fopen(tmp.c_str(),"wb");if(f){ok=fwrite(sealed.data(),1,sealed.size(),f)==sealed.size()&&fflush(f)==0;if(fclose(f))ok=false;}}
    clear(sealed);return ok&&R_SUCCEEDED(fsdevCommitDevice("sdmc"))&&rename(tmp.c_str(),path.c_str())==0&&R_SUCCEEDED(fsdevCommitDevice("sdmc"));
}
static bool recoverUploadSession(const UploadCheckpoint&c,string&url){
    string key,sealed;bool ok=readAutoKey(AUTO_KEY,key)&&readVault(uploadSessionPath(c.identity.key),sealed)&&openVault(key,sessionContext(c),sealed,url)&&safeSession(url);clear(key);clear(sealed);if(!ok)clear(url);return ok;
}
static void cleanupUploadStage(const string&marker){
    if(!markerValid(marker))return;
    string dir=string(ROOT)+"/run-"+marker;
    // Only scratch files from a known upload transaction; no rollback or game save.
    eraseState(dir+"/capture.bin");eraseState(dir+"/download.bin");eraseState(dir+"/slotcheck.bin");rmdir(dir.c_str());
}
// Discard ordinary failed capture attempts that never reached a checkpoint;
// a durable transaction is retained for restart and verification.
struct UploadScratch{string marker;bool retain=false;~UploadScratch(){if(!retain)cleanupUploadStage(marker);}};
// Production streaming provider. No stock HOME UI changes. Writes only after one-shot consent.
static bool runBackup(const SaveRow&row,bool explicitRestart=false){
    if(!gate()||drive.token.empty()||seconds()>=expiry)return false;
    Slots all;DriveLayout initialLayout;std::vector<LocatedArchive> existingRows;
    if(!scanCatalog(drive,all,initialLayout,&existingRows,&row.key))return false;
    CloudVersions prior;prior.valid=true;prior.key=row.key;
    auto existing=all.find(slotKey(row.key));if(existing!=all.end())prior.items.push_back(existing->second);
    if(!existingRows.empty()&&needsOrganization(initialLayout,all,existingRows)){
        size_t changed=0;
        logstep(organizeArchives(initialLayout,all,existingRows,layoutRequest,changed)?"PASS prior slot migrated to structured folders":"Prior slot organization deferred; verified files remain readable");
    }
    string dir;auto profile=initialLayout.find(row.key.title,row.key.profile,"profile");
    if(profile&&initialLayout.find(row.key.title,row.key.profile,"history")&&profile->id!=initialLayout.root)dir=profile->id;
    initialLayout={};std::vector<LocatedArchive>().swap(existingRows);all.clear();
    if(!prior.items.empty()&&!prior.items.front().sha256Checksum.empty()){
        StreamInfo current;uint64_t mk=strtoull(prior.items.front().marker.c_str(),nullptr,16);
        if(!mk||!captureStream(row,mk,"",current,false)||!gate())return false;
        auto compared=metadataState(prior.items.front(),current);
        if(compared==SaveState::Synced){
            logstep("PASS current cloud slot metadata match; no upload");UploadCheckpoint completed;
            if(loadCheckpoint(row.key,completed)&&completed.identity.id==prior.items.front().id){
                cleanupUploadStage(completed.identity.marker);logstep("PASS recovered already verified publication; no duplicate upload");
#ifdef NX_WORKER
                workerTransfer=true;workerPublished=true;
#endif
            }
            return true;
        }
        if(compared!=SaveState::Different)return false;
        logstep("PASS prior archive metadata differs; no prior media download");
    }

    UploadCheckpoint checkpoint;bool recovering=pathExists(checkpointPath(row.key));
    RecoveryState recovery=RecoveryState::Missing;string session;bool resumed=false;
    const string previous=prior.items.empty()?"":prior.items.front().id;
    StreamInfo local;uint64_t m=0;
    if(recovering){
        const bool valid=loadCheckpoint(row.key,checkpoint);
        // A completed publication can be recognized by the normal current-slot
        // byte comparison even when Drive temporarily omits its SHA-256.
        if(valid&&checkpoint.identity.id==previous){if(!clearCheckpoint(row.key))return false;recovering=false;}
        else if(!valid||checkpoint.identity.parent!=dir||checkpoint.previous!=previous){
            if(!explicitRestart){logstep("Checkpoint invalid or cloud slot advanced; explicit upload confirmation required");return false;}
            if(!clearCheckpoint(row.key))return false;
            recovering=false;
        }
    }
    if(recovering){
        const auto&i=checkpoint.identity;
        m=strtoull(i.marker.c_str(),nullptr,16);
        if(!m||!captureStream(row,m,"",local,false)||!gate())return false;
        if(!checkpointMatches(checkpoint,local)){
            // A newer local save supersedes the unverified transaction.
            if(!clearCheckpoint(row.key))return false;
            recovering=false;logstep("Local save advanced; superseded upload checkpoint retired");
        }else{
            auto metadata=wire("GET",files+"/"+i.id+"?fields="+escape(uploadProofFields),"",{});recovery=recoverUploaded(metadata,i);
            if(recovery==RecoveryState::Blocked||recovery==RecoveryState::Published){logstep("Recovery metadata ambiguous; no publication");if(!explicitRestart||!clearCheckpoint(row.key))return false;recovering=false;recovery=RecoveryState::Missing;}
            if(recovering&&recovery==RecoveryState::Missing){
                if(recoverUploadSession(checkpoint,session)){resumed=true;logstep("PASS recovered resumable session; query accepted range");}
                else{if(!clearCheckpoint(row.key))return false;cleanupUploadStage(i.marker);recovering=false;logstep("Incomplete session unavailable; restart fresh from local save");}
            }else if(recovering)logstep("PASS recovered fully uploaded staging object; skip media upload");
        }
    }
    if(!recovering){m=randomGet64();if(!m)return false;}
    string marker=hex64(m),work=string(ROOT)+"/run-"+marker,capture=work+"/capture.bin",download=work+"/download.bin";
    if(mkdir(work.c_str(),0700)&&(!recovering||errno!=EEXIST))return false;
    UploadScratch scratch{marker,recovering};
    progress("1/4 Capture read-only save; verify durable SD stage...");
    FileArchive src;StreamInfo staged;
    bool reusable=recovering&&src.open(capture)&&verifyStream([&](uint64_t at,void*p,size_t n){return src.readAt(at,p,n);},src.total,row.key,staged)&&checkpointMatches(checkpoint,staged);
    if(!reusable){src.close();if(recovering&&!eraseState(capture))return false;if(!captureStream(row,m,capture,local,true)||!gate()||!src.open(capture)||(recovering&&!checkpointMatches(checkpoint,local))){logstep("Capture failed; staging retained");return false;}}
    logstep("PASS streamed local capture title="+hex64(row.key.title)+" bytes="+std::to_string(local.archive)+" raw="+std::to_string(local.raw));
    // Compare the verified active snapshot before publishing another one. This works across legacy and stream formats.
    if(const auto*slot=currentSlot(prior,row.key);!recovering&&slot&&slot->sha256Checksum.empty()){
        progress("Prior checksum unavailable; checking archive fallback...");string oldPath=work+"/slotcheck.bin";SdWriter oldWriter;if(!oldWriter.create(oldPath,slot->bytes))return false;Compare readSlot{nullptr,&oldWriter};auto gotSlot=wire("GET",files+"/"+slot->id+"?alt=media","",{},&readSlot);bool durable=oldWriter.finish();
        if(gotSlot.net||gotSlot.http!=200||!readSlot.ok||readSlot.offset!=slot->bytes||!durable){logstep("Current slot unreadable; old slot kept, backup stopped");return false;}
        FileArchive old;StreamInfo original,now;string oldContent,newContent;
        if(!old.open(oldPath)||!verifyStream([&](uint64_t off,void*p,size_t n){return old.readAt(off,p,n);},old.total,row.key,original,nullptr,&oldContent)||hex64(original.marker)!=slot->marker||!verifyStream([&](uint64_t off,void*p,size_t n){return src.readAt(off,p,n);},src.total,row.key,now,nullptr,&newContent)||now.digest!=local.digest){logstep("Current slot failed archive identity/integrity; no overwrite");return false;}
        const bool unchanged=hexOnly(oldContent,64)&&oldContent==newContent;old.close();if(remove(oldPath.c_str())){logstep("Current slot temporary cleanup failed");return false;}
        if(unchanged){StreamInfo fresh;if(!gate()||!captureStream(row,m,"",fresh,false)||fresh.digest!=local.digest){logstep("Local state changed during slot verification");return false;}logstep("PASS current cloud slot exact, unchanged save; no duplicate upload marker="+slot->marker);src.close();if(remove(capture.c_str())||rmdir(work.c_str()))logstep("Slot temp cleanup incomplete");return true;}
        logstep("Current slot differs; publish new verified object before changing visible current slot");
    }
    if(dir.empty()){
        Snapshots folders{drive};string rootDir;permitBackup=true;bool folderOk=folders.folder(true,rootDir);permitBackup=false;if(!folderOk)return false;
        DriveLayout stagingLayout;if(!listLayout(drive,rootDir,stagingLayout))return false;
        dir=ensureUploadParent(stagingLayout,row.key,layoutRequest);
        if(dir.empty()){logstep("Structured save folder unavailable; prior backup kept");return false;}
    }
    logstep("PASS structured profile upload parent");
    string id;
    if(recovering)id=checkpoint.identity.id;
    else{
        permitBackup=true;Response r;bool generated=drive.call("stream-save-id",r,"GET",files+"/generateIds?count=1&space=drive");permitBackup=false;if(!generated)return false;auto j=parse(r.data);auto a=get(j.get(),"ids");auto v=cJSON_GetArrayItem(a,0);id=cJSON_IsString(v)&&v->valuestring?v->valuestring:"";if(!cJSON_IsArray(a)||cJSON_GetArraySize(a)!=1||!safeid(id))return false;
        checkpoint={{row.key,id,dir,marker,src.total,local.fullDigest},previous};
        if(!saveCheckpoint(checkpoint)){scratch.retain=pathExists(checkpointPath(row.key));logstep("Unable to durably create upload checkpoint; no transfer");return false;}
        scratch.retain=true;
    }
    auto props=[&](const string&status){return "{\"nxcloudDiagnostic\":\"real-save-v2\",\"nxcloudStatus\":\""+status+"\",\"nxcloudTitle\":\""+hex64(row.key.title)+"\",\"nxcloudProfile\":\""+row.key.profile+"\",\"nxcloudMarker\":\""+marker+"\"}";};
    if(recovery!=RecoveryState::Uploaded){
        progress("2/4 Upload independent resumable snapshot...");
        if(!resumed){
            string meta="{\"id\":\""+id+"\",\"name\":\""+realName(row.key,marker)+"\",\"parents\":[\""+dir+"\"],\"mimeType\":\"application/octet-stream\",\"appProperties\":"+props("staging")+"}";
            auto begun=wire("POST",upload+"?uploadType=resumable&fields=id",meta,{"Content-Type: application/json; charset=UTF-8","X-Upload-Content-Type: application/octet-stream","X-Upload-Content-Length: "+std::to_string(src.total)});
            logstep("Resumable initiation HTTP="+std::to_string(begun.http)+" curl="+std::to_string(begun.net));if(begun.net||begun.http!=200||!safeSession(begun.location))return false;
            session=std::move(begun.location);if(!persistUploadSession(checkpoint,session))logstep("Session persistence unavailable; completed object recovery still enabled");
        }
        unsigned calls=0;bool expiredSession=false;bool ok=sendChunks(src,session,id,[&](const string&uri,const string&data,const string&range){
            if(!gate()){Wire canceled;canceled.net=CURLE_ABORTED_BY_CALLBACK;return canceled;}
            auto reply=wire("PUT",uri,data,{"Content-Type: application/octet-stream","Content-Range: "+range});++calls;memoryReport("Resumable chunk");logstep("Upload chunk/query "+std::to_string(calls)+" HTTP="+std::to_string(reply.http)+" curl="+std::to_string(reply.net));return reply;
        },resumed,&expiredSession);clear(session);
        if(!ok){if(expiredSession){auto meta=wire("GET",files+"/"+id+"?fields="+escape(uploadProofFields),"",{});if(recoverUploaded(meta,checkpoint.identity)==RecoveryState::Missing&&clearCheckpoint(row.key)){src.close();cleanupUploadStage(marker);logstep("Expired upload session; durable job will restart");}}logstep("Transfer incomplete; staging retained");return false;}
    }else progress("2/4 Upload recovered; verifying Drive object...");
    progress("3/4 Verify uploaded SHA-256 and size from Drive...");
    const auto&identity=checkpoint.identity;
    auto proof=verifyUploaded(identity,[&](const string&url){
        if(!gate()){Wire blocked;blocked.net=CURLE_ABORTED_BY_CALLBACK;return blocked;}
        return wire("GET",url,"",{});
    },[]{svcSleepThread(400000000LL);});
    if(proof==UploadProof::Rejected){logstep("Upload metadata rejected; staging retained, prior verified slot unchanged");return false;}
    bool mediaVerified=false;
    if(proof==UploadProof::ChecksumUnavailable){
        progress("Drive checksum unavailable; byte verification fallback...");
        if(!eraseState(download))return false;
        SdWriter out;if(!out.create(download,src.total))return false;Compare compare{&src,&out};auto got=wire("GET",files+"/"+id+"?alt=media","",{},&compare);bool committed=out.finish();logstep("Fallback readback HTTP="+std::to_string(got.http)+" curl="+std::to_string(got.net)+" compared="+std::to_string(compare.offset));if(got.net||got.http!=200||!compare.ok||compare.offset!=src.total||!committed)return false;
        FileArchive dst;StreamInfo checked;
        if(!dst.open(download)||!verifyStream([&](uint64_t at,void*p,size_t n){return dst.readAt(at,p,n);},dst.total,row.key,checked)||checked.fullDigest!=local.fullDigest||checked.digest!=local.digest||checked.marker!=m)return false;
        mediaVerified=true;logstep("PASS fallback archive byte verification");
    }else logstep("PASS Drive SHA256 + exact archive size, identity and staging; media download bytes=0");
    {Slots beforePublish;DriveLayout beforeLayout;if(!scanCatalog(drive,beforePublish,beforeLayout,nullptr,&row.key))return false;auto base=beforePublish.find(slotKey(row.key));if((base==beforePublish.end()?string():base->second.id)!=checkpoint.previous){logstep("Cloud current changed before publication; previous kept");return false;}}
    StreamInfo latestLocal;if(!gate()||!captureStream(row,m,"",latestLocal,false)||latestLocal.fullDigest!=local.fullDigest||latestLocal.digest!=local.digest){logstep("Local save changed before publication; stage not published");return false;}
    if(!gate())return false;
    auto published=wire("PATCH",files+"/"+id+"?fields="+escape(uploadProofFields),"{\"appProperties\":"+props("verified")+"}",{"Content-Type: application/json"});
    auto afterProof=uploadMetadataProof(published,identity,"verified");
    if(!publishProofAccepted(afterProof,mediaVerified)){
        // The server may have committed before the response was lost. Re-scan
        // the exact tagged object without undoing a valid verified publication.
        if(!published.net&&published.http==200&&gate()){
            auto check=wire("GET",files+"/"+id+"?fields="+escape(uploadProofFields),"",{});auto j=parse(check.body);auto p=get(j.get(),"appProperties");
            if(!check.net&&check.http==200&&uploadMetadataProof(check,identity,"verified")==UploadProof::Rejected&&str(j.get(),"id")==id&&parentId(j.get())==dir&&cJSON_IsTrue(get(j.get(),"ownedByMe"))&&cJSON_IsFalse(get(j.get(),"trashed"))&&str(p,"nxcloudStatus")=="verified"&&str(p,"nxcloudDiagnostic")=="real-save-v2"&&str(p,"nxcloudMarker")==marker&&str(p,"nxcloudTitle")==hex64(row.key.title)&&str(p,"nxcloudProfile")==row.key.profile){
                auto demoted=wire("PATCH",files+"/"+id+"?fields="+escape("id,appProperties"),"{\"appProperties\":"+props("staging")+"}",{"Content-Type: application/json"});logstep(demoted.net||demoted.http!=200?"Rejected object demotion not confirmed":"Rejected object demoted; prior kept");
            }
        }
        logstep("Publication response uncertain; retain checkpoint for catalog reconciliation");
        return false;
    }
    Slots observed;DriveLayout postLayout;std::vector<LocatedArchive> selected;
    if(!scanCatalog(drive,observed,postLayout,&selected,&row.key))return false;
    auto latest=observed.find(slotKey(row.key));if(latest==observed.end()||latest->second.id!=id||latest->second.bytes!=local.archive||(!latest->second.sha256Checksum.empty()?latest->second.sha256Checksum!=local.fullDigest:!mediaVerified))return false;
    #ifdef NX_WORKER
    workerPublished=true;
#endif
    logstep("PASS production stream backup marker="+marker+" bytes="+std::to_string(src.total)+" prior retained");
    {
        // All objects for the exact slot, bounded by the shared catalog limit.
        // A metadata move cannot invalidate the already verified backup.
        size_t changed=0;
        if(organizeArchives(postLayout,observed,selected,layoutRequest,changed)){
            logstep("PASS organized newly verified save");
            Slots one;one.emplace(slotKey(row.key),latest->second);
            observed.clear();selected.clear();
            std::vector<LocatedArchive> versions;size_t retired=0;
            bool trimmed=listRetentionSlot(drive,postLayout,row.key,versions)&&applyHistory(postLayout,one,versions,layoutRequest,retired);
            if(trimmed&&retired){std::vector<RetireAction> pending;trimmed=listRetentionSlot(drive,postLayout,row.key,versions)&&planHistory(postLayout,one,versions,pending)&&pending.empty();}
            if(trimmed)logstep("PASS history retained latest + up to 3; moved to Drive Trash="+std::to_string(retired));
            else logstep("Backup verified; history cleanup deferred safely");
        }
        else logstep("Cloud save verified; organization can be retried in manager");
    }
    src.close();cleanupUploadStage(marker);return true;
}
#ifndef NX_WORKER
static string pendingWork,pendingFile;static GameKey pendingKey;static StreamInfo pendingInfo;
static bool prepare(const SaveRow&row,const CloudVersion&version){
    pendingWork.clear();pendingFile.clear();pendingKey={};pendingInfo={};if(!gate()||drive.token.empty()||seconds()>=expiry)return false;
    auto mark=randomGet64();if(!mark)return false;string work=string(ROOT)+"/run-"+hex64(mark);if(mkdir(work.c_str(),0700))return false;string dest=work+"/download.bin";
    progress("Download selected verified snapshot; no save writes...");SdWriter writer;if(!writer.create(dest,version.bytes))return false;Compare compare{nullptr,&writer};auto got=wire("GET",files+"/"+version.id+"?alt=media","",{},&compare);bool committed=writer.finish();if(got.net||got.http!=200||!compare.ok||compare.offset!=version.bytes||!committed)return false;
    FileArchive target;StreamInfo info;if(!target.open(dest)||!verifyStream([&](uint64_t off,void*p,size_t n){return target.readAt(off,p,n);},target.total,row.key,info)||hex64(info.marker)!=version.marker||(!version.sha256Checksum.empty()&&info.fullDigest!=version.sha256Checksum))return false;
    pendingWork=work;pendingFile=dest;pendingKey=row.key;pendingInfo=info;logstep("PASS selected restore archive verified marker="+version.marker+" bytes="+std::to_string(info.archive));return true;
}
static void clearPending(bool cleanup){if(cleanup&&!pendingFile.empty()){if(remove(pendingFile.c_str())==0)rmdir(pendingWork.c_str());}pendingFile.clear();pendingWork.clear();pendingInfo={};pendingKey={};}
struct ManagerRow {SaveRow row{};bool local=false,autoSetting=false;CloudVersion cloud{};SaveState state=SaveState::Unknown;};
static std::vector<ManagerRow> items;static std::vector<ImportTarget> targets;static size_t targetCursor=0;static ImportTarget restoreTarget{};static bool pickingTarget=false;static size_t cursor=0;static bool environmentValid=false,linking=false,confirmUpload=false,confirmRestore=false,confirmSignOut=false,confirmBoot=false,confirmOrganize=false;static string status="Starting...",toast;static uint64_t toastUntil=0,deadline=0,nextPoll=0;
static void notify(const string&s){bool posted=ultraNotify(s);logstep(posted?"Ultrahand notification queued":"Local notification fallback");if(!posted){toast=s;toastUntil=seconds()+5;}}
static string labelFor(uint64_t title){
    string label="Game "+hex64(title);if(R_SUCCEEDED(nsInitialize())){std::unique_ptr<NsApplicationControlData> c(new NsApplicationControlData{});u64 actual=0;NacpLanguageEntry*e=nullptr;if(R_SUCCEEDED(nsGetApplicationControlData(NsApplicationControlSource_Storage,title,c.get(),sizeof(*c),&actual))&&actual>=sizeof(NacpStruct)&&R_SUCCEEDED(nacpGetLanguageEntry(&c->nacp,&e))&&e){auto name=safeLabel(e->name,sizeof e->name);if(!name.empty())label=name;}nsExit();}return label;
}
static bool autoEnabled(const ManagerRow&r){return r.local&&r.autoSetting;}
static bool toggleAuto(ManagerRow&r){
    if(!r.local||!hexOnly(r.row.key.profile,32)||!r.row.key.title)return false;
    string path=prefPath(r.row.key);
    if(existsPath(path)){bool ok=remove(path.c_str())==0&&!existsPath(path);if(ok){r.autoSetting=false;ok=(pathExists(manualPath(r.row.key))?eraseState(queuePath(r.row.key)):retireQueued(r.row.key))&&R_SUCCEEDED(fsdevCommitDevice("sdmc"));}return ok;}
    FILE*f=fopen(path.c_str(),"wb");if(!f)return false;
    bool ok=fwrite("NXAUTO1\n",1,8,f)==8&&fflush(f)==0;
    if(fclose(f))ok=false;
    if(!ok)remove(path.c_str());
    ok=ok&&existsPath(path);if(ok){ok=R_SUCCEEDED(fsdevCommitDevice("sdmc"));r.autoSetting=ok;}return ok;
}
static bool rebuild(bool fullScan){
    std::vector<SaveRow> rows;Slots slots;DriveLayout layout;std::vector<LocatedArchive> archives;
    if(!saveCatalog(rows)||!scanCatalog(drive,slots,layout,&archives))return false;
    if(needsOrganization(layout,slots,archives)){
        if(organizeScanned(slots,layout,archives))logstep("PASS automatic cloud layout migration");
        else logstep("Cloud layout migration deferred; verified saves still listed");
    }
    GameKey selected=cursor<items.size()?items[cursor].row.key:GameKey{};
    std::vector<ManagerRow> fresh;for(auto&r:rows){ManagerRow m;m.row=r;m.local=true;m.autoSetting=existsPath(prefPath(r.key));auto it=slots.find(slotKey(r.key));if(it==slots.end())m.state=SaveState::LocalOnly;else{m.cloud=it->second;slots.erase(it);}
        auto old=std::find_if(items.begin(),items.end(),[&](const ManagerRow&x){return x.local&&sameKey(x.row.key,r.key);});
        m.state=initialComparison(m.local,m.cloud,fullScan,old==items.end()?SaveState::Unknown:old->state,old==items.end()?CloudVersion{}:old->cloud);
        fresh.push_back(std::move(m));}
    for(auto&p:slots){ManagerRow m;m.row.key={p.first.first,p.first.second};m.row.label=labelFor(p.first.first);m.row.profileName="Cloud profile "+p.first.second.substr(0,4);m.cloud=p.second;m.state=SaveState::CloudOnly;fresh.push_back(std::move(m));}
    std::sort(fresh.begin(),fresh.end(),[](auto&a,auto&b){return a.row.label<b.row.label||(a.row.label==b.row.label&&a.row.key.profile<b.row.key.profile);});
    items=std::move(fresh);auto selectedIt=std::find_if(items.begin(),items.end(),[&](const ManagerRow&r){return sameKey(r.row.key,selected);});cursor=selectedIt==items.end()?0:size_t(selectedIt-items.begin());return true;
}
static bool prepareForTarget(const ManagerRow&source,const SaveRow&destination){
    if(!gate()||!prepare(source.row,source.cloud))return false;
    if(sameKey(source.row.key,destination.key))return true;
    FileArchive original;if(!original.open(pendingFile)){clearPending(true);return false;}
    string converted=pendingWork+"/portable.bin";SdWriter writer;StreamInfo info;uint64_t marker=randomGet64();
    if(!marker||!writer.create(converted,original.total)||!rebindArchive([&](uint64_t at,void*p,size_t n){return original.readAt(at,p,n);},original.total,source.row.key,destination.key,marker,[&](const void*p,size_t n){return writer.write(p,n);},info)||!writer.finish()){original.close();clearPending(false);return false;}
    original.close();FileArchive checked;StreamInfo result;
    if(!checked.open(converted)||!verifyStream([&](uint64_t at,void*p,size_t n){return checked.readAt(at,p,n);},checked.total,destination.key,result)||result.digest!=info.digest||result.marker!=marker){clearPending(false);return false;}
    checked.close();if(remove(pendingFile.c_str())){clearPending(false);return false;}
    pendingFile=converted;pendingKey=destination.key;pendingInfo=info;return true;
}
static uint64_t catalogEpoch=0;
static Thread checksumThread{};
static bool checksumActive=false,checksumThreadUsable=true;
static std::atomic<bool> checkCanceled{false},checkDone{false};
static uint64_t jobTicket=0;static size_t jobCursor=0;static SaveRow jobRow{};static CloudVersion jobCloud{};
static SaveState jobResult=SaveState::Unknown;
static bool canceled(){return checkCanceled.load(std::memory_order_acquire);}
static bool noApplicationForCheck(){
    return supportedEnvironment()&&appletGetFocusState()==AppletFocusState_InFocus&&currentApplicationAccess()!=ApplicationAccess::Blocked;
}
static void checksumEntry(void*){
    SaveState result=SaveState::Unknown;StreamInfo local;
    uint64_t marker=strtoull(jobCloud.marker.c_str(),nullptr,16);
    if(!canceled()&&!noApplicationForCheck())logstep("Metadata check blocked: unrelated application or PM query unavailable");
    if(!canceled()&&marker&&noApplicationForCheck()&&emptySave(jobRow)&&!canceled()&&noApplicationForCheck()){result=SaveState::EmptyLocal;logstep("PASS empty local save: restore only");}
    else if(!canceled()&&marker&&noApplicationForCheck()&&captureStream(jobRow,marker,"",local,false,canceled)&&!canceled()&&noApplicationForCheck()){
        result=metadataState(jobCloud,local);
        logstep(result==SaveState::Synced?"PASS async metadata-only SHA256 synchronized (0 archive bytes downloaded)":result==SaveState::Different?"PASS async metadata-only SHA256 different (0 archive bytes downloaded)":"Metadata comparison unavailable");
    }
    if(canceled())logstep("Async comparison canceled");
    jobResult=result;checkDone.store(true,std::memory_order_release);
}
static void cancelSelection(){
    checkCanceled.store(true,std::memory_order_release);
    // Keep already-computed metadata states. Only an in-flight row is requeued.
    for(auto&r:items)if(r.state==SaveState::Checking)r.state=SaveState::Waiting;
}
static void drainSelection(){
    cancelSelection();
    if(checksumActive){threadWaitForExit(&checksumThread);if(R_FAILED(threadClose(&checksumThread)))checksumThreadUsable=false;checksumActive=false;}
}
static void invalidateSlot(const GameKey&key){
    for(auto&r:items)if(r.local&&sameKey(r.row.key,key)&&!r.cloud.id.empty())r.state=SaveState::Waiting;
}
// One sequential background pass on app open/explicit refresh. Navigation is
// independent of the scan; completed row states remain cached for this session.
static bool pumpSelection(){
    bool redraw=false;
    if(checksumActive&&checkDone.load(std::memory_order_acquire)){
        threadWaitForExit(&checksumThread);if(R_FAILED(threadClose(&checksumThread)))checksumThreadUsable=false;checksumActive=false;
        if(jobTicket==catalogEpoch&&jobCursor<items.size()&&sameKey(items[jobCursor].row.key,jobRow.key)&&items[jobCursor].cloud.id==jobCloud.id&&!canceled()){
            items[jobCursor].state=jobResult;redraw=true;
        }
    }
    if(checksumActive||confirmUpload||confirmRestore||confirmSignOut||confirmBoot||confirmOrganize||pickingTarget||linking||drive.token.empty()||appletGetFocusState()!=AppletFocusState_InFocus)return redraw;
    auto next=std::find_if(items.begin(),items.end(),[](const ManagerRow&r){return r.state==SaveState::Waiting&&r.local&&!r.cloud.id.empty();});
    if(next==items.end()){if(redraw)memoryReport("Manager batch complete");return redraw;}
    auto&r=*next;
    if(r.cloud.sha256Checksum.empty()){r.state=SaveState::ChecksumUnavailable;logstep("Cloud checksum unavailable; no automatic download");return true;}
    if(!checksumThreadUsable){r.state=SaveState::Unknown;return true;}
    jobTicket=catalogEpoch;jobCursor=size_t(next-items.begin());jobRow=r.row;jobCloud=r.cloud;jobResult=SaveState::Unknown;
    checkCanceled.store(false,std::memory_order_release);checkDone.store(false,std::memory_order_release);
    s32 prio=0x2c;svcGetThreadPriority(&prio,CUR_THREAD_HANDLE);int workerPrio=std::clamp<int>(prio+4,0x2c,0x3a);
    Result rc=threadCreate(&checksumThread,checksumEntry,nullptr,nullptr,0x40000,workerPrio,-2);
    if(R_SUCCEEDED(rc)){rc=threadStart(&checksumThread);if(R_FAILED(rc))threadClose(&checksumThread);}
    if(R_FAILED(rc)){r.state=SaveState::Unknown;logstep("Async checksum worker failed to start rc="+std::to_string(rc));}
    else{checksumActive=true;r.state=SaveState::Checking;logstep("Batch checksum started title="+hex64(r.row.key.title));}
    return true;
}
static bool refreshCatalog(bool fullScan=true){
    drainSelection();++catalogEpoch;busy="Loading your Drive library...";drawManager();
    bool ok=rebuild(fullScan);if(!ok)items.clear();
    else logstep(fullScan?"App-wide metadata batch queued":"Updated catalog; retained unchanged session checks");
    busy.clear();return ok;
}
static void openTargets(bool another){
    if(cursor>=items.size()||drive.token.empty()||items[cursor].cloud.id.empty())return;
    drainSelection();auto&r=items[cursor];std::vector<SaveRow> local;
    for(auto&item:items)if(item.local)local.push_back(item.row);
    targets=importTargets(r.row.key,local);
    if(another)targets.erase(std::remove_if(targets.begin(),targets.end(),[&](const ImportTarget&target){return !target.missing&&sameKey(target.row.key,r.row.key);}),targets.end());
    targetCursor=0;for(size_t i=0;i<targets.size();i++)if(sameKey(targets[i].row.key,r.row.key))targetCursor=i;
    pickingTarget=true;
}
using manager_ui::SaveCommand;
static void resumeManualUpload(){
    if(drive.token.empty()||pathExists(SIGNED_OUT)||!gate())return;
    auto pending=pendingJobs(true);if(pending.empty())return;
    auto it=std::find_if(items.begin(),items.end(),[&](const ManagerRow&r){return r.local&&std::any_of(pending.begin(),pending.end(),[&](const GameKey&k){return sameKey(r.row.key,k);});});
    if(it==items.end()){status="Queued upload awaits its local save.";return;}
    const GameKey key=it->row.key;
    drainSelection();notify("Resuming queued upload...");bool ok=runBackup(it->row);busy.clear();
    if(ok){retireQueued(key);invalidateSlot(key);refreshCatalog(false);status="Queued upload verified.";}else status="Queued upload retained; X to retry.";
    notify(ok?"Queued upload verified":"Queued upload not complete");
}
static bool canAct(SaveCommand cmd,const ManagerRow&r){
    return manager_ui::available(cmd,r.state,!drive.token.empty(),r.local,!r.cloud.id.empty());
}
static void invokeSaveAction(SaveCommand cmd){
    if(cursor>=items.size()||!canAct(cmd,items[cursor])){status="Action unavailable for this save.";return;}
    if(cmd==SaveCommand::Auto){drainSelection();status=toggleAuto(items[cursor])?"Auto upload preference saved for this NAND.":"Could not save preference.";return;}
    drawerOpen=false;
    if(cmd==SaveCommand::Upload){drainSelection();confirmUpload=true;}
    else openTargets(cmd==SaveCommand::Import);
}
static void openDrawer(){
    if(cursor>=items.size())return;
    drawerOpen=true;drawerCursor=0;drawerNeedsFrame=true;drawerOpenedNs=armTicksToNs(armGetSystemTick());
}
static bool drawerAnimating(){
    return drawerOpen&&drawerNeedsFrame;
}
static manager_ui::LiveUiState drawnUi;
static uint64_t uiRebuilds=0;
static int workerDisplayState(){return !workerRunning()?0:pathExists(workerReady)?2:1;}
static manager_ui::LiveUiState liveUiState(){
    return {status,busy,!toast.empty()&&seconds()<toastUntil,linking,
        showSettings&&pathExists(workerBoot),showSettings?workerDisplayState():-1};
}
static void drawManager(){
    if(!uiRunning||!managerUiRoot)return;
    using namespace nxui;
    Palette p;auto* root=managerUiRoot;
    ++uiRebuilds;drawnUi=liveUiState();
    root->clearViews();++artFrame;root->setBackgroundColor(p.bg);
    label(root,80,25,360,52,showSettings?"Settings":"Save Data Cloud",33,p.text);
    label(root,445,28,425,46,showSettings?string("NXSaveRelay v0.19.3 · ")+nandName(activeNand):cursor<items.size()?hex64(items[cursor].row.key.title):"NXSaveRelay",18,p.muted);
    label(root,917,27,303,48,drive.token.empty()?"Drive disconnected":"Google Drive connected",20,drive.token.empty()?p.warn:p.accent);
    line(root,30,86,1220,p.border);
    if(!environmentValid){
        label(root,180,230,920,70,"Compatible Atmosphere required",38,p.warn,true);
        label(root,180,310,920,60,"Firmware 23.0+ and Atmosphere 1.12.3+ required.",23,p.muted,true,true);
    }else if(waitingLock){
        label(root,180,240,920,72,"Waiting for background operation",34,p.text,true);
        label(root,180,320,920,65,"Minus: request worker stop  /  + Exit",23,p.muted,true);
        label(root,180,385,920,64,"If stuck, hold ZL + ZR and press Minus to stop only NXSaveRelay worker.",19,p.warn,true,true);
    }else if(linking){
        label(root,180,175,920,65,"Connect your Google account",38,p.text,true);
        label(root,180,254,920,46,"Open the following address on another device:",22,p.muted,true);
        label(root,180,303,920,48,drive.verify,26,p.accent,true);
        box(root,362,362,556,104,p.panel,10);
        label(root,362,370,556,88,drive.code,54,p.text,true);
        label(root,180,486,920,48,"Waiting for authorization...  B Cancel",22,p.muted,true);
    }else if(showSettings){
        bool connected=!drive.token.empty(),running=drawnUi.worker!=0;
        setting(root,109,"Google account","Remembered sign-in works automatically.",connected?"L · Sign out":"L · Link Google",p,true,settingsCursor==0);
        setting(root,195,"Background service","Uploads changed saves after a game closes.",running?(drawnUi.worker==2?"− · Running":"− · Starting"):"− · Start worker",p,connected,settingsCursor==1);
        setting(root,281,"Start with system","Shared SD setting; waits for HOME startup.",drawnUi.boot?"ZR · On":"ZR · Off",p,connected,settingsCursor==2);
        setting(root,367,"Diagnostics","Enable only for troubleshooting.",diagnosticsDisplay?"R Stick · On":"R Stick · Off",p,true,settingsCursor==3);
        setting(root,453,"Repair cloud organization","Restore Title ID / Profile / Latest.bin + 3 history.","→ Repair",p,connected,settingsCursor==4);
    }else{
        if(items.empty()){
            label(root,160,245,960,66,drive.token.empty()?"Connect Google Drive":"No saves found",36,p.text,true);
            label(root,160,320,960,52,drive.token.empty()?"L  Link your account to see your cloud saves.":"X  Refresh your library.",23,p.accent,true);
        }else if(cursor<items.size()){
            const size_t first=listStart(cursor,items.size());
            for(size_t i=first;i<items.size()&&i<first+listCapacity;i++){
                auto&r=items[i];bool selected=i==cursor;
                float x=73,y=110+99*(i-first);
                if(selected)focus(root,x-2,y-2,510,94,p);else box(root,x,y,506,90,p.panel,2);
                cover(root,x+12,y+11,68,r.row.key.title,p);
                gameTitle(root,x+94,y+5,398,32,r.row.label,23,selected?p.accent:p.text);
                label(root,x+94,y+38,398,25,r.row.profileName,18,p.muted);
                auto color=r.state==SaveState::Synced?p.accent:r.state==SaveState::Different?p.warn:p.muted;
                label(root,x+94,y+63,398,24,manager_ui::state(r.state),16,color);
            }
            if(items.size()>listCapacity){
                float h=488.0f*listCapacity/items.size();
                float y=110+(488-h)*first/(items.size()-listCapacity);
                box(root,585,y,3,h,p.accent,1);
            }
            auto&r=items[cursor];
            box(root,601,110,604,488,p.panel,2);
            cover(root,621,130,122,r.row.key.title,p);
            gameTitle(root,760,122,423,72,r.row.label,29,p.text,true);
            label(root,760,199,423,31,r.row.profileName,21,p.muted);
            auto syncColor=r.state==SaveState::Synced?p.accent:r.state==SaveState::Different?p.warn:p.text;
            label(root,760,232,423,31,manager_ui::state(r.state),22,syncColor);
            line(root,621,273,564,p.border);
            string date=r.cloud.id.empty()?"Not backed up":r.cloud.created;
            if(date.size()>=19&&date[10]=='T')date=date.substr(0,10)+" "+date.substr(11,8)+" UTC";
            label(root,621,280,243,40,"Local save",21,p.text);
            label(root,872,280,311,40,r.local?"Available":"Not on console",20,r.local?p.accent:p.muted);
            line(root,621,323,564,p.border);
            label(root,621,326,243,40,"Cloud backup",21,p.text);
            label(root,872,326,311,40,date,18,r.cloud.id.empty()?p.muted:p.text);
            line(root,621,369,564,p.border);
            label(root,621,372,243,40,"Archive size",21,p.text);
            label(root,872,372,311,40,r.cloud.id.empty()?"—":std::to_string(r.cloud.bytes/1024)+" KiB",20,p.text);
            line(root,621,415,564,p.border);
            label(root,621,418,243,40,"Auto upload",21,p.text);
            label(root,872,418,311,40,r.local?(autoEnabled(r)?"On":"Off"):"Unavailable",20,r.local&&autoEnabled(r)?p.accent:p.muted);
            line(root,621,466,564,p.border);
            // Same action gate as the actual controller dispatch and drawer.
            for(size_t i=0;i<2;i++){
                auto cmd=i==0?SaveCommand::Upload:SaveCommand::Download;
                bool enabled=canAct(cmd,r);float x=621+288*i;
                auto*b=box(root,x,482,276,56,enabled?p.selected:p.bg,3);
                if(enabled){b->setBorderColor(p.border);b->setBorderThickness(1);}
                label(root,x+9,482,258,56,i==0?"R   Upload save":"Y   Download save",21,enabled?p.accent:p.disabled,true);
            }
            label(root,621,546,564,42,"ZL   Import to another profile",19,canAct(SaveCommand::Import,r)?p.text:p.disabled,true);
        }
    }
    string footerStatus=status;
    if(cursor<items.size()&&!showSettings&&status=="Selected save."){
        auto&r=items[cursor];footerStatus=r.cloud.id.empty()?"No cloud backup yet":"Cloud: "+r.cloud.created+"  ·  "+std::to_string(r.cloud.bytes/1024)+" KiB";
    }
    label(root,80,616,1130,30,footerStatus,17,p.muted);
    line(root,30,649,1220,p.border);
    label(root,80,658,280,50,showSettings?string("NXSaveRelay v0.19.3 · ")+nandName(activeNand):items.empty()?"0 / 0":std::to_string(cursor+1)+" / "+std::to_string(items.size()),20,p.text);
    if(showSettings){
        hint(root,780,662,"B","Back",116,p);hint(root,900,662,"X","Refresh",155,p);hint(root,1055,662,"A","Select",146,p);
    }else{
        // Visual order follows the standard homebrew footer; old quick transfer keys remain available.
        hint(root,445,662,"L","Account",137,p);hint(root,588,662,"B","Settings",147,p);hint(root,740,662,"X","Refresh",145,p);hint(root,892,662,"+","Exit",104,p);hint(root,1005,662,"A","Save options",215,p);
    }
    if(drawerOpen&&cursor<items.size()&&!showSettings){
        auto&r=items[cursor];
        auto ns=armTicksToNs(armGetSystemTick())-drawerOpenedNs;
        float t=std::min(1.f,float(ns)/180000000.f);drawerNeedsFrame=t<1.f;float ease=1-(1-t)*(1-t)*(1-t);
        float x=1280-450*ease;
        box(root,x,0,450,720,p.drawer);
        label(root,x+26,24,398,50,"Save Options",32,p.text);
        line(root,x+15,86,420,p.border);
        cover(root,x+27,104,76,r.row.key.title,p);
        gameTitle(root,x+118,102,310,35,r.row.label,23,p.text);
        label(root,x+118,138,310,27,r.row.profileName,18,p.muted);
        label(root,x+27,191,400,29,manager_ui::state(r.state),22,r.state==SaveState::Synced?p.accent:p.text);
        string date=r.cloud.id.empty()?"No cloud backup":r.cloud.created;
        if(date.size()>=19&&date[10]=='T')date=date.substr(0,10)+" "+date.substr(11,8)+" UTC";
        label(root,x+27,224,400,28,date,18,p.muted);
        label(root,x+27,253,400,28,r.cloud.id.empty()?"":std::to_string(r.cloud.bytes/1024)+" KiB  ·  Verified archive",17,p.muted);
        option(root,x+15,302,420,"Upload save","R",p,canAct(SaveCommand::Upload,r),drawerCursor==0);
        option(root,x+15,372,420,"Download save","Y",p,canAct(SaveCommand::Download,r),drawerCursor==1);
        option(root,x+15,442,420,"Import another profile","ZL",p,canAct(SaveCommand::Import,r),drawerCursor==2);
        option(root,x+15,512,420,"Auto upload",r.local?(autoEnabled(r)?"On":"Off"):"N/A",p,canAct(SaveCommand::Auto,r),drawerCursor==3);
        line(root,x+15,649,420,p.border);
        hint(root,x+205,662,"B","Back",105,p);hint(root,x+320,662,"A","OK",110,p);
    }
    if(pickingTarget){
        box(root,0,0,1280,720,p.shade);box(root,0,199,1280,521,p.panel);
        label(root,70,215,1140,50,"Select destination profile",30,p.text);
        line(root,30,271,1220,p.border);size_t first=targetCursor>3?targetCursor-3:0;
        for(size_t i=first;i<targets.size()+1&&i<first+4;i++){
            float y=294+75*(i-first);
            if(i==targetCursor)focus(root,275,y,730,64,p);else line(root,275,y,730,p.border);
            bool allowed=i==targets.size()||targets[i].allowed;
            string name=i==targets.size()?"Download archive to SD (no live import)":(targets[i].allowed?(targets[i].missing?"Create save  ·  ":"Restore  ·  "):"Unavailable  ·  ")+targets[i].row.profileName;
            label(root,294,y,690,64,name,23,allowed?(i==targetCursor?p.accent:p.text):p.disabled);
        }
        line(root,30,649,1220,p.border);hint(root,1000,662,"B","Back",105,p);hint(root,1115,662,"A","Select",108,p);
    }
    if(confirmBoot)modal(root,p,pathExists(workerBoot)?"Disable start with system?":"Start NXSaveRelay with system?",pathExists(workerBoot)?"The current worker keeps running until stopped.":"Shared SD setting; starts on either Atmosphere NAND.","Recovery: remove only this worker's boot2.flag in Hekate.","A Confirm     B Cancel");
    if(confirmOrganize)modal(root,p,"Organize cloud saves?","Title ID / Profile / Latest.bin + History","Keep Latest + 3 history. Older backups move to Drive Trash.","A Confirm     B Cancel");
    if(confirmSignOut)modal(root,p,"Sign out of Google Drive?","Cloud saves are unchanged.","The background service will stop.","A Confirm     B Cancel");
    if(confirmUpload||confirmRestore)modal(root,p,confirmUpload?"Upload this save?":restoreTarget.missing?"Create and import save?":"Replace local save?",confirmRestore&&cursor<items.size()?string("Destination (")+nandName(activeNand)+"): "+items[cursor].row.label+" / "+restoreTarget.row.profileName:"Existing cloud backup is kept until verification.",confirmRestore?(restoreTarget.missing?"Create a new empty save area; no existing save overwritten.":"A verified rollback is saved before any live write."):"NXSaveRelay verifies the uploaded archive before publishing Latest.",confirmRestore?"Hold ZL + ZR and press A     B Cancel":"A Confirm     B Cancel");
    if(!busy.empty())modal(root,p,"Please wait",busy,"Keep NXSaveRelay open during this operation.","");
    if(drawnUi.toast){box(root,32,24,650,60,p.selected,8);label(root,50,24,610,60,toast,24,p.accent);}
    uiRunning=brls::Application::mainLoop();
}
static bool toggleWorker(){
    if(!gate()||drive.token.empty()||pathExists(SIGNED_OUT))return false;
    if(workerRunning())return stopWorkerRequested();
    if(!pathExists(workerModule))return false;
    if(pathExists(workerReady)&&remove(workerReady))return false;
    if(!durableFlag(workerEnabled))return false;
    NcmProgramLocation loc{};loc.program_id=workerTitle;loc.storageID=NcmStorageId_None;u64 pid=0;
    Result rc=pmshellInitialize();if(R_SUCCEEDED(rc)){rc=pmshellLaunchProgram(0,&loc,&pid);pmshellExit();}
    logstep("Manual launch worker rc="+std::to_string(rc));if(R_FAILED(rc)){remove(workerEnabled);return false;}return true;
}
static bool exportExisting=false;
static bool verifyExportFile(const string&path,const ManagerRow&r,const string&hash){
    if(!hexOnly(hash,64))return false;
    struct stat st{};if(stat(path.c_str(),&st)||!S_ISREG(st.st_mode)||st.st_size<0||uint64_t(st.st_size)!=r.cloud.bytes)return false;
    FILE*f=fopen(path.c_str(),"rb");if(!f)return false;
    auto read=[&](uint64_t off,void*p,size_t n){return off<=LONG_MAX&&fseek(f,long(off),SEEK_SET)==0&&fread(p,1,n,f)==n;};
    bool ok=matchesExport(r.row.key,r.cloud,read,uint64_t(st.st_size),hash);
    return fclose(f)==0&&ok;
}
static bool cloudExport(ManagerRow&r){
    exportExisting=false;
    if(!gate()||!markerValid(r.cloud.marker)||r.cloud.id.empty())return false;
    const string folder=string(ROOT)+"/downloads";if(!ensureDir(folder))return false;
    const string dest=folder+"/"+realName(r.row.key,r.cloud.marker);
    if(verifyExportFile(dest,r,r.cloud.sha256Checksum)){
        exportExisting=true;logstep("PASS existing SD archive verified; no duplicate download");return true;
    }
    notify("Downloading save...");
    if(!prepare(r.row,r.cloud))return false;
    const string expected=pendingInfo.fullDigest;
    if(verifyExportFile(dest,r,expected)){clearPending(true);exportExisting=true;logstep("PASS existing SD archive identical to verified download");return true;}
    // Preserve any existing conflicting file. Never silently delete it.
    string backup=dest+".old-"+hex64(randomGet64());bool existed=existsPath(dest);
    if(existed){
        struct stat st{};if(stat(dest.c_str(),&st)||!S_ISREG(st.st_mode)||existsPath(backup)||rename(dest.c_str(),backup.c_str())){clearPending(true);return false;}
    }
    if(rename(pendingFile.c_str(),dest.c_str())){
        if(existed)rename(backup.c_str(),dest.c_str());
        clearPending(true);return false;
    }
    if(!verifyExportFile(dest,r,expected)||R_FAILED(fsdevCommitDevice("sdmc"))){
        string failed=dest+".unverified-"+hex64(randomGet64());
        if(!existsPath(failed)&&rename(dest.c_str(),failed.c_str())==0&&existed)rename(backup.c_str(),dest.c_str());
        clearPending(false);return false;
    }
    rmdir(pendingWork.c_str());clearPending(false);logstep("PASS SD export verified");return true;
}

}
int main(){using namespace nx;
    environmentValid=initializeEnvironment()&&ensureStateRoot();
    if(environmentValid){mkdir(ROOT,0700);logstep("Borealis graphics init");}
    brls::Logger::setLogLevel(brls::LogLevel::LOG_ERROR);
    if(!brls::Application::init()){if(environmentValid)logstep("Borealis graphics init failed");return 1;}
    brls::Application::createWindow("NXSaveRelay");
    if(environmentValid){logstep("PASS Borealis Deko3D window ready");memoryReport("Borealis GPU startup");}
    brls::Application::setGlobalQuit(false);
    managerUiRoot=new brls::Box(brls::Axis::COLUMN);
    managerUiRoot->setFocusable(false);
    brls::Application::pushActivity(new brls::Activity(managerUiRoot),brls::TransitionAnimation::NONE);
    brls::Application::blockInputs(true); // Preserve the tested raw controller safety gates.
    uiRunning=true;
    PadState pad;padConfigureInput(1,HidNpadStyleSet_NpadStandard);padInitializeDefault(&pad);
    if(environmentValid){mkdir(ROOT,0700);diagnosticsDisplay=diagnosticsEnabled();waitingLock=!appLock.acquire(true);logstep(string("NXSaveRelay standalone 0.19.3 Borealis split view start; NAND=")+nandName(activeNand));logstep(brls::Application::getFont(brls::FONT_REGULAR)>=0?"PASS Borealis system font loaded":"Borealis font unavailable");memoryReport("Manager startup");if(!waitingLock&&automaticLogin()){if(refreshCatalog()){status="Library loaded.";resumeManualUpload();}else status="Cloud or comparison unavailable; X retry.";}else status="L to link Google.";busy.clear();}
    else status="Unsupported firmware or Atmosphere; no save operations.";
    drawManager();uint64_t nowDraw=seconds();bool wasFocused=appletGetFocusState()==AppletFocusState_InFocus;
    while(uiRunning){
        padUpdate(&pad);auto k=padGetButtonsDown(&pad);auto now=seconds();if(k&HidNpadButton_Plus)break;
        if(!environmentValid){uiRunning=brls::Application::mainLoop();continue;}
        bool plain=!waitingLock&&!linking&&!pickingTarget&&!confirmUpload&&!confirmRestore&&!confirmBoot&&!confirmSignOut&&!confirmOrganize;
        if(plain||pickingTarget){
            if(k&HidNpadButton_StickLUp)k|=HidNpadButton_Up;
            if(k&HidNpadButton_StickLDown)k|=HidNpadButton_Down;
        }
        if(plain&&showSettings){
            if(k&(HidNpadButton_Up|HidNpadButton_Down)){settingsCursor=nxui::menuMove(settingsCursor,5,(k&HidNpadButton_Down)!=0);drawManager();continue;}
            if(k&HidNpadButton_A){
                static constexpr u64 options[]={HidNpadButton_L,HidNpadButton_Minus,HidNpadButton_ZR,HidNpadButton_StickR,HidNpadButton_Right};
                if(drive.token.empty()&&settingsCursor!=0&&settingsCursor!=3){status="Connect Google Drive first.";drawManager();continue;}
                k=options[settingsCursor];
            }
        }
        if(k&HidNpadButton_StickR){
            bool was=diagnosticsEnabled();bool ok=toggleDiagnostics();diagnosticsDisplay=diagnosticsEnabled();
            status=ok?(was?"Diagnostics disabled; previous logs retained.":"Diagnostics enabled for manager and background worker."):"Could not change diagnostics setting.";
            if(ok&&!was){logstep(string("Diagnostics explicitly enabled, NXSaveRelay 0.19.3; NAND=")+nandName(activeNand));memoryReport("Manager");}
            drawManager();continue;
        }
        if(waitingLock){
            if(k&HidNpadButton_Minus){
                stopWorkerRequested();
                if((padGetButtons(&pad)&(HidNpadButton_ZL|HidNpadButton_ZR))==(HidNpadButton_ZL|HidNpadButton_ZR)&&!pathExists(workerEnabled)&&workerRunning()){
                    auto rc=pmshellInitialize();if(R_SUCCEEDED(rc)){rc=pmshellTerminateProgram(workerTitle);pmshellExit();}logstep("Explicit forced worker stop rc="+std::to_string(rc));status=R_SUCCEEDED(rc)?"Worker stopped; pending job retained.":"Unable to stop worker. Reboot safely.";
                }else status="Worker stop requested; pending job retained.";
                drawManager();
            }
            if(appLock.acquire(true)){waitingLock=false;if(automaticLogin()&&refreshCatalog()){status="Library loaded.";resumeManualUpload();}else status="Cloud unavailable; L reconnect.";busy.clear();drawManager();}
            if(uiRunning)uiRunning=brls::Application::mainLoop();
            svcSleepThread(250000000);continue;
        }
        bool focused=appletGetFocusState()==AppletFocusState_InFocus;
        if(focused!=wasFocused){if(!focused)cancelSelection();wasFocused=focused;}
        if(!drive.token.empty()&&now>=expiry){drainSelection();drive.logout();items.clear();drawerOpen=false;pickingTarget=confirmUpload=confirmRestore=confirmBoot=confirmSignOut=confirmOrganize=false;clearPending(true);status="Session expired; L reconnect.";}
        if(linking){
            if(k&HidNpadButton_B||now>=deadline){drive.cancel();linking=false;status="Link canceled or expired.";}
            else if(now>=nextPoll){if(drive.poll()){linking=false;expiry=seconds()+drive.life-15;bool stored=rememberManager();bool loaded=refreshCatalog();status=loaded?(stored?"Google linked and remembered.":"Google linked for this session only."):"Google linked; library unavailable.";}
                else if(!drive.waiting){linking=false;status=drive.error;}
                nextPoll=seconds()+drive.interval+1;}
        }else if(confirmOrganize){
            if(k&HidNpadButton_B){confirmOrganize=false;status="Canceled.";}
            else if(k&HidNpadButton_A){confirmOrganize=false;bool ok=organizeLibrary();
                busy.clear();refreshCatalog(false);status=ok?"Drive organized; verified saves retained.":"Organization incomplete; verified saves retained. Retry to resume.";}
        }else if(confirmBoot){
            if(k&HidNpadButton_B){confirmBoot=false;status="Canceled.";}
            else if(k&HidNpadButton_A){confirmBoot=false;bool was=pathExists(workerBoot);bool ok=was?disableWorkerBoot():(gate()&&!drive.token.empty()&&!pathExists(SIGNED_OUT)&&enableWorkerBoot());status=ok?(was?"Auto-start disabled.":"Auto-start enabled for next Atmosphere boot."):"Could not change auto-start.";logstep(status);}
        }else if(confirmSignOut){
            if(k&HidNpadButton_B){confirmSignOut=false;status="Canceled.";}
            else if(k&HidNpadButton_A){confirmSignOut=false;drainSelection();if(signOutManager()){stopWorkerRequested();clearAccountQueues();clearPending(true);items.clear();targets.clear();status="Signed out. Press L to link a Google account.";}else status="Unable to persist sign-out; retry."; }
        }else if(pickingTarget){
            if(k&HidNpadButton_B){pickingTarget=false;status="Canceled.";}
            else if(k&HidNpadButton_Up)targetCursor=(targetCursor+targets.size())%(targets.size()+1);
            else if(k&HidNpadButton_Down)targetCursor=(targetCursor+1)%(targets.size()+1);
            else if(k&HidNpadButton_A){pickingTarget=false;auto&source=items[cursor];
                if(targetCursor==targets.size()){bool ok=cloudExport(source);status=ok?(exportExisting?"Already downloaded; existing archive verified.":"Archive stored in /config/NXCloudManager/downloads."):"Download/export failed; existing files kept.";notify(ok?(exportExisting?"Already on SD - verified":"Download complete"):"Download failed");}
                else if(!targets[targetCursor].allowed){pickingTarget=true;status="Game metadata unavailable; initialize game or export to SD.";}
                else{restoreTarget=targets[targetCursor];notify("Downloading save...");if(prepareForTarget(source,restoreTarget.row)){confirmRestore=true;status="Cloud archive verified for selected destination.";}else status="Import preparation failed; no save writes.";}
                busy.clear();
            }
        }else if(confirmUpload||confirmRestore){
            if(k&HidNpadButton_B){confirmUpload=confirmRestore=false;clearPending(true);status="Canceled.";}
            else if(cursor<items.size()&&(k&HidNpadButton_A)){
                auto&r=items[cursor];
                if(confirmUpload){confirmUpload=false;if(!gate()||!durableFlag(manualPath(r.row.key))){status="Could not durably queue upload; no transfer.";}else{notify("Uploading save...");bool ok=runBackup(r.row,true);busy.clear();status=ok?"Cloud backup verified.":"Upload interrupted; queued for retry.";notify(ok?"Upload complete":"Upload interrupted; queued");if(ok){retireQueued(r.row.key);invalidateSlot(r.row.key);refreshCatalog(false);}}}
                else if((padGetButtons(&pad)&(HidNpadButton_ZL|HidNpadButton_ZR))==(HidNpadButton_ZL|HidNpadButton_ZR)){
                    confirmRestore=false;notify("Restoring save...");FileArchive target;auto result=StreamRestoreResult::Rejected;if(sameKey(restoreTarget.row.key,pendingKey)&&gate()&&fenceRestore(restoreTarget.row.key)&&target.open(pendingFile))result=(restoreTarget.missing||emptySave(restoreTarget.row))?createAndRestore(restoreTarget.row,target,pendingInfo):restoreActual(restoreTarget.row,pendingWork,target,pendingInfo);target.close();busy.clear();bool ok=result==StreamRestoreResult::Restored||result==StreamRestoreResult::NoChange;
                    status=ok?"Save verified.":result==StreamRestoreResult::Uncertain?"Keep game closed; rollback retained.":result==StreamRestoreResult::RolledBack?"Restore failed; original rollback verified.":"Restore blocked before write.";
                    notify(ok?"Download complete":"Restore not completed");clearPending(result==StreamRestoreResult::NoChange);if(ok){invalidateSlot(restoreTarget.row.key);refreshCatalog(false);}
                }
            }
        }else if(drawerOpen){
            if(k&HidNpadButton_B){drawerOpen=false;}
            else if(k&(HidNpadButton_Up|HidNpadButton_Down)){drawerCursor=nxui::menuMove(drawerCursor,4,(k&HidNpadButton_Down)!=0);}
            else if(cursor<items.size()){
                size_t choice=drawerCursor;bool select=(k&HidNpadButton_A)!=0;
                if(k&HidNpadButton_R){choice=0;select=true;}
                else if(k&HidNpadButton_Y){choice=1;select=true;}
                else if(k&HidNpadButton_ZL){choice=2;select=true;}
                if(select)invokeSaveAction(static_cast<SaveCommand>(choice));
            }
        }else if(k&HidNpadButton_B){showSettings=!showSettings;}
        else if(k&HidNpadButton_L){if(drive.token.empty()){if(automaticLogin()){if(refreshCatalog()){status="Signed in.";resumeManualUpload();}else status="Cloud unavailable.";}else if(config()&&network()&&drive.begin()){linking=true;deadline=seconds()+drive.ttl;nextPoll=seconds()+drive.interval+1;status="Awaiting authorization.";}else status="Unable to link Google; check client and Wi-Fi.";busy.clear();}else {drainSelection();confirmSignOut=true;}}
        else if(k&HidNpadButton_Minus){drainSelection();bool was=workerRunning();status=toggleWorker()?(was?"Background stopped; auto-start disabled.":"Background service launched; exit to enable auto upload."):"Worker unavailable or launch failed.";}
        else if((k&HidNpadButton_ZR)&&!drive.token.empty()){drainSelection();confirmBoot=true;}
        else if(showSettings&&(k&HidNpadButton_Right)&&!drive.token.empty()){drainSelection();confirmOrganize=true;}
        else if(k&HidNpadButton_X){if(!drive.token.empty()){if(refreshCatalog()){status="Library refreshed.";resumeManualUpload();}else status="Library unavailable; no changes.";}}
        else if(!showSettings&&!items.empty()&&cursor<items.size()){
            if(k&(HidNpadButton_Up|HidNpadButton_Down)){
                cursor=nxui::menuMove(cursor,items.size(),(k&HidNpadButton_Down)!=0);status="Selected save.";
            }else if(k&HidNpadButton_A){openDrawer();}
            else if(k&HidNpadButton_R)invokeSaveAction(SaveCommand::Upload);
            else if(k&HidNpadButton_Y)invokeSaveAction(SaveCommand::Download);
            else if(k&HidNpadButton_ZL)invokeSaveAction(SaveCommand::Import);
        }
        bool updated=pumpSelection(),tick=now!=nowDraw;if(tick)nowDraw=now;
        if(k||updated||drawerAnimating()||(tick&&!(liveUiState()==drawnUi)))drawManager();else uiRunning=brls::Application::mainLoop();
    }
    logstep("Manager UI tree rebuilds="+std::to_string(uiRebuilds));
    drainSelection();clearPending(true);drive.logout();clear(drive.secret);if(online)curl_global_cleanup();if(nifm)nifmExit();if(sockets)socketExit();appLock.release();if(uiRunning){brls::Application::unblockInputs();brls::Application::quit();brls::Application::mainLoop();}return 0;
}

#else
} // namespace nx in headless build
#endif // NX_WORKER
