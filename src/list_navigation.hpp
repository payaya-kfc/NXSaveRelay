#pragma once
#include <algorithm>
#include <cstddef>
namespace nxui {
inline constexpr std::size_t listCapacity=5;
inline std::size_t listStart(std::size_t cursor,std::size_t count){
    if(!count)return 0;
    cursor=std::min(cursor,count-1);
    return cursor>=listCapacity?cursor-listCapacity+1:0;
}
inline std::size_t menuMove(std::size_t cursor,std::size_t count,bool down){
    if(!count)return 0;
    cursor=std::min(cursor,count-1);
    return down?std::min(cursor+1,count-1):(cursor?cursor-1:0);
}
}
