#include "environment_policy.hpp"
#include <cassert>
#include <cstring>
#include <iostream>
int main(){
    using namespace nx;
    constexpr auto ams=[](uint64_t a,uint64_t b,uint64_t c){return (a<<56)|(b<<48)|(c<<40)|0x1712000042ULL;};
    const auto fw=version24(23,0,0);
    assert(classifyEnvironment(fw,true,ams(1,12,3),true,0)==NandMode::Sys);
    assert(classifyEnvironment(fw,true,ams(1,12,3),true,1)==NandMode::Emu);
    assert(classifyEnvironment(version24(23,6,0),true,ams(1,12,3),true,2)==NandMode::Emu);
    assert(classifyEnvironment(version24(24,0,0),true,ams(2,0,0),true,0)==NandMode::Sys);
    assert(classifyEnvironment(version24(22,9,9),true,ams(1,12,3),true,1)==NandMode::Unsupported);
    assert(classifyEnvironment(fw,true,ams(1,12,2),true,0)==NandMode::Unsupported);
    assert(classifyEnvironment(fw,false,ams(1,12,3),true,0)==NandMode::Unsupported);
    assert(classifyEnvironment(fw,true,ams(1,12,3),false,0)==NandMode::Unsupported);
    assert(classifyEnvironment(fw,true,ams(1,12,3),true,3)==NandMode::Unsupported);
    assert(nandRoot(NandMode::Unsupported)==nullptr);
    assert(!std::strcmp(nandRoot(NandMode::Emu),managerRoot));
    assert(std::strcmp(nandRoot(NandMode::Sys),nandRoot(NandMode::Emu))!=0);
    std::cout<<"PASS firmware/Atmosphere minimum versions, stock and unknown NAND rejected, sysMMC/emuMMC state roots isolated\n";
}
