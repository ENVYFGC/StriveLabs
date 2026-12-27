// Build with C++20 and -Iinclude/core. Optional arguments are paths to
// captured color text files. They are read and round-tripped in memory.
#include "dead_spike.h"
#ifdef _WIN32
#include "dead_spike_files.h"
#endif
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace ds=dead_spike;
void expect(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

int main(int argc,char** argv) try {
  const std::string slot="KAO/Color07", origin="SLFX/1\tDeadSpike\t"+slot;
  const std::string particle=ds::asset("kao_409_deadspike_atk",false);
  const std::string material=ds::asset("MI_kao_deadspike04",true);
  const ds::Colors allowed={{particle+"\t102",{1.f,.314159f,0.f}},
                            {material+"\t@EdgeColor",{.25f,.75f,1.f}},
                            {material+"\t@tex:base_tex",{.75f,1.f,0.f}}};
  auto saved=allowed;
  saved["/Game/Chara/KAO/Common/Effect/Particles/KAO_PTC01/MatInst/MI_else.MI_kao_deadspike04\t@EdgeColor"]={0,0,1};
  saved["/Game/Chara/CMN/Any.MI_kao_deadspike04\t@EdgeColor"]={0,0,1};
  saved[particle+"\t@EdgeColor"]={0,0,1};
  saved[material+"\t0"]={0,0,1};
  saved[material+"\t@unsupported"]={0,0,1};
  ds::Profile out;
  std::string file;
  expect(ds::count(saved)==allowed.size(),"allowlist");
  expect(ds::encode(slot,saved,file) && ds::parse(file,out),"encoding");
  expect(out.slot==slot && out.rows==allowed,"lossless round trip");
  expect(file.find("/Game")==std::string::npos,"no paths");
  std::string dos;
  for (char c:file) { if (c=='\n') dos+='\r'; dos+=c; }
  expect(ds::parse(dos,out) && out.rows==allowed,"Windows line endings");
  const std::string one=origin+"\t1\n", row="kao_409_deadspike_atk\t102\t1 0 1\n";
  for (const auto& bad:{
      std::string{}, file+"junk\n", file.substr(0,file.size()-1), origin+"\t0\n",origin+"\t2\n"+row,
      origin+"\t2\n"+row+row,one+row+row,one+"../../evil.exe\t0\t1 0 0\n",
      one+"MI_kao_deadspike04\t@tex:../../anything\t1 0 0\n",one+"kao_409_deadspike_atk\t20000\t1 0 1\n",
      one+"kao_409_deadspike_atk\t64\t1 0 1\n",one+"kao_409_deadspike_atk\t-1\t1 0 1\n",
      one+"kao_409_deadspike_atk\t00\t1 0 1\n",one+"kao_409_deadspike_atk\t1\t0.5 nan 1\n",
      one+"kao_409_deadspike_atk\t1\t0.5 inf 1\n",one+"kao_409_deadspike_atk\t1\t0.5 -1 1\n",
      one+"kao_409_deadspike_atk\t1\t0.5 1.1 1\n",one+"kao_409_deadspike_atk\t1\t0.5 1 1 1\n",
      one+"kao_409_deadspike_atk\t1\t0.5 1 1e99999\n",one+std::string(ds::max_bytes,'A'),
      std::string("SLFX/1\tDeadSpike\tSOL/Color07\t1\n")+row,origin+"\t257\n"+row}) {
    expect(!ds::parse(bad,out),"malformed file accepted");
    expect(out.slot==slot && out.rows==allowed,"partial read changed output");
  }
  expect(ds::sideFor("KAO","SOL",0)==0 && ds::sideFor("SOL","KAO",0)==1,"owner from P1");
  expect(ds::sideFor("KAO","SOL",1)==1 && ds::sideFor("SOL","KAO",1)==0,"owner from P2");
  expect(ds::sideFor("KAO","KAO",0)<0 && ds::sideFor("KAO","KAO",1)<0,"mirror refused");
  expect(ds::sideFor("","KAO",0)<0 && ds::sideFor("SOL","KYK",0)<0 && ds::sideFor("KAO","SOL",-1)<0,"ambiguity refused");
  ds::Context ctx{&saved,&out,slot,1,0};
  expect(ctx.allows(out),"owner");
  ctx.slot="KAO/Color01";
  expect(!ctx.allows(out),"wrong slot");
  ctx.slot=slot;
  ctx.pawn=nullptr;
  expect(!ctx.allows(out),"missing pawn");
  expect(!ds::encode("KAO/Color00",saved,file) && !ds::encode("KAO/Color7",saved,file) &&
         !ds::encode("KAO_C02/Color07",saved,file) && !ds::encode("SOL/Color07",saved,file),"invalid slot");
  expect(!ds::encode(slot,{},file),"no supported edits");
  auto invalid=allowed;
  invalid.begin()->second[0]=-1;
  expect(!ds::encode(slot,invalid,file),"invalid color");
  std::cout<<"Passed filtering, format, round-trip, malformed input, owner and mirror checks\n";
#ifdef _WIN32
  wchar_t path[1024]{};
  if (auto n=GetEnvironmentVariableW(L"SLFX_TEST_DIR",path,1024); n>0 && n<1024) {
    const ds::fs::path dir(path);
    expect(!ds::fs::exists(dir),"scratch directory must be new");
    std::string first,second;
    expect(ds::write(dir,slot,saved,first),"write");
    expect(ds::write(dir,slot,{{particle+"\t102",{1,0,1}}},second) && first!=second,"no replacement");
    expect(ds::read(dir/first,out) && out.rows==allowed && out.slot==slot,"first file preserved");
    expect(ds::read(dir/second,out) && out.rows.size()==1,"second file");
    expect(!ds::read(dir/"bad.exe",out) && !ds::local("relative.slfx") &&
           !ds::local(L"\\\\example\\local\\bad.slfx") && !ds::local(dir/"other:bad.slfx"),"file guard");
    std::ofstream(dir/"large.slfx")<<std::string(ds::max_bytes+1,'a');
    expect(!ds::read(dir/"large.slfx",out),"oversized file");
    std::cout<<"Passed local file import, numbered repeat export and no-overwrite checks\n";
  }
#endif
  for (int i=1;i<argc;++i) {
    std::ifstream in(argv[i]);
    expect(in.good(),"input file");
    std::string line;
    ds::Colors rows;
    while (std::getline(in,line)) {
      const auto tab=line.rfind('\t');
      if (tab==std::string::npos) continue;
      const auto id=line.substr(0,tab);
      if (id.find("_409")==std::string::npos && id.find("deadspike")==std::string::npos) continue;
      auto& rgb=rows[id];
      std::istringstream values(line.substr(tab+1));
      expect(bool(values>>rgb[0]>>rgb[1]>>rgb[2]),"RGB");
    }
    expect(ds::encode(slot,rows,file) && ds::parse(file,out) && out.rows==rows,"capture round-trip");
    std::cout<<"Read-only sample "<<i<<" passed "<<rows.size()<<" rows, "<<file.size()<<" bytes\n";
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr<<"error: "<<e.what()<<'\n';
  return 1;
}
