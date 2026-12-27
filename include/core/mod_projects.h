#pragma once
#include <algorithm>
#include "project_pack.h"
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace mod_projects {
namespace fs=std::filesystem;
struct Meta {
  int id=0;
  std::string name,author,version,description;
};
struct Data {
  Meta meta;
  int revision=0;
  fs::path file;
};
inline std::string folder(int n) { return "project-"+std::to_string(n); }
inline fs::path root;
inline std::atomic<int> current{0};
inline fs::path home(int n) { return root/folder(n); }
inline fs::path colorsPath(int n) {return home(n)/"colors"/"saved";}
inline fs::path colors(const fs::path& legacy) {
  const int n=current.load();
  return n?home(n)/"colors"/"saved":legacy/"saved";
}
inline fs::path scripts(const fs::path& legacy) {
  const int n=current.load();
  return n?home(n)/"scripts":legacy;
}
inline bool safeText(const std::string& a) {
  return a.size()<=512 && std::none_of(a.begin(),a.end(),[](unsigned char c){return c<32 || c==127;});
}
inline bool valid(const Meta& a) {
  return a.name.find_first_not_of(' ')!=std::string::npos && safeText(a.name) && safeText(a.author) &&
         safeText(a.description) && safeText(a.version);
}
inline std::string fingerprint(const fs::path& path) {
  std::ifstream in(path,std::ios::binary);
  if(!in) return {};
  uint64_t h=14695981039346656037ull, count=0;
  char buf[8192];
  while(in) {
    in.read(buf,sizeof buf); count+=in.gcount();
    for(auto i=0;i<in.gcount();++i) {h^=static_cast<unsigned char>(buf[i]); h*=1099511628211ull;}
  }
  return in.eof() && !in.bad() && count?std::to_string(count)+"-"+std::to_string(h):std::string();
}
inline int number(const std::string& s,const std::string& prefix) {
  if(s.size()<=prefix.size() || s.size()>prefix.size()+8 || s.rfind(prefix,0)!=0) return 0;
  int n=0;
  for(size_t i=prefix.size();i<s.size();i++) {
    if(s[i]<'0' || s[i]>'9') return 0;
    n=n*10+s[i]-'0';
  }
  return n;
}
inline bool directory(const fs::path& p) {
  return fs::is_directory(p) && !fs::is_symlink(p) && fs::canonical(p).parent_path()==fs::canonical(p.parent_path());
}
inline bool read(int id,Data& r,bool check=true) {
  if(id<=0 || !directory(home(id))) return false;
  int last=0;
  for(const auto& x:fs::directory_iterator(home(id))) last=(std::max)(last,number(x.path().filename().string(),"save-"));
  if(!last) return false;
  auto path=home(id)/("save-"+std::to_string(last));
  if(!directory(path)) return false;
  auto file=path/"gameplay.txt";
  if(!fs::is_regular_file(file) || fs::is_symlink(file) || fs::is_symlink(path/"project.txt")) return false;
  std::ifstream in(path/"project.txt",std::ios::binary);
  Meta m; m.id=id;
  std::string tag,hash;
  if(!std::getline(in,tag) || tag!="StriveLabs 1" || !std::getline(in,m.name) || !std::getline(in,m.author) ||
     !std::getline(in,m.version) || !std::getline(in,m.description) || !std::getline(in,hash) || !valid(m) ||
     hash.empty() || (check && hash!=fingerprint(file))) return false;
  r={m,last,file}; return true;
}
inline std::vector<Meta> list() {
  std::vector<Meta> v;
  if(!fs::exists(root)) return v;
  for(const auto& x:fs::directory_iterator(root)) {
    int n=number(x.path().filename().string(),"project-");
    Data d;
    if(n && x.path().filename()==folder(n) && read(n,d,false)) v.push_back(d.meta);
  }
  std::sort(v.begin(),v.end(),[](const auto& a,const auto& b){return a.id>b.id;});
  return v;
}
// Every save uses a new directory. A partially written revision is never opened.
template<class Write> Data commit(Meta m,int expected,Write write) {
  if(!valid(m)) throw std::runtime_error("Enter a project name.");
  fs::create_directories(root);
  if(!directory(root)) throw std::runtime_error("Project folder is unavailable.");
  if(!m.id) {
    for(auto& x:list()) if(x.name==m.name) throw std::runtime_error("That project name is already used.");
    for(int n=1;n<=99999999;++n) if(!fs::exists(home(n)) && fs::create_directory(home(n))) { m.id=n; break; }
    if(!m.id) throw std::runtime_error("Cannot allocate a project folder.");
    fs::create_directories(home(m.id)/"colors"/"saved");
  } else {
    Data old;
    if(!read(m.id,old) || old.revision!=expected) throw std::runtime_error("Save changed on disk. Kept the current edits.");
  }
  const auto dir=home(m.id);
  const auto final=dir/("save-"+std::to_string(expected+1));
  fs::path staging;
  for(int i=0;i<1000;++i) {
    const auto t=dir/(".writing-"+std::to_string(i));
    if(fs::create_directory(t)) {staging=t;break;}
  }
  if(staging.empty() || !write(staging/"gameplay.txt")) throw std::runtime_error("Could not save gameplay. Previous save kept.");
  auto hash=fingerprint(staging/"gameplay.txt");
  if(hash.empty()) throw std::runtime_error("Could not verify gameplay.");
  std::ofstream info(staging/"project.txt",std::ios::binary);
  info<<"StriveLabs 1\n"<<m.name<<"\n"<<m.author<<"\n"<<m.version<<"\n"<<m.description<<"\n"<<hash<<"\n";
  info.close();
  if(!info || hash!=fingerprint(staging/"gameplay.txt")) throw std::runtime_error("Could not verify project.");
  fs::rename(staging,final);
  return {m,expected+1,final/"gameplay.txt"};
}
enum class Op { None, Refresh, New, Open, Save, Close, Build, Check };
struct Command { Op op=Op::None; Meta meta; int side=-1,boss=0; std::string fighter; std::vector<std::string> legs; };
struct View {
  Data active;
  std::vector<Meta> projects;
  std::string status,lastExport;
  int exportId=0,exportBase=0;
  std::string exportFighter;
  bool matchingExport(int project,const std::string& fighter,int base)const{
    return !lastExport.empty() && exportId==project && exportFighter==fighter && exportBase==base;
  }
  bool dirty=false,busy=false;
  int moves=0, lines=0, boxes=0, added=0, slots=0;
};
inline View ui;
inline Command pending;
inline std::mutex lock;
inline void send(Op op, Meta m={}) {
  std::lock_guard<std::mutex> guard(lock);
  if(!ui.busy) {pending={op,m};ui.busy=true;}
}
inline void checkBuild(Meta m,const std::string& chr,int boss){
  std::lock_guard<std::mutex> guard(lock);
  if(!ui.busy){pending={Op::Check,m,-1,boss,chr,{}};ui.busy=true;ui.status="Checking the mounted files...";}
}
inline void build(Meta m,int side,const std::string& chr,int boss,std::vector<std::string> legs) {
  std::lock_guard<std::mutex> guard(lock);
  if(!ui.busy){pending={Op::Build,m,side,boss,chr,std::move(legs)};ui.busy=true;ui.status="Building project...";ui.lastExport.clear();}
}
std::string collectColors(const std::string&,std::vector<bake::PakFile>&);
inline View view() { std::lock_guard<std::mutex> guard(lock); return ui; }
std::string prepareColors(bool switching);
void switchColors(int id);
}
