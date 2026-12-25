#define NX_WORKER
#include "main.cpp"
#include "auto_policy.hpp"
extern "C" {
u32 __nx_applet_type=AppletType_None;
u32 __nx_fs_num_sessions=1;
SslServiceType __nx_ssl_service_type=SslServiceType_System;
static bool initialized=false,fsReady=false,sdReady=false,timeReady=false;
void __libnx_initheap(void){
    // BSD transfer memory must be created from a normal process heap,
    // not a static mutable NSO segment. Experimental 6 MiB heap, preserving the proven 8 MiB release.
    void*heap=nullptr;constexpr uint64_t size=6ULL*1024*1024;
    if(R_FAILED(svcSetHeapSize(&heap,size))||!heap)svcExitProcess();
    extern void*fake_heap_start,*fake_heap_end;
    fake_heap_start=heap;fake_heap_end=static_cast<unsigned char*>(heap)+size;
}
void __appInit(void){
    if(R_FAILED(smInitialize()))return;
    // At boot register SM first, then wait until normal system services settle.
    // Manual launches long after boot do not incur the wait.
    constexpr uint64_t bootWaitNs=40000000000ULL;
    uint64_t elapsed=armTicksToNs(armGetSystemTick());
    if(elapsed<bootWaitNs)svcSleepThread(bootWaitNs-elapsed);
    SetSysFirmwareVersion fw{};if(R_FAILED(setsysInitialize()))return;
    auto rc=setsysGetFirmwareVersion(&fw);setsysExit();if(R_FAILED(rc))return;
    hosversionSet(MAKEHOSVERSION(fw.major,fw.minor,fw.micro));
    if(!nx::initializeEnvironment())return;
    if(R_FAILED(fsInitialize()))return;
    fsReady=true;
    if(R_FAILED(fsdevMountSdmc()))return;
    sdReady=true;
    timeReady=R_SUCCEEDED(timeInitialize());initialized=true;
}
void __appExit(void){
    if(timeReady)timeExit();
    if(sdReady)fsdevUnmountAll();
    if(fsReady)fsExit();
    smExit();
}
}
namespace nx {
static void disconnectNetwork(){
    drive.logout();clear(drive.secret);expiry=0;
    if(online){curl_global_cleanup();online=false;}if(workerSsl){sslExit();workerSsl=false;}if(nifm){nifmExit();nifm=false;}if(sockets){socketExit();sockets=false;}
}
static ManagerPidFilter managerPid;
static ProcessState pollPM(GameProcess&proc){
    proc={};u64 pid=0,title=0;auto rc=pmdmntInitialize();if(R_FAILED(rc))return ProcessState::Unknown;
    rc=pmdmntGetApplicationProcessId(&pid);pmdmntExit();if(rc==MAKERESULT(15,1)){managerPid.idle();return ProcessState::Idle;}if(R_FAILED(rc)||!pid)return ProcessState::Unknown;
    // Keep suppressing an observed Manager PID after its lock is released,
    // until the application process actually changes or exits.
    if(managerPid.suppress(pid,readLockOwner(string(stateRoot())+"/operation.lock/owner"))){proc={pid,0};return ProcessState::Manager;}
    rc=pminfoInitialize();if(R_FAILED(rc))return ProcessState::Unknown;rc=pminfoGetProgramId(&title,pid);pminfoExit();
    if(R_FAILED(rc)||!title)return ProcessState::Unknown;
    proc={pid,title};return ProcessState::Running;
}
// Only ordinary account saves. The worker never mounts a save writable or creates
// an account save area. Resolve the profile fingerprint from the real UID.
static bool workerRows(uint64_t title,std::vector<SaveRow>&rows){
    rows.clear();if(!supportedEnvironment())return false;
    FsSaveDataInfoReader reader{};auto rc=fsOpenSaveDataInfoReader(&reader,FsSaveDataSpaceId_User);if(R_FAILED(rc))return false;
    bool ok=true;for(;;){FsSaveDataInfo data[16]{};s64 count=0;rc=fsSaveDataInfoReaderRead(&reader,data,16,&count);if(R_FAILED(rc)||count<0||count>16){ok=false;break;}if(!count)break;
        for(s64 i=0;i<count;i++){auto&f=data[i];if(f.application_id!=title||f.save_data_type!=FsSaveDataType_Account||f.save_data_space_id!=FsSaveDataSpaceId_User||f.save_data_rank!=FsSaveDataRank_Primary||f.save_data_index||f.system_save_data_id||!accountUidIsValid(&f.uid))continue;
            auto key=hexBytes(sha256("NXCloud account profile v1"+string(reinterpret_cast<char*>(&f.uid),sizeof f.uid)).substr(0,16));
            if(rows.size()>=16){ok=false;break;}rows.push_back({f,{title,key},"",""});}
        if(!ok)break;
    }
    fsSaveDataInfoReaderClose(&reader);if(!ok)rows.clear();return ok;
}
static bool convertEvents(){
    auto events=closeEvents();if(events.empty())return true;
    OperationLock lock;if(!lock.acquire(true))return true;
    for(auto&event:events){
        std::vector<SaveRow>rows;if(!workerRows(event.title,rows))return false;
        for(auto&r:rows)if(pathExists(prefPath(r.key))){
            uint64_t fence=0;if(!fenceEpoch(&r.key,fence))return false;
            if(fence>event.generation){logstep("Skipped pre-restore game-exit event");continue;}
            if(!durableFlag(queuePath(r.key)))return false;
            logstep("PASS queued explicitly enabled account save");
        }
        if(remove(event.path.c_str())||R_FAILED(fsdevCommitDevice("sdmc")))return false;
    }
    return true;
}
static bool processOne(){
    auto jobs=pendingJobs();if(jobs.empty()||!gate())return true;
    // Network readiness is checked before acquiring the UI/worker lock, so a
    // stuck service cannot prevent the manager from opening.
    if(!network()){disconnectNetwork();return false;}
    OperationLock lock;if(!lock.acquire(true)){disconnectNetwork();return true;}
    static size_t nextJob=0;auto key=jobs[nextJob++%jobs.size()];if(!pathExists(prefPath(key))&&!pathExists(manualPath(key))){disconnectNetwork();return retireQueued(key);}
    std::vector<SaveRow>rows;if(!workerRows(key.title,rows)){disconnectNetwork();return false;}auto row=std::find_if(rows.begin(),rows.end(),[&](auto&r){return sameKey(r.key,key);});
    if(row==rows.end()){logstep("Queued save missing; no upload");disconnectNetwork();return retireQueued(key);}
    if(!gate()||pathExists(SIGNED_OUT)){disconnectNetwork();return false;}
    if(!automaticLogin()){disconnectNetwork();logstep("Background login unavailable; queue retained");return false;}
    workerTransfer=false;workerPublished=false;memoryReport("Before transfer");bool ok=runBackup(*row);memoryReport("After transfer");disconnectNetwork();memoryReport("After disconnect");
    if(workerTransfer){bool delivered=ultraNotify(ok&&workerPublished?"Save uploaded and verified":"Upload interrupted; will retry");logstep(delivered?"Worker notification queued":"Worker notification unavailable");}
    if(ok){if(!retireQueued(key)){logstep("Queue retire failed; future retry deduplicates");return false;}logstep("PASS queued save completed");}
    else logstep("Backup not completed; durable job retained");
    return ok;
}
}
int main(){
    using namespace nx;
    if(!initialized||!timeReady||!pathExists(workerEnabled)||pathExists(SIGNED_OUT)||!ensureStateRoot())return 0;
    if(pathExists(workerReady)&&remove(workerReady))return 0;
    if(pathExists(workerBoot)){
        // Only auto-start after the real HOME process exists. No OLSC interception.
        bool home=false;
        for(int attempt=0;attempt<20&&pathExists(workerEnabled);attempt++){
            u64 pid=0;auto rc=pmdmntInitialize();if(R_SUCCEEDED(rc)){rc=pmdmntGetProcessId(&pid,0x0100000000001000ULL);pmdmntExit();}
            if(R_SUCCEEDED(rc)&&pid){home=true;break;}svcSleepThread(1000000000LL);
        }
        if(!home){logstep("Auto-start HOME readiness timeout, stopped safely");return 0;}
        logstep("Guarded auto-start HOME ready");
    }
    GameProcess initial;auto state=pollPM(initial);std::vector<SaveRow>preflight;
    if(state==nx::ProcessState::Unknown||!workerRows(0,preflight)){logstep("Worker preflight failed; no queue activity");return 0;}
    if(!durableFlag(workerReady))return 0;
    logstep(string("READY NXSaveRelay worker 0.19.3 heap6 post-boot; NAND=")+nandName(activeNand)+"; no OLSC, no live writes");logstep(timeReady?"Time service ready":"Time service unavailable");memoryReport("Idle");
    CloseDetector detector;GameProcess observed{};uint64_t observedEpoch=0;bool knownEpoch=false;if(state==nx::ProcessState::Running){detector.observe(state,initial);observed=initial;knownEpoch=fenceEpoch(nullptr,observedEpoch);}
    uint64_t retryAt=0;unsigned failures=0,idleSamples=0;bool intentRecorded=false;
    while(pathExists(workerEnabled)&&!pathExists(SIGNED_OUT)){
        GameProcess p;auto sample=pollPM(p);auto closed=detector.observe(sample,p);
        if(closed.pid&&knownEpoch&&observed.pid==closed.pid){logstep("Confirmed game exit title="+hex64(closed.title));if(!recordClose(closed.title,observedEpoch))logstep("Durable close event write failed");observed={};knownEpoch=false;intentRecorded=false;}
        if((sample==nx::ProcessState::Running||sample==nx::ProcessState::Manager)&&p.pid!=observed.pid){
            if(observed.pid&&knownEpoch){u64 oldTitle=0;auto rc=pminfoInitialize();if(R_SUCCEEDED(rc)){rc=pminfoGetProgramId(&oldTitle,observed.pid);pminfoExit();}if(rc==MAKERESULT(15,1)){logstep("Application switched; confirmed previous PID exited");recordClose(observed.title,observedEpoch);}}
            if(sample==nx::ProcessState::Running){observed=p;knownEpoch=fenceEpoch(nullptr,observedEpoch);intentRecorded=false;}
            else{observed={};knownEpoch=false;intentRecorded=false;}
        }else if(sample==nx::ProcessState::Unknown||sample==nx::ProcessState::Manager){observed={};knownEpoch=false;intentRecorded=false;}
        // Journal the opt-in game while it is alive, not just after a clean exit.
        if(sample==nx::ProcessState::Running&&knownEpoch&&!intentRecorded){bool enabled=hasAutoTitle(observed.title);intentRecorded=!enabled||recordClose(observed.title,observedEpoch);if(enabled&&intentRecorded)logstep("PASS durable game-session intent");}
        idleSamples=sample==nx::ProcessState::Idle?std::min(idleSamples+1,2u):0;
        uint64_t now=seconds();
        if(idleSamples>=2&&now>=retryAt){
            if(convertEvents()&&processOne()){failures=0;retryAt=now+5;}else{failures=std::min(failures+1,5u);retryAt=now+std::min(600u,15u<<failures);}
        }
        svcSleepThread(1000000000LL);
    }
    disconnectNetwork();remove(workerReady);logstep("Worker stopped cleanly");return 0;
}
