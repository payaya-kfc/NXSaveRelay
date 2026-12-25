#pragma once
#include <switch.h>
#include "fixed_path.hpp"
namespace nx {
static_assert(FS_MAX_PATH==fixedPathCapacity,"libnx FSP path ABI changed");
inline Result checkedOpenDir(FsFileSystem*fs,const std::string&path,u32 mode,FsDir*out){FixedPath p(path);return p.valid?fsFsOpenDirectory(fs,p.data(),mode,out):MAKERESULT(Module_Libnx,LibnxError_BadInput);}
inline Result checkedOpenFile(FsFileSystem*fs,const std::string&path,u32 mode,FsFile*out){FixedPath p(path);return p.valid?fsFsOpenFile(fs,p.data(),mode,out):MAKERESULT(Module_Libnx,LibnxError_BadInput);}
inline Result checkedCreate(FsFileSystem*fs,const std::string&path,s64 size){FixedPath p(path);return p.valid?fsFsCreateFile(fs,p.data(),size,0):MAKERESULT(Module_Libnx,LibnxError_BadInput);}
inline Result checkedEntryType(FsFileSystem*fs,const std::string&path,FsDirEntryType*out){FixedPath p(path);return p.valid?fsFsGetEntryType(fs,p.data(),out):MAKERESULT(Module_Libnx,LibnxError_BadInput);}
}
