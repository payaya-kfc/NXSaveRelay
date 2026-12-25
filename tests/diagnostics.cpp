#include "diagnostics.hpp"
#include <cassert>
#include <unistd.h>
#include <fstream>
#include <iostream>
#include <cstdlib>
int main(){
    char dir[]="/tmp/nxcloud-diag-XXXXXX";assert(mkdtemp(dir));
    const std::string flag=std::string(dir)+"/enabled", log=std::string(dir)+"/manager.log", worker=std::string(dir)+"/worker.log";
    auto emit=[&](const std::string&p){return nx::appendDiagnostic(flag.c_str(),p.c_str(),42,"test");};
    assert(!emit(log)&&!emit(worker)&&access(log.c_str(),F_OK)&&access(worker.c_str(),F_OK));
    {std::ofstream f(flag);f<<"NXFLAG1";}
    assert(emit(log)&&emit(worker));
    assert(!unlink(flag.c_str()));struct stat before{},after{};assert(!stat(log.c_str(),&before));assert(!emit(log)&&!emit(worker)&&!stat(log.c_str(),&after)&&before.st_size==after.st_size);
    {std::ofstream f(flag);f<<"NXFLAG1";}{std::ofstream f(log,std::ios::app);f<<std::string(262144,'x');}
    assert(!emit(log)&&emit(worker));assert(!unlink(log.c_str())&&!unlink(worker.c_str())&&!unlink(flag.c_str())&&!rmdir(dir));
    std::cout<<"PASS default OFF, shared opt-in, disable preserves prior log, bounded size\n";
}
