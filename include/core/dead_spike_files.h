#pragma once

#include "dead_spike.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <filesystem>

namespace dead_spike {
namespace fs = std::filesystem;
// The browser supplies a local filename. Only the open handle gets read.
// No nested paths from inside the file are ever followed.
inline bool local(const fs::path& path) {
  const auto& s=path.native();
  if (!path.is_absolute() || s.size()<4 || s[1]!=L':' || s.find(L':',2)!=s.npos ||
      s.find(L'\0')!=s.npos || s.find_first_of(L"<>|?*\"")!=s.npos) return false;
  const auto drive=GetDriveTypeW(path.root_path().c_str());
  return drive==DRIVE_FIXED || drive==DRIVE_REMOVABLE || drive==DRIVE_RAMDISK;
}
struct Handle {
  HANDLE file;
  explicit Handle(HANDLE h):file(h){}
  Handle(const Handle&)=delete;
  Handle& operator=(const Handle&)=delete;
  ~Handle(){ if(file!=INVALID_HANDLE_VALUE) CloseHandle(file); }
};
inline bool read(const fs::path& path,Profile& out) {
  if (!local(path) || _wcsicmp(path.extension().c_str(),L".slfx")!=0) return false;
  Handle h(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
  BY_HANDLE_FILE_INFORMATION info{};
  if (h.file==INVALID_HANDLE_VALUE || GetFileType(h.file)!=FILE_TYPE_DISK ||
      !GetFileInformationByHandle(h.file,&info) ||
      (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE)) ||
      info.nFileSizeHigh || !info.nFileSizeLow || info.nFileSizeLow>max_bytes) return false;
  std::string text(info.nFileSizeLow,'\0');
  DWORD bytes=0;
  return ReadFile(h.file,text.data(),info.nFileSizeLow,&bytes,nullptr) && bytes==info.nFileSizeLow && parse(text,out);
}
inline bool write(const fs::path& dir,const std::string& slot,const Colors& saved,std::string& name) {
  name.clear();
  std::string text;
  Profile verified;
  if (!local(dir) || !encode(slot,saved,text) || !parse(text,verified)) return false;
  if (!CreateDirectoryW(dir.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return false;
  const DWORD attrs=GetFileAttributesW(dir.c_str());
  if (attrs==INVALID_FILE_ATTRIBUTES || !(attrs&FILE_ATTRIBUTE_DIRECTORY) || (attrs&FILE_ATTRIBUTE_REPARSE_POINT)) return false;
  const std::string base="KAO_"+slot.substr(4)+"_DeadSpike";
  for (int n=1;n<=999;++n) {
    const auto candidate=base+(n==1?"":"_"+std::to_string(n))+".slfx";
    Handle h(CreateFileW((dir/candidate).c_str(),GENERIC_WRITE|DELETE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
    if (h.file==INVALID_HANDLE_VALUE) {
      if (GetLastError()==ERROR_FILE_EXISTS) continue;
      return false;
    }
    DWORD bytes=0;
    if (!WriteFile(h.file,text.data(),static_cast<DWORD>(text.size()),&bytes,nullptr) || bytes!=text.size() || !FlushFileBuffers(h.file)) {
      FILE_DISPOSITION_INFO remove{TRUE};
      SetFileInformationByHandle(h.file,FileDispositionInfo,&remove,sizeof(remove));
      return false;
    }
    name=candidate;
    return true;
  }
  return false;
}
}
