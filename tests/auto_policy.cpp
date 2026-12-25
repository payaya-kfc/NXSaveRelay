#include "auto_policy.hpp"
#include <cassert>
#include <iostream>
int main(){using namespace nx;CloseDetector d;
assert(!d.observe(ProcessState::Idle).pid);assert(!d.observe(ProcessState::Running,{1,7}).pid);
for(int i=0;i<20;i++)assert(!d.observe(ProcessState::Running,{1,7}).pid);
assert(!d.observe(ProcessState::Idle).pid);assert(!d.observe(ProcessState::Running,{1,7}).pid);assert(!d.observe(ProcessState::Idle).pid);auto p=d.observe(ProcessState::Idle);assert(p.pid==1&&p.title==7);assert(!d.observe(ProcessState::Idle).pid);
d.observe(ProcessState::Running,{2,8});d.observe(ProcessState::Unknown);assert(!d.observe(ProcessState::Idle).pid&&!d.observe(ProcessState::Idle).pid);
d.observe(ProcessState::Running,{3,8});d.observe(ProcessState::Running,{4,9});d.observe(ProcessState::Idle);assert(d.observe(ProcessState::Idle).title==9);
PublicationFence f;assert(f.advance());auto old=f.generation;assert(f.valid(old)&&f.advance()&&!f.valid(old));auto next=f.generation;assert(f.beginRestore()&&!f.valid(next));f.endRestore();assert(!f.valid(next)&&f.advance()&&f.valid(f.generation));f.generation=UINT64_MAX;assert(!f.advance()&&!f.beginRestore());
std::cout<<"PASS process remains active on HOME, two idle samples, no duplicate close, PM errors fail closed, stale generation and restore fencing\n";}
