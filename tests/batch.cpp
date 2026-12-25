#include "batch_check.hpp"
#include <cassert>
#include <iostream>
int main(){using namespace nx;CloudVersion a{"ID",hex64(1),"2026-12-25","real-save-v2",123,string(64,'A')},b=a;
assert(initialComparison(true,a,true,SaveState::Synced,a)==SaveState::Waiting);
assert(initialComparison(true,a,false,SaveState::Synced,a)==SaveState::Synced);
assert(initialComparison(true,a,false,SaveState::Different,a)==SaveState::Different);
assert(initialComparison(true,a,false,SaveState::Unknown,a)==SaveState::Waiting);
assert(initialComparison(false,a,true,SaveState::Unknown,{})==SaveState::CloudOnly);
assert(initialComparison(true,{},true,SaveState::Unknown,{})==SaveState::LocalOnly);
b.sha256Checksum=string(64,'B');assert(initialComparison(true,b,false,SaveState::Synced,a)==SaveState::Waiting);
b=a;b.id="OTHER";assert(initialComparison(true,b,false,SaveState::Synced,a)==SaveState::Waiting);
assert(!actions(SaveState::EmptyLocal).upload&&actions(SaveState::EmptyLocal).download);assert(!actions(SaveState::Waiting).upload&&!actions(SaveState::Checking).download);
std::cout<<"PASS startup full batch, stable session cache, explicit refresh, changed cloud invalidation, pending actions disabled\n";}
