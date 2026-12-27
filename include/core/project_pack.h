#pragma once
#include "bake_core.h"
#include "script_pak.h"
#include <filesystem>
#include <algorithm>
#include <map>
#include <set>
#include <fstream>
#include <stdexcept>
namespace project_pack {
namespace fs=std::filesystem;
using Files=std::vector<bake::PakFile>;
inline std::string folded(std::string s) {
 for(auto& c:s)if(c>='A' && c<='Z')c+='a'-'A';
 return s;
}
inline bool stateName(const std::string& s) {
 return !s.empty() && s.size()<=31 && s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")==std::string::npos;
}
inline void fail(const std::string& why){throw std::runtime_error(why);}
inline void combine(Files& all,Files extra){
 std::map<std::string,size_t> names;
 for(size_t i=0;i<all.size();++i)names[folded(all[i].name)]=i;
 for(auto& item:extra) {
  auto key=folded(item.name);
  if(!key.starts_with("red/content/") || key.find("..")!=std::string::npos ||
     key.find_first_of("\\:\r\n\t")!=std::string::npos || key.find('\0')!=std::string::npos ||
     key.find("//")!=std::string::npos || item.data.empty())fail("Invalid or empty package entry.");
  auto [it,fresh]=names.emplace(key,all.size());
  if(fresh) all.push_back(std::move(item));
  else if(all[it->second].data!=item.data)fail("Two edits change the same file. Choose one version of "+item.name);
 }
}
// Compare against the mounted view. A pak on disk can lose to another
// package, and live Training overrides are not part of the mounted data.
// Steam may wrap a whole argument in quotes. Keep the filename a leaf.
inline std::wstring checkPakArgument(std::wstring arg){
 constexpr wchar_t flag[]=L"-SLCheckPak=";
 if(arg.size()>=2 && arg.front()==L'"' && arg.back()==L'"')arg=arg.substr(1,arg.size()-2);
 if(!arg.starts_with(flag))return {};
 auto file=arg.substr(std::size(flag)-1);
 if(file.size()>=2 && file.front()==L'"' && file.back()==L'"')file=file.substr(1,file.size()-2);
 if(!file.starts_with(L"SL_") || !file.ends_with(L"_P.pak") || file.size()>80 ||
    file.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_")!=file.size()-4)return {};
 return file;
}
inline std::string buildPrefix(int id,const std::string& chr,int boss){
 if(id<=0 || chr.size()!=3 || chr.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=std::string::npos ||
    boss<0 || boss>2 || (boss && chr!="SOL"))fail("Choose a project and a standard fighter.");
 return "SL_"+chr+(boss==2?"_EX":boss?"_Boss":"")+"_"+std::to_string(id)+"_r";
}
inline fs::path newestBuild(const fs::path& root,int id,const std::string& chr,int boss){
 auto prefix=buildPrefix(id,chr,boss);
 fs::path best;unsigned long long version=0;
 if(!fs::exists(root))return {};
 if(fs::is_symlink(root) || !fs::is_directory(root))fail("Check the project builds folder.");
 for(auto& entry:fs::directory_iterator(root)){
  auto name=entry.path().filename().string();
  if(!name.starts_with(prefix) || entry.is_symlink() || !entry.is_directory())continue;
  const auto num=name.substr(prefix.size());
  if(num.empty() || num.size()>10 || num[0]=='0' || num.find_first_not_of("0123456789")!=std::string::npos)continue;
  auto n=std::stoull(num);
  if(n>version && n<=2147483647ULL){version=n;best=entry.path()/(name+"_P.pak");}
 }
 if(!best.empty() && (fs::is_symlink(best) || !fs::is_regular_file(best)))fail("The newest build is missing its pak. Export again.");
 return best;
}
struct MountedReport {
 int total=0,matches=0,missing=0;
 std::string first;
 bool ok()const{return total>0 && total==matches;}
 std::string summary()const{
  std::string n=std::to_string(matches)+"/"+std::to_string(total);
  if(ok())return n+" files match what Strive loaded.";
  return n+" files match. "+std::to_string(missing)+" unreadable, "+
    std::to_string(total-matches-missing)+" different. First mismatch in "+
    first+". Check the installed version and other mods, then restart.";
 }
};
template<class Reader> MountedReport compareMounted(Files in,Reader read){
 if(in.empty())fail("The build contains no files.");
 Files validated;
 const size_t count=in.size();
 combine(validated,std::move(in));
 if(validated.size()!=count)fail("Duplicate entries in the build.");
 MountedReport report;
 for(const auto& f:validated){
  ++report.total;
  bake::Bytes data;
  if(!read(L"../../../"+std::wstring(f.name.begin(),f.name.end()),data))++report.missing;
  else if(data==f.data){++report.matches;continue;}
  if(report.first.empty())report.first=f.name.substr(f.name.rfind('/')+1);
 }
 return report;
}
template<class Reader> MountedReport checkMounted(const fs::path& file,Reader read){
 if(fs::is_symlink(file) || !fs::is_regular_file(file))fail("Cannot read the selected project build.");
 Files entries;std::string why;
 if(!bake::readPak(file.wstring(),entries,why))fail("Could not verify the exported pak. "+why);
 return compareMounted(std::move(entries),read);
}

inline std::string legId(const std::string& n) {
 auto pos=n.rfind("_legs_");
 if(pos==std::string::npos || !n.ends_with("_P.pak") || pos+12>=n.size() || n.size()>60 ||
    !stateName(n.substr(0,pos)))return {};
 const auto ver=n.substr(pos+6,n.size()-pos-12);
 if(ver.size()>3 || ver[0]=='0' || ver.find_first_not_of("0123456789")!=std::string::npos)return {};
 return n.substr(0,pos);
}
inline std::vector<std::string> choices(const fs::path& dir,const std::string& chr){
 std::vector<std::string> v;
 if(!fs::exists(dir))return v;
 if(fs::is_symlink(dir))fail("Invalid animation folder.");
 for(const auto& entry:fs::directory_iterator(dir)){
  auto n=entry.path().filename().string();
  if(!legId(n).empty() && folded(n).starts_with(folded(chr)) && !entry.is_symlink() && entry.is_regular_file())v.push_back(n);
 }
 std::sort(v.begin(),v.end(),[](const auto& a,const auto& b){
  if(legId(a)!=legId(b))return legId(a)<legId(b);
  return a.size()!=b.size()?a.size()>b.size():a>b;
 });
 return v;
}
inline void addEffects(std::vector<script_pak::Block>& blocks,const script_pak::Block& b) {
 for(const auto& other:blocks)if(other.kind==b.kind && other.name==b.name){
  if(other.code!=b.code)fail("Conflicting effect edits for "+b.name+".");
  return;
 }
 blocks.push_back(b);
}
inline void publish(const fs::path& dst,const std::string& stem,const Files& files,const std::vector<std::string>& log) {
 if(files.empty())fail("No changes to export for this fighter.");
 if(fs::exists(dst))fail("This revision has already been exported.");
 fs::create_directories(dst.parent_path());
 auto temp=dst;temp+=".writing";
 if(!fs::create_directory(temp))fail("This build already has an unfinished export.");
 auto pak=temp/(stem+"_P.pak");
 std::string err;
 if(!bake::writePak(pak.wstring(),files,err) || !bake::checkPak(pak.wstring(),files,err))
  fail("Could not verify the package. "+err);
 Files read;
 if(!bake::readPak(pak.wstring(),read,err) || read.size()!=files.size())fail("Readback failed. "+err);
 std::map<std::string,const bake::Bytes*> expected;
 for(auto& f:files)expected.emplace(f.name,&f.data);
 for(auto& f:read){
  auto it=expected.find(f.name);
  if(it==expected.end() || *it->second!=f.data) fail("Readback mismatch in "+f.name);
  expected.erase(it);
 }
 if(!expected.empty())fail("Package is missing an entry.");
 std::ofstream info(temp/"Contents.txt");
 info<<stem<<"_P.pak\n\n";
 for(auto& s:log)info<<s<<"\n";
 info<<"\nVerified "<<read.size()<<" files\n";
 for(auto& f:read)info<<f.name<<"  "<<f.data.size()<<"\n";
 info.close();
 if(!info)fail("Could not write the contents list.");
 fs::rename(temp,dst);
}
}
