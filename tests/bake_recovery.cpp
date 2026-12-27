// Offline. Compile with bake_pkg.cpp, bake_core.cpp, zlib.lib and bcrypt.lib.
// The virtual mounts and original-cache backend are isolated test doubles.
// An optional local archived KAO_Color07_1161.pak exercises its actual top
// layer over synthetic lower files. No proprietary data is shipped here.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include "bake_pkg.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>

namespace fs=std::filesystem;
using std::string;
using bake::Bytes;
#define REQUIRE(x) do { if (!(x)) throw std::runtime_error("line "+std::to_string(__LINE__)+"  " #x); } while (0)
static fs::path g_dir;
static const string kAllColors="ColorAll";
static const string dir="/Game/Chara/KAO/Costume01/Material/Color07";
static const string source="../../../RED/Content/Paks/~mods/KAO_Color07_1161.pak";
static const string stock="../../../RED/Content/Paks/pakchunk0-WindowsNoEditor.pak";
static fs::path bakedDir(){return g_dir/"baked";}
static string narrow(const std::wstring& w){string s;for(auto c:w)s+=c<128?char(c):'?';return s;}
static std::wstring gameFile(const string& pkg,const char* ext){
  const auto key="../../../RED/Content/"+pkg.substr(6)+ext;
  return {key.begin(),key.end()};
}
static string copyPath(const string& folder,const string& path){
  const auto at=path.find("/Chara/"), end=path.rfind('/'), begin=path.rfind('/',end-1);
  const auto id=at==string::npos?"X":path.substr(at+7,path.find('/',at+7)-at-7);
  return folder+"/SL_baked/"+id+"_"+path.substr(begin+1);
}
struct BakeJob {
  bool project=false;
  std::set<std::pair<string,string>> baked_sources;
  std::set<string> recovered;
};
static std::set<string> g_baked_slots;
static std::vector<string> logbook;
#define COMBO_LOG(s) logbook.emplace_back(s)
#include "../src/core/recolor/bake_paths.inc"
namespace color_files {
  bool regular(const fs::path& p){return fs::is_regular_file(p);}
  bool read(const fs::path& p,Bytes& out){
    std::ifstream f(p,std::ios::binary);
    if(!f)return false;
    out.assign(std::istreambuf_iterator<char>(f),{});
    return true;
  }
  bool writeNew(const fs::path& p,const Bytes& b){
    if(fs::exists(p))return false;
    return std::ofstream(p,std::ios::binary).write(reinterpret_cast<const char*>(b.data()),b.size()).good();
  }
}
namespace pak_mount {
  using Files=std::map<std::wstring,Bytes>;
  struct Layer{string name;Files files;};
  std::vector<Layer> active;
  int gen=0;
  int pakCount(){return gen;}
  Layer* winner(const std::wstring& file,const std::vector<string>& skip={}){
    for(auto& layer:active)
      if(std::find(skip.begin(),skip.end(),layer.name)==skip.end() && layer.files.count(file))return &layer;
    return nullptr;
  }
  bool winningPak(const std::wstring& file,string& name,bool& mod){
    auto p=winner(file);if(!p)return false;
    name=p->name;mod=name!=stock;return true;
  }
  bool readFile(const std::wstring& file,Bytes& out){
    auto p=winner(file);if(!p)return false;
    out=p->files.at(file);return true;
  }
  bool listDir(const std::wstring& folder,std::vector<std::wstring>& names){
    std::set<std::wstring> files;
    for(const auto& p:active)for(const auto& [f,b]:p.files)
      if(f.starts_with(folder+L"/"))files.insert(f);
    names.assign(files.begin(),files.end());return !names.empty();
  }
  bool readBelowBake(const std::wstring& path,const std::vector<string>& skip,string& name,Bytes& a,Bytes& e){
    auto pa=winner(path+L".uasset",skip),pe=winner(path+L".uexp",skip);
    if(!pa || pa!=pe)return false;
    name=pa->name;
    a=pa->files.at(path+L".uasset");
    e=pe->files.at(path+L".uexp");
    return true;
  }
}
#include "../src/core/recolor/bake_originals.inc"

