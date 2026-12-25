#pragma once
#include "manager_catalog.hpp"
namespace manager_ui {
using std::string;
inline string state(nx::SaveState s){switch(s){case nx::SaveState::LocalOnly:return "Only on console";case nx::SaveState::CloudOnly:return "Cloud backup";case nx::SaveState::Different:return "Not synchronized";case nx::SaveState::Synced:return "Synchronized";case nx::SaveState::Waiting:return "Waiting to check";case nx::SaveState::Checking:return "Checking save...";case nx::SaveState::EmptyLocal:return "Empty local save";case nx::SaveState::ChecksumUnavailable:return "Checksum unavailable";default:return "Check status";}}
enum class SaveCommand { Upload, Download, Import, Auto };
inline bool available(SaveCommand cmd,nx::SaveState state,bool connected,bool local,bool cloud){
    const auto a=nx::actions(state);
    switch(cmd){
        case SaveCommand::Upload:return connected&&local&&a.upload;
        case SaveCommand::Download:return connected&&cloud&&a.download;
        case SaveCommand::Import:return connected&&cloud;
        case SaveCommand::Auto:return local;
    }
    return false;
}
// Only state that can change on an otherwise idle UI tick.
struct LiveUiState {
    string status,busy;bool toast=false,linking=false,boot=false;int worker=-1;
    bool operator==(const LiveUiState&b)const{
        return std::tie(status,busy,toast,linking,boot,worker)==std::tie(b.status,b.busy,b.toast,b.linking,b.boot,b.worker);
    }
};
}
