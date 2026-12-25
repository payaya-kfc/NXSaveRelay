#include "scratch_test.hpp"
#include <cassert>
#include <iostream>
namespace nx {string sha256(const string&s){StreamingHash h;assert(h.update(s.data(),s.size()));return h.finish();}}
int main(){using namespace nx;char temp[]="build/restore-test.XXXXXX";assert(mkdtemp(temp));ScratchReport r;auto dir=string(temp)+"/run";assert(exerciseScratch(dir,r)&&r.rejected&&r.rolledBack&&r.restored&&r.noOp&&r.commits==3);assert(rmdir(temp)==0);std::cout<<"PASS 8 MiB SD-like synthetic rollback/no-rollback rejection/partial write/recovery/commit/readback/no-op, scratch cleanup\n";}
