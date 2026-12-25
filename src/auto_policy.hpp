#pragma once
#include <cstdint>
namespace nx {
// Unknown PM observations do not imply a close. HOME and suspend leave the
// application PID alive. Confirm two consecutive idle observations after
// the same running application before attempting a read-only capture.
struct GameProcess{uint64_t pid=0,title=0;};
enum class ProcessState{Unknown,Idle,Running};
class CloseDetector{
    GameProcess last{};unsigned idle=0;
public:
    GameProcess observe(ProcessState state,GameProcess p={}){
        if(state==ProcessState::Unknown||(state==ProcessState::Running&&(!p.pid||!p.title))){last={};idle=0;return {};}
        if(state==ProcessState::Running){last=p;idle=0;return {};}
        if(!last.pid)return {};
        if(++idle<2)return {};
        GameProcess closed=last;last={};idle=0;return closed;
    }
};
// Per exact title/profile operation fence. Persist each generation before
// capturing in the eventual worker. An explicit restore invalidates queued
// work; a result from an older generation cannot publish the current slot.
struct PublicationFence{
    uint64_t generation=0;bool restoring=false;
    bool advance(){if(generation==UINT64_MAX)return false;++generation;return true;}
    bool beginRestore(){if(restoring||!advance())return false;restoring=true;return true;}
    void endRestore(){restoring=false;}
    bool valid(uint64_t g)const{return g!=0&&generation==g&&!restoring;}
};
}
