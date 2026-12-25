#pragma once
#include <switch.h>
#include <sys/stat.h>
#include <dirent.h>
#include <cerrno>
#include "job_identity.hpp"
#include "environment.hpp"
namespace nx {
inline constexpr const char* workerEnabled="sdmc:/config/NXCloudManager/worker.enabled";
inline constexpr const char* workerReady="sdmc:/config/NXCloudManager/worker.ready";
inline constexpr const char* workerModule="sdmc:/atmosphere/contents/420000004E584357/exefs.nsp";
inline constexpr const char* workerBootDir="sdmc:/atmosphere/contents/420000004E584357/flags";
inline constexpr const char* workerBoot="sdmc:/atmosphere/contents/420000004E584357/flags/boot2.flag";
inline constexpr u64 workerTitle=0x420000004E584357ULL;
inline bool pathExists(const string&p){struct stat st{};return !stat(p.c_str(),&st);}
inline bool ensureStateRoot(){
    if(!supportedEnvironment())return false;
    auto directory=[](const char*path){struct stat st{};return (!mkdir(path,0700)||errno==EEXIST)&&!stat(path,&st)&&S_ISDIR(st.st_mode);};
    return directory(managerRoot)&&directory(stateRoot());
}
inline bool durableFlag(const string&p){
    if(pathExists(p))return R_SUCCEEDED(fsdevCommitDevice("sdmc"));
    FILE*f=fopen(p.c_str(),"wb");if(!f)return false;
    bool ok=fwrite("NXFLAG1",1,7,f)==7&&fflush(f)==0;
    if(fclose(f))ok=false;
    if(!ok)remove(p.c_str());
    return ok&&pathExists(p)&&R_SUCCEEDED(fsdevCommitDevice("sdmc"));
}
inline bool disableWorkerBoot(){
    if(!pathExists(workerBoot))return true;
    return remove(workerBoot)==0&&R_SUCCEEDED(fsdevCommitDevice("sdmc"));
}
inline bool stopWorkerRequested(){
    // Stop also disables autostart; this is exposed in the UI.
    if(!disableWorkerBoot())return false;
    return !pathExists(workerEnabled)||(remove(workerEnabled)==0&&R_SUCCEEDED(fsdevCommitDevice("sdmc")));
}
inline bool enableWorkerBoot(){
    if(!pathExists(workerModule)||!durableFlag(workerEnabled))return false;
    if(!pathExists(workerBootDir)&&mkdir(workerBootDir,0700))return false;
    if(durableFlag(workerBoot))return true;
    disableWorkerBoot();return false;
}
inline string prefPath(const GameKey&k){return string(stateRoot())+"/auto-"+hex64(k.title)+"-"+k.profile+".flag";}
inline string slotStem(const GameKey&k){return hex64(k.title)+"-"+k.profile;}
inline string queuePath(const GameKey&k){return string(stateRoot())+"/job-"+slotStem(k)+".pending";}
inline string manualPath(const GameKey&k){return string(stateRoot())+"/manual-"+slotStem(k)+".pending";}
inline string checkpointPath(const GameKey&k){return string(stateRoot())+"/upload-"+slotStem(k)+".json";}
inline string uploadSessionPath(const GameKey&k){return string(stateRoot())+"/upload-"+slotStem(k)+".session";}
inline bool eraseState(const string&p){return !pathExists(p)||remove(p.c_str())==0;}
inline bool clearCheckpoint(const GameKey&k){return eraseState(uploadSessionPath(k)+".tmp")&&eraseState(uploadSessionPath(k))&&eraseState(checkpointPath(k)+".tmp")&&eraseState(checkpointPath(k))&&R_SUCCEEDED(fsdevCommitDevice("sdmc"));}
inline bool retireQueued(const GameKey&k){return clearCheckpoint(k)&&eraseState(queuePath(k))&&eraseState(manualPath(k))&&R_SUCCEEDED(fsdevCommitDevice("sdmc"));}
inline std::vector<GameKey> pendingJobs(bool manualOnly=false){
    std::vector<GameKey> jobs;DIR*d=opendir(stateRoot());if(!d)return jobs;
    while(auto*e=readdir(d)){GameKey k;if((parseManual(e->d_name,k)||(!manualOnly&&parseJob(e->d_name,k)))&&std::none_of(jobs.begin(),jobs.end(),[&](const GameKey&x){return sameKey(x,k);}))jobs.push_back(k);if(jobs.size()>=256)break;}closedir(d);
    return jobs;
}
struct CloseEvent{uint64_t title=0,generation=0;string path;};
inline bool parseEvent(const string&name,CloseEvent&event){
    if(name.size()!=46||name.rfind("event-",0)!=0||name[22]!='-'||name.substr(39)!=".closed")return false;
    auto t=name.substr(6,16),g=name.substr(23,16);if(!hexOnly(t,16)||!hexOnly(g,16))return false;
    event={strtoull(t.c_str(),nullptr,16),strtoull(g.c_str(),nullptr,16),string(stateRoot())+"/"+name};return event.title!=0;
}
inline bool fenceEpoch(const GameKey*slot,uint64_t&epoch){
    epoch=0;DIR*d=opendir(stateRoot());if(!d)return false;
    unsigned count=0;bool ok=true;while(auto*e=readdir(d)){
        if(++count>8192){ok=false;break;}string n=e->d_name;
        if(n.size()!=77||n.rfind("fence-",0)!=0||n[22]!='-'||n[55]!='-'||n.substr(72)!=".flag")continue;
        auto t=n.substr(6,16),p=n.substr(23,32),g=n.substr(56,16);if(!hexOnly(t,16)||!hexOnly(p,32)||!hexOnly(g,16)){ok=false;break;}
        if(slot&&(hex64(slot->title)!=t||slot->profile!=p))continue;
        epoch=std::max(epoch,uint64_t(strtoull(g.c_str(),nullptr,16)));
    }closedir(d);return ok;
}
inline bool fenceRestore(const GameKey&k){
    uint64_t generation=0;if(!validSlot(k)||!fenceEpoch(nullptr,generation)||generation==UINT64_MAX)return false;
    string path=string(stateRoot())+"/fence-"+hex64(k.title)+"-"+k.profile+"-"+hex64(generation+1)+".flag";
    return durableFlag(path)&&retireQueued(k);
}
inline bool hasAutoTitle(uint64_t title){
    string prefix="auto-"+hex64(title)+"-";DIR*d=opendir(stateRoot());if(!d)return false;
    bool found=false;while(auto*e=readdir(d)){string n=e->d_name;if(n.rfind(prefix,0)==0&&n.size()==prefix.size()+32+5&&hexOnly(n.substr(prefix.size(),32),32)&&n.substr(n.size()-5)==".flag"){found=true;break;}}
    closedir(d);return found;
}
inline bool recordClose(uint64_t title,uint64_t generation){
    if(!pathExists(workerEnabled)||!hasAutoTitle(title))return true;
    return durableFlag(string(stateRoot())+"/event-"+hex64(title)+"-"+hex64(generation)+".closed");
}
inline std::vector<CloseEvent> closeEvents(){
    std::vector<CloseEvent>events;DIR*d=opendir(stateRoot());if(!d)return events;
    while(auto*e=readdir(d)){CloseEvent event;if(parseEvent(e->d_name,event))events.push_back(std::move(event));if(events.size()>=256)break;}
    closedir(d);return events;
}
inline bool clearAccountQueues(){
    for(auto mode:{NandMode::Emu,NandMode::Sys}){
        const char*root=nandRoot(mode);
        struct stat st{};if(stat(root,&st)){if(errno==ENOENT)continue;return false;}
        if(!S_ISDIR(st.st_mode))return false;
        // Re-scan in bounded batches; deleting while iterating FAT can skip entries.
        bool done=false;
        for(unsigned batch=0;batch<32&&!done;batch++){
            DIR*d=opendir(root);if(!d)return false;
            std::vector<string>paths;errno=0;
            while(auto*e=readdir(d)){GameKey k;CloseEvent event;string name=e->d_name;
                if(parseJob(name,k)||parseManual(name,k)||parseCheckpoint(name,k)||parseEvent(name,event))paths.push_back(string(root)+"/"+name);
                if(paths.size()==256)break;
            }
            bool ok=errno==0;closedir(d);if(!ok)return false;
            done=paths.empty();
            for(auto&p:paths)if(remove(p.c_str()))return false;
        }
        if(!done)return false;
    }
    return R_SUCCEEDED(fsdevCommitDevice("sdmc"));
}
inline bool workerRunning(){u64 p=0;auto rc=pmdmntInitialize();if(R_FAILED(rc))return false;rc=pmdmntGetProcessId(&p,workerTitle);pmdmntExit();return R_SUCCEEDED(rc)&&p!=0;}
inline uint64_t readLockOwner(const string&path){
    // Legacy owner file, or the new PID-specific marker in the prepared lock.
    FILE*f=fopen(path.c_str(),"rb");if(f){unsigned long long pid=0;int n=fscanf(f,"%llu",&pid);fclose(f);return n==1?uint64_t(pid):0;}
    string folder=path.substr(0,path.find_last_of('/'));DIR*d=opendir(folder.c_str());if(!d)return 0;
    uint64_t pid=0;while(auto*e=readdir(d)){string n=e->d_name;if(n.size()==22&&n.rfind("owner-",0)==0&&hexOnly(n.substr(6),16)){if(pid){pid=0;break;}pid=strtoull(n.c_str()+6,nullptr,16);}}closedir(d);return pid;
}
// Prepare and commit the PID-specific owner before claiming the shared
// directory. Retiring a stale PID cannot remove a different live PID's marker.
class OperationLock {
    bool held=false;string folder,owner;
    inline static bool processOwnsLock=false;
public:
    bool acquire(bool recover=false){
        if(held)return true;
        if(processOwnsLock||!supportedEnvironment())return false;
        folder=string(stateRoot())+"/operation.lock";
        u64 pid=0;if(R_FAILED(svcGetProcessId(&pid,CUR_PROCESS_HANDLE))||!pid)return false;
        string marker="owner-"+hex64(pid);owner=folder+"/"+marker;
        if(pathExists(folder)){
            if(!recover)return false;
            uint64_t old=readLockOwner(folder+"/owner");
            if(old){
                if(old!=pid){u64 program=0;auto rc=pminfoInitialize();if(R_FAILED(rc))return false;rc=pminfoGetProgramId(&program,old);pminfoExit();if(rc!=MAKERESULT(15,1))return false;}
                string stale=folder+"/owner-"+hex64(old);if(!pathExists(stale))stale=folder+"/owner";
                if(remove(stale.c_str()))return false;
            }
            // Empty legacy or interrupted-release directory only: rmdir refuses any live marker.
            if(rmdir(folder.c_str())&&errno!=ENOENT)return false;
        }
        string temp=folder+".prepare-"+hex64(pid),tempOwner=temp+"/"+marker;
        if(pathExists(temp)&&(!eraseState(tempOwner)||rmdir(temp.c_str())))return false;
        if(mkdir(temp.c_str(),0700))return false;
        FILE*f=fopen(tempOwner.c_str(),"wb");bool ok=false;
        if(f){ok=fprintf(f,"%llu\n",(unsigned long long)pid)>0&&fflush(f)==0;if(fclose(f))ok=false;}
        if(!ok||R_FAILED(fsdevCommitDevice("sdmc"))||rename(temp.c_str(),folder.c_str())){eraseState(tempOwner);rmdir(temp.c_str());return false;}
        held=true;processOwnsLock=true;return true;
    }
    void release(){if(held){remove(owner.c_str());rmdir(folder.c_str());held=false;processOwnsLock=false;}}
    ~OperationLock(){release();}
    OperationLock()=default;OperationLock(const OperationLock&)=delete;
};
}
