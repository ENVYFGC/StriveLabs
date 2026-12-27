#include "mod_projects.h"
#include <cassert>
#include <iostream>
using namespace mod_projects;
int main(int argc,char** argv) {
 assert(argc==2); root=argv[1];assert(!fs::exists(root));
 auto put=[](std::string s){return [s](const fs::path& path){std::ofstream f(path);f<<s;f.close();return bool(f);};};
 auto a=commit({0,"Project A","Player","1.0","A"},0,put("attack"));
 auto b=commit({0,"Project B","Test","2.0","B"},0,put("kick"));
 assert(list().size()==2 && a.meta.id!=b.meta.id);
 current=a.meta.id; auto slot=colors("legacy")/"KAO.txt"; put("amber")(slot);
 current=b.meta.id;assert(!fs::exists(colors("legacy")/"KAO.txt")); put("blue")(colors("legacy")/"KAO.txt");
 current=0;assert(colors("legacy")==fs::path("legacy")/"saved");
 Data d;
 try{commit(a.meta,1,[](auto path){std::ofstream(path)<<"bad";return false;});assert(false);}catch(const std::runtime_error&){}
 assert(read(a.meta.id,d) && d.revision==1);
 auto aa=commit(a.meta,1,put("punch"));
 assert(read(a.meta.id,d) && d.revision==2 && fingerprint(aa.file)!=fingerprint(a.file));
 try{commit(a.meta,1,put("stale"));assert(false);}catch(const std::runtime_error&){}
 try{commit({0,"Project A"},0,put("dupe"));assert(false);}catch(const std::runtime_error&){}
 for(int i=0;i<100;++i) {
  auto x=i%2?a:b; current=x.meta.id; assert(read(current,d) && d.meta.name==x.meta.name);
  std::string s;std::ifstream(colors("legacy")/"KAO.txt")>>s; assert(s==(i%2?"amber":"blue"));
 }
 put("truncated")(aa.file); assert(!read(a.meta.id,d));assert(read(b.meta.id,d));
 assert(!valid({0,"   "}) && !valid({0,"bad\nname"}));
 {
  using namespace project_pack;
  const std::wstring leaf=L"SL_KAO_1_r2_P.pak";
  assert(checkPakArgument(L"-SLCheckPak="+leaf)==leaf);
  assert(checkPakArgument(L"\"-SLCheckPak="+leaf+L"\"")==leaf);
  assert(checkPakArgument(L"-SLCheckPak=\""+leaf+L"\"")==leaf);
  for(auto arg:{L"-SLCheckPak=",L"-SLCheckPak=SL_../bad_P.pak",L"-SLCheckPak=SL_A\\bad_P.pak",L"-SLCheckPak=SL_A_P.pak.sig",L"other=SL_A_P.pak",L"\"-SLCheckPak=SL_A_P.pak"})
    assert(checkPakArgument(arg).empty());
  mod_projects::View last;
  last.exportId=1;last.exportFighter="SOL";last.exportBase=1;last.lastExport="test";
  assert(last.matchingExport(1,"SOL",1));
  assert(!last.matchingExport(1,"SOL",0) && !last.matchingExport(1,"KAO",1) && !last.matchingExport(2,"SOL",1));
  auto builds=root/"builds";
  assert(newestBuild(builds,21,"SOL",0).empty());
  auto make=[&](std::string stem){fs::create_directories(builds/stem);return builds/stem/(stem+"_P.pak");};
  for(auto n:{"SL_SOL_21_r2","SL_SOL_21_r10","SL_SOL_21_r11.writing","SL_SOL_Boss_21_r30","SL_SOL_22_r15","SL_KAO_21_r18"})put("demo")(make(n));
  assert(newestBuild(builds,21,"SOL",0)==make("SL_SOL_21_r10"));
  assert(newestBuild(builds,21,"SOL",1)==make("SL_SOL_Boss_21_r30"));
  assert(newestBuild(builds,21,"SOL",2).empty());
  make("SL_SOL_21_r20");
  try{newestBuild(builds,21,"SOL",0);assert(false);}catch(const std::runtime_error&){}
  Files example={{"RED/Content/one.uexp",{2}},{"RED/Content/two.uexp",{3}},{"RED/Content/three.uexp",{4}}};
  auto read=[](const std::wstring& w,bake::Bytes& data){
   assert(w.starts_with(L"../../../RED/Content/"));data={2};return !w.ends_with(L"three.uexp");
  };
  auto status=compareMounted(example,read);
  assert(!status.ok() && status.total==3 && status.matches==1 && status.missing==1 && status.first=="two.uexp");
  example.resize(1);assert(compareMounted(example,read).ok());
  example.push_back(example.front());
  try{compareMounted(example,read);assert(false);}catch(const std::runtime_error&){}
  try{compareMounted({{"RED/Content/../bad",{3}}},read);assert(false);}catch(const std::runtime_error&){}
  std::cout<<"Passed build selection, mounted data, missing files, conflicts and invalid paths.\n";
 }

 std::cout<<"Passed 100 alternating opens, color isolation, interrupted write, stale revision, duplicate, corrupt save and legacy fallback checks.\n";
}