struct Pair {Bytes a,e;};
static Pair material(const string& texture,uint8_t marker) {
  Pair o;auto& a=o.a;auto& e=o.e;
  auto put=[](Bytes& b,auto value) {
    auto pos=b.size();
    auto from=reinterpret_cast<const uint8_t*>(&value);
    b.insert(b.end(),from,from+sizeof(value));return pos;
  };
  auto set=[](Bytes& b,size_t pos,auto value){REQUIRE(b.size()>=pos+sizeof(value));std::memcpy(b.data()+pos,&value,sizeof(value));};
  auto word=[&](int32_t n=0){return put(a,n);};
  const uint32_t tag=0x9E2A83C1;
  put(a,tag);word(-7);word();word();word();word();
  auto total=word();word();word();
  const std::vector<string> names={"None","MaterialInstanceConstant","MI","Texture2D","Package",texture,texture.substr(texture.rfind('/')+1)};
  word(static_cast<int>(names.size()));
  auto start=word();
  word();word();word(1);auto exp=word();word(3);auto imp=word();
  word();word();word();word();word();
  a.resize(a.size()+16);word();a.resize(a.size()+28);
  word();word();word();word();word();
  auto bulk=put(a,int64_t(0));
  word();word();word();word();
  auto here=[&](size_t ofs){set(a,ofs,int32_t(a.size()));};
  here(start);
  for(const auto& s:names){
    word(static_cast<int>(s.size()+1));a.insert(a.end(),s.begin(),s.end());a.push_back(0);
    put(a,bake::hashNonCase(s));put(a,bake::hashCase(s));
  }
  here(imp);
  word();word();word();word();word();word(1);word();
  word();word();word(4);word();word();word(5);word();
  word();word();word(3);word();word(-2);word(6);word();
  here(exp);
  auto obj=a.size();a.resize(obj+104);
  set(a,obj,int32_t(-1));set(a,obj+16,int32_t(2));
  set(a,obj+36,int64_t(a.size()));here(total);
  put(e,int64_t(0));put(e,int32_t(0));e.push_back(marker);
  set(a,obj+28,int64_t(e.size()));set(a,bulk,int64_t(a.size()+e.size()));
  put(e,tag);
  string why; REQUIRE(bake::verifyPackage(a,e,why));
  return o;
}
static pak_mount::Layer pack(const string& owner,const string& pkg,const Pair& pair){
  return {owner,{{gameFile(pkg,".uasset"),pair.a},{gameFile(pkg,".uexp"),pair.e}}};
}
static void reset(std::vector<pak_mount::Layer> layers){
  using namespace pak_mount;
  ++gen;active=std::move(layers);g_baked_slots.clear();
  g_dir=fs::current_path()/("bake-test-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64())+"-"+std::to_string(gen));
  REQUIRE(fs::create_directories(bakedDir()));
}
static void synthetic(){
  const string pkg=dir+"/MI_MAIN_Base",tex=dir+"/KAO_base",copy=copyPath(dir,tex);
  const auto plain=material(tex,1),old=material(copy,2),mod=material(tex,7);
  auto overlay=pack(source,pkg,old),base=pack(stock,pkg,plain),custom=pack("custom.pak",pkg,mod);
  BakeJob j;
  Bytes a,e;
  reset({overlay,custom,base});
  const auto one=gameFile(pkg,".uasset"),two=gameFile(dir+"/mi_main_base",".uasset");
  const auto slotFiles=original_files::slotPackages(dir,{one,two,gameFile(copy,".uasset"),gameFile(pkg,".uexp")});
  REQUIRE(slotFiles.size()==1 && slotFiles[0]==pkg);
  REQUIRE(original_files::importsCopy(old.a,dir));
  REQUIRE(!original_files::importsCopy(old.a,dir+"Other"));
  REQUIRE(!original_files::importsCopy(plain.a,dir));
  auto tooLong=plain.e;tooLong.insert(tooLong.begin(),0);
  REQUIRE(!original_files::readablePair(plain.a,tooLong));
  std::cout<<"PASS duplicate paths, foreign slot imports, stale extra bytes and generated subfolders\n";
  REQUIRE(gameOriginalPair(j,pkg,a,e));
  REQUIRE(a==mod.a && e==mod.e && j.recovered.count(pkg));
  REQUIRE(original_files::recoverTexture(copy)==tex);
  REQUIRE(original_files::recoverTexture(copy+"/Unknown").empty());
  std::cout<<"PASS confirmed standalone layer skipped, nearest independent mod preserved, manifest-free texture mapped\n";
  fs::path ca,ce;
  REQUIRE(originalCacheFile(pkg,".uasset",ca)&&originalCacheFile(pkg,".uexp",ce));
  REQUIRE(fs::exists(ca)&&fs::exists(ce));
  pak_mount::active.clear();
  REQUIRE(gameOriginalPair(j,pkg,a,e)&&a==mod.a&&e==mod.e);
  reset({overlay,base});j={};j.project=true;
  REQUIRE(gameOriginalPair(j,pkg,a,e)&&a==plain.a&&e==plain.e&&!fs::exists(bakedDir()/"orig"));
  REQUIRE(original_files::recoverTexture(copy)==tex&&!fs::exists(bakedDir()/"orig"));
  REQUIRE(originalCacheFile(pkg,".uasset",ca)&&originalCacheFile(pkg,".uexp",ce));
  REQUIRE(fs::create_directories(ca.parent_path()));
  REQUIRE(color_files::writeNew(ce,old.e));
  REQUIRE(gameOriginalPair(j,pkg,a,e)&&a==plain.a&&e==plain.e);
  REQUIRE(color_files::writeNew(ca,old.a));
  REQUIRE(gameOriginalPair(j,pkg,a,e)&&a==plain.a&&e==plain.e);
  REQUIRE(color_files::read(ca,a)&&a==old.a&&color_files::read(ce,e)&&e==old.e);
  std::cout<<"PASS clean cache, read-only project and inspect, interrupted pair, contaminated cache left intact\n";
  reset({overlay});j={};
  string err;
  REQUIRE(!gameOriginalPair(j,pkg,a,e,&err)&&!err.empty()&&a.empty()&&e.empty());
  REQUIRE(!fs::exists(bakedDir()/"orig"));
  auto split=base;split.files.erase(gameFile(pkg,".uexp"));
  reset({overlay,split,custom});
  REQUIRE(!gameOriginalPair(j,pkg,a,e)&&a.empty()&&e.empty());
  reset({split,overlay,base});
  REQUIRE(!gameOriginalPair(j,pkg,a,e)&&a.empty()&&e.empty());
  auto damaged=base;damaged.files.at(gameFile(pkg,".uexp")).pop_back();
  reset({overlay,damaged});REQUIRE(!gameOriginalPair(j,pkg,a,e));
  REQUIRE(!gameOriginalPair(j,"/Game/foo/../bar",a,e));
  REQUIRE(!fs::exists(bakedDir()/"orig"));
  std::cout<<"PASS missing, split, truncated and unsafe source paths fail closed\n";
  auto again=overlay;again.name="renamed.pak";
  reset({again,overlay,base});j={};
  REQUIRE(gameOriginalPair(j,pkg,a,e)&&a==plain.a&&e==plain.e);
  reset({custom,base});j={};
  REQUIRE(gameOriginalPair(j,pkg,a,e)&&a==mod.a&&e==mod.e&&j.recovered.empty());
  reset({custom,base});j={};
  const auto managed=bakedDir()/"KAO_Color07_1201.pak";
  std::ofstream(managed)<<"mock";std::ofstream(fs::path(managed).replace_extension(".sig"))<<"test";
  std::ofstream(fs::path(managed).replace_extension(".txt"))<<"# StriveLabs bake: KAO Color07\n";
  pak_mount::active.front().name=managed.generic_string();
  g_baked_slots.insert("KAO/Color07");
  REQUIRE(gameOriginalPair(j,pkg,a,e)&&a==plain.a&&e==plain.e);
  std::cout<<"PASS stacked bakes, ordinary mods and managed unmarked materials\n";
  const auto other=material("/Game/Chara/KAO/Costume02/Material/Color07/KAO_base",8);
  original_files::Copies matches;
  original_files::matchImports(dir,old.a,plain.a,matches);REQUIRE(matches.at(copy)==tex);
  original_files::matchImports(dir,old.a,other.a,matches);REQUIRE(matches.at(copy).empty());
  std::cout<<"PASS ambiguous copies rejected\n";
}
static void archived(const fs::path& file) {
  std::vector<bake::PakFile> files;
  string why;
  REQUIRE(bake::readPak(file.wstring(),files,why));
  REQUIRE(files.size()==46);
  pak_mount::Layer high{source,{}},low{stock,{}};
  std::map<string,Pair> pairs;
  int tagged=0;
  for(const auto& f:files) {
    if(!f.name.starts_with("RED/Content/") || f.name.find("/SL_baked/")!=string::npos)continue;
    auto key="/Game/"+f.name.substr(12);
    auto pkg=key.substr(0,key.rfind('.'));
    REQUIRE(pkg.starts_with(dir+"/"));
    auto ext=key.substr(key.rfind('.'));
    REQUIRE(ext==".uasset"||ext==".uexp");
    high.files.emplace(gameFile(pkg,ext.c_str()),f.data);
    auto& pair=pairs[pkg];(ext==".uasset"?pair.a:pair.e)=f.data;
    tagged+=ext==".uasset" && original_files::hasCopy(f.data);
  }
  REQUIRE(pairs.size()==17 && tagged==15);
  for(const auto& [pkg,pair] : pairs) {
    // Stand in for an underlying game package by using the known four plain
    // texture names from this archived example. The module under test never
    // receives the map, only the simulated lower layer.
    bake::Package p;REQUIRE(p.parse(pair.a,pair.e,why));
    for(auto& n:p.names)for(const string& name:{"KAO_base","KAO_Sss","KAOW_base","KAOW_Sss"}){
      if(n.s!=dir+"/SL_baked/KAO_Color07/"+name)continue;
      n.s=dir+"/"+name;n.h1=bake::hashNonCase(n.s);n.h2=bake::hashCase(n.s);
    }
    auto& a=low.files[gameFile(pkg,".uasset")];auto& e=low.files[gameFile(pkg,".uexp")];
    REQUIRE(p.build(a,e,why)&&bake::verifyPackage(a,e,why));
  }
  reset({high,low});
  std::vector<std::wstring> names;
  REQUIRE(pak_mount::listDir(gameFile(dir,""),names));
  BakeJob j;
  findBakeSources(j,dir,names);
  REQUIRE(j.baked_sources.count({dir,source})==1);
  std::vector<bake::PakFile> replay;
  for(const auto& [pkg,pair] : pairs) {
    Bytes a,e;string detail;
    if(!gameOriginalPair(j,pkg,a,e,&detail))throw std::runtime_error(detail);
    REQUIRE(a==low.files.at(gameFile(pkg,".uasset"))&&e==low.files.at(gameFile(pkg,".uexp")));
    REQUIRE(!original_files::hasCopy(a)&&!original_files::hasCopy(e));
    auto package="RED/Content/"+pkg.substr(6);
    replay.push_back({package+".uasset",a});replay.push_back({package+".uexp",e});
  }
  REQUIRE(j.recovered.size()==17);
  for(const string& name:{"KAO_base","KAO_Sss","KAOW_base","KAOW_Sss"}){
    auto generated=dir+"/SL_baked/KAO_Color07/"+name;
    REQUIRE(original_files::recoverTexture(generated)==dir+"/"+name);
  }
  REQUIRE(pak_mount::active.front().files==high.files);
  auto path=g_dir/"verification.pak";
  REQUIRE(bake::writePak(path.wstring(),replay,why));
  REQUIRE(bake::checkPak(path.wstring(),replay,why));
  std::cout<<"PASS archived KAO_Color07_1161: 46 entries, 14 MI_ materials + 1 M_ face tagged, 2 unmarked peers, 4 texture sources, synthetic lower pair selection and 34-file package round trip\n";
}
int main(int argc,char** argv) try {
  if(argc==1)synthetic();
  else if(argc==2)archived(argv[1]);
  else return 2;
  return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
