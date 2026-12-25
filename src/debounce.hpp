#pragma once
#include <cstdint>
namespace nx {
class SelectionDebounce{
    uint64_t generation=0,deadline=0;bool pending=false;
public:
    void cancel(){++generation;pending=false;}
    void select(uint64_t now){cancel();deadline=now+1000;pending=true;}
    uint64_t take(uint64_t now){if(!pending||now<deadline)return 0;pending=false;return generation;}
    bool current(uint64_t ticket)const{return ticket&&ticket==generation;}
};
}
