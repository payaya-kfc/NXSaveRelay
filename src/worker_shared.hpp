#pragma once
#include <switch.h>
#include <sys/stat.h>
#include <dirent.h>
#include <cerrno>
#include "game_archive.hpp"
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
    if(pathExists(p))return true;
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
inline string queuePath(const GameKey&k){return string(stateRoot())+"/job-"+hex64(k.title)+"-"+k.profile+".pending";}
inline bool retireQueued(const GameKey&k){auto p=queuePath(k);return !pathExists(p)||(remove(p.c_str())==0&&R_SUCCEEDED(fsdevCommitDevice("sdmc")));}
inline bool validSlot(const GameKey&k){return k.title&&hexOnly(k.profile,32);}
inline bool parseJob(const string&name,GameKey&out){
    out={};if(name.size()!=4+16+1+32+8||name.rfind("job-",0)!=0||name[20]!='-'||name.substr(53)!=".pending")return false;
    string t=name.substr(4,16);if(!hexOnly(t,16))return false;
    out={strtoull(t.c_str(),nullptr,16),name.substr(21,32)};return validSlot(out);
}
inline std::vector<GameKey> pendingJobs(){
    std::vector<GameKey> jobs;DIR*d=opendir(stateRoot());if(!d)return jobs;
    while(auto*e=readdir(d)){GameKey k;if(parseJob(e->d_name,k))jobs.push_back(k);if(jobs.size()>=256)break;}closedir(d);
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
                if(parseJob(name,k)||parseEvent(name,event))paths.push_back(string(root)+"/"+name);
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
    FILE*f=fopen(path.c_str(),"rb");if(!f)return 0;
    unsigned long long pid=0;int n=fscanf(f,"%llu",&pid);fclose(f);
    return n==1?uint64_t(pid):0;
}
// Exclusive lock across app and worker; never remove a lock held by a live/unknown process.
// Stale recovery is only undertaken by the foreground, while the worker always fails closed.
class OperationLock {
    bool held=false;string folder,owner;
public:
    bool acquire(bool recover=false){
        if(held)return true;
        if(!supportedEnvironment())return false;
        folder=string(stateRoot())+"/operation.lock";owner=folder+"/owner";
        u64 pid=0;if(R_FAILED(svcGetProcessId(&pid,CUR_PROCESS_HANDLE))||!pid)return false;
        if(mkdir(folder.c_str(),0700)){
            if(!recover)return false;
            uint64_t old=readLockOwner(owner);if(!old||old==pid)return false;
            u64 program=0;auto rc=pminfoInitialize();if(R_FAILED(rc))return false;rc=pminfoGetProgramId(&program,old);pminfoExit();
            if(rc!=MAKERESULT(15,1)||remove(owner.c_str())||rmdir(folder.c_str())||mkdir(folder.c_str(),0700))return false;
        }
        FILE*f=fopen(owner.c_str(),"wb");if(!f){rmdir(folder.c_str());return false;}
        bool ok=fprintf(f,"%llu\n",(unsigned long long)pid)>0&&fflush(f)==0;if(fclose(f))ok=false;
        if(!ok){remove(owner.c_str());rmdir(folder.c_str());return false;}held=true;return true;
    }
    void release(){if(held){remove(owner.c_str());rmdir(folder.c_str());held=false;}}
    ~OperationLock(){release();}
    OperationLock()=default;OperationLock(const OperationLock&)=delete;
};
}
