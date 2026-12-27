// Offline regression tests. Link this file with src/recordings/recordings.cpp,
// without training_slots.cpp or any game dependencies. Enable assertions.
#include "recordings.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <random>
#include <set>

namespace recordings {
MemorySlot fake_slots[kSlotCount+3]{};
bool have_slots=true;
MemorySlot* findSlots() { return have_slots ? fake_slots : nullptr; }
}
namespace recording_test {
using namespace recordings;
namespace fs=std::filesystem;
void mixtures() {
  using F=std::vector<uint16_t>;
  assert(parseText("W5",0).frames==F(5));
  assert(parseText("W4",0).frames.empty() && !parseText("W4",0).ok());
  assert(parseText("W4",0,Destination::Stream).frames.size()==4);
  assert(parseText("W2400",0).ok() && !parseText("W2401",0).ok());
  assert(parseText("W216000",1,Destination::Stream).ok());
  assert(!parseText("W216001",1,Destination::Stream).ok());
  assert(parseText("6+H W [K] W2 ]K[",1).frames==F({IF_Left|IF_H,0,IF_K,IF_K,IF_K,0}));
  assert(parseText("P+[K] W ]K[+S [6+P] ]6+P[",0).frames==F({IF_P|IF_K,IF_K,IF_S,IF_Right|IF_P,0}));
  assert(parseText("QCF+P *214+K DP+HS",0).frames==F({2,10,8|IF_P,2,6,4|IF_K,8,2,10|IF_H}));
  assert(parseText("QCF+P *214+K DP+HS",1).frames==F({2,6,4|IF_P,2,10,8|IF_K,4,2,6|IF_H}));
  assert(parseText("*421 *426 *624 *6246 *236236 *214214",0).frames.size()==31);
  assert(parseText("T Dash RC FD Respect",1).frames==F({IF_Respect,IF_Dash,IF_RC,IF_FD,IF_Respect}));
  assert(parseText("W0 [4] W 5 W K",0).frames==F({4,4,0,0,IF_K}));
  assert(parseText("sTartLOOP 2\nP W K\nENDLOOP\n",1).frames==F({16,0,32,16,0,32}));
  auto held=parseText("\xef\xbb\xbf# notes\r\n[6+K] \r\nStartMix # a\r\n OPTION 0\nS\noption\nW P\nEndMix\n]6+K[ W",1);
  assert(held.ok() && held.mix && held.frames==F({36,36,52,0,0}));
  auto header=parseText("configs\\gg.json\nselect W2\nstartmix\noption\n[6] W\nendmix\n]6[+P beep1",0);
  assert(header.mix && header.timing_cues && header.frames==F({0,0,0,0,8,8,8,16,0,0}));
  assert(parseText("W2\nstartmix\noption 0\nS\nendmix\nW3",1).frames==F(5));
  assert(parseText("W4\nstartmix\noption 4294967295\nP\noption 4294967295\nK\nendmix",0).ok());
  auto invalid=parseText("W5\nstartmix\noption 1\nP\noption 0\nbad\nendmix",1);
  assert(!invalid.ok() && invalid.error.starts_with(L"Line 6") && invalid.frames.empty());
  for (auto bad:{"","W-1","W4xxx","W400000000000","W8+P","W7\nstartmix","W6\nendmix","W5\nendloop",
     "W6\noption","startmix\noption -2\nP W7\nendmix","W6\nstartmix\noption\noption\nP\nendmix",
     "startmix\nP\nendmix","W5\nstartmix\noption\nW3", "W6\nstartmix\noption 1.5\nW9\nendmix",
     "W6\nstartmix\noption\nW9\nendmix now","W5\nloop 0\nP\nendloop","W5\nloop 1\nP","loop 99999999\nP\nendloop",
     "W8\nloop 2\nstartmix\noption\nK\nendloop\nendmix","P+ W9","[H W5","++ W5","[P[ W6","W6 ]P]",
     "startmix\noption\nW4\noption\nW8\nendmix","startmix\noption\nW6\noption 1\nW2401\nendmix",
     "W5\nloop 1000000000\nstartmix\noption 0\nP\nendmix\nendloop","startmix\noption 0\nP\nendmix"}) {
    const auto r=parseText(bad,1);
    if(r.ok())std::cerr<<"accepted invalid input "<<bad<<"\n";
    assert(!r.ok() && r.frames.empty() && !r.mix);
  }
  std::string deep="W5";for(int i=0;i<33;++i)deep="loop 1\n"+deep+"\nendloop";
  assert(!parseText(deep,0).ok());
  assert(!parseText(std::string(2097153,' '),1).ok());
  assert(!parseText("W5",2).ok());
  auto mix=parseText("W2\nloop 3\nstartmix\noption 60\nP\noption 40\nK W\noption 0\nD\nendmix\nendloop\nS",0);
  assert(mix.ok() && mix.mix && mix.shortest==6 && mix.longest==9);
  const auto initial=mix.frames;
  streamArm(std::move(mix.frames),std::move(mix.mix));
  assert(streamArmed() && !streamActive() && streamMix());
  assert(mixProgressText()=="Mix ready");
  assert(streamNext()==0 && streamPos()==0);
  int punches=0;
  std::set<int> paths;
  for (int i=0;i<10000;i++){
    if(i%2)assert(streamPlayMix());else streamOnRoundStart();
    assert(streamPos()==0 && streamActive() && streamLen()>=6 && streamLen()<=9);
    assert(mixProgressText()=="Mix playing");
    F got;
    while(streamPos()<streamLen())got.push_back(streamNext());
    if(i==0)assert(got==initial);
    assert(streamNext()==0 && !streamActive() && streamArmed());
    assert(mixProgressText()=="Mix finished");
    assert(!got[0] && !got[1] && got.back()==IF_S);
    size_t offset=2;
    int code=0;
    for (int j=0;j<3;j++) {
      auto action=got.at(offset++);
      code<<=1;
      if(action==IF_P){punches++;code|=1;}
      else assert(action==IF_K && got.at(offset++)==0);
    }
    assert(offset+1==got.size());
    paths.insert(code);
  }
  assert(paths.size()==8 && punches>17000 && punches<19000);
  streamPlayMix(); streamNext(); assert(streamPlayMix() && streamPos()==0);
  streamStop();
  assert(!streamArmed() && !streamActive() && !streamMix() && !streamPlayMix() && streamNext()==0);
  assert(mixProgressText().empty());
  streamArm(F{1,2,3,4,5});assert(!streamPlayMix());streamOnRoundStart();assert(streamNext()==1);
  streamOnRoundStart();assert(streamNext()==1);
  streamStart(F{2});assert(!streamArmed() && !streamMix() && streamNext()==2);streamStop();
  auto tree=parseText("W3\nstartmix\noption 1\nstartmix\noption\nH\noption\nS W\nendmix\noption\nD W2\nendmix\nT",1);
  assert(tree.ok() && tree.mix && tree.shortest==5 && tree.longest==7);
  streamArm(std::move(tree.frames),std::move(tree.mix));std::set<uint16_t> actions;
  for(int n=0;n<400;n++){streamOnRoundStart();for(int j=0;j<3;j++)assert(streamNext()==0);actions.insert(streamNext());}
  assert((actions==std::set<uint16_t>{IF_S,IF_H,IF_Dust}));streamStop();
  std::cout<<"Mix choices "<<punches<<"/30000 P, all 8 paths, nested choices, playback, errors, macros and limits OK."<<std::endl;
}
void textRoundTrip(const fs::path& dir) {
  std::mt19937 rnd(10203);
  std::wstring error;
  for(int side:{0,1}) {
    const std::array<uint16_t,9> dirs{0,1,2,4,8,5,6,9,10};
    std::vector<uint16_t> flags;
    for(size_t i=0;i<kMaxFrames;++i)flags.push_back((rnd()&0x8ff0)|dirs[rnd()%9]);
    const auto file=dir/(side?"P2.txt":"P1.txt");
    assert(writeFramesToFile(flags,file,side,error));
    assert(parseFile(file,side).frames==flags);
    assert(writeSlot(side,flags,side,kKeepCharaId,error));
    fake_slots[side].flags[0]|=IF_System;
    const auto saved=dir/(side?"S2.txt":"S1.txt");
    assert(exportSlot(side,saved,error));
    assert(parseFile(saved,side).frames==flags);
  }
  std::cout<<"TXT export and re-import, 2400 exact frames on both sides and system flags removed OK."<<std::endl;
}
void fillBank(int used) {
  std::memset(fake_slots,0x45,sizeof(fake_slots));
  for(int i=0;i<kSlotCount;i++) {
    auto& s=fake_slots[i];
    s.chara_id=uint8_t(18+i);s.direction=i%2;
    s.max_time=i>=used?kEmptyMaxTime:(i==4?2400:10*(i+1));
    s.start_time=i==4?300:i*2;
    if(i>=used)continue;
    for(int j=0;j<s.max_time+s.start_time;++j)
      s.flags[j]=static_cast<uint16_t>((i+1)*16+(j%2?IF_Right:IF_Left))|IF_System;
  }
}
void banks(const fs::path& dir) {
  std::wstring error;
  fs::path saved,ignored;
  SlotBank bank{},read{},original{},changed{};
  ProfileEdit edit;
  fillBank(0);assert(snapshotSlots(bank,error));
  assert(!saveProfile(dir,L"Blanks",bank,ignored,error));
  fillBank(3);assert(snapshotSlots(bank,error));
  for(auto name:{L" ",L"../bad",L"\\file",L".slrec",L"COM1",L"nul.ext",L"a:b",L"abc*",L"X\\oops",L"A.",L"   .hidden"})
    assert(!saveProfile(dir,name,bank,ignored,error));
  assert(saveProfile(dir,L"  Three.slrec   ",bank,saved,error) && saved.filename()=="Three.slrec");
  assert(!saveProfile(dir,L"Three",bank,ignored,error));
  assert(readProfile(saved,read,error));
  for(int i=0;i<3;++i){
    const auto& r=read[i];const auto& s=bank[i];
    assert(!r.chara_id && r.direction==s.direction && r.max_time==s.max_time && r.start_time==s.start_time);
    for(int j=0;j<static_cast<int>(kFlagBuffer);j++)
      assert(r.flags[j]==(j<s.start_time+s.max_time ? (s.flags[j]&IF_Any):0));
  }
  assert(read[3].max_time==kEmptyMaxTime && read[4].max_time==kEmptyMaxTime);
  fillBank(5);assert(snapshotSlots(original,error));
  for(int i=0;i<5;i++) {
    fake_slots[i].chara_id=uint8_t(i+31);fake_slots[i]._pad[1]=uint8_t(i+5);
    fake_slots[i].flags[0]=IF_Dash;
  }
  assert(snapshotSlots(original,error));
  assert(edit.commit(original,read,false,error) && edit.canUndo());
  assert(snapshotSlots(changed,error));
  for(int i=0;i<5;i++){
    assert(changed[i].chara_id==original[i].chara_id && !memcmp(changed[i]._pad,original[i]._pad,3));
    assert(changed[i].max_time==read[i].max_time);
    assert(!memcmp(changed[i].flags,read[i].flags,sizeof(read[i].flags)));
  }
  assert(edit.undo(error) && !edit.canUndo() && !memcmp(fake_slots,original.data(),sizeof(original)));
  assert(edit.commit(original,read,true,error) && edit.canUndo());
  assert(!memcmp(&fake_slots[3],&original[3],2*sizeof(MemorySlot)));
  fake_slots[2].flags[1]=IF_H;
  assert(!edit.canUndo() && !edit.undo(error) && fake_slots[2].flags[1]==IF_H);
  assert(!edit.commit(original,read,false,error) && fake_slots[2].flags[1]==IF_H);
  assert(snapshotSlots(changed,error));
  auto bad=read;bad[4].max_time=3000;
  assert(!edit.commit(changed,bad,false,error) && !memcmp(fake_slots,changed.data(),sizeof(changed)));
  assert(saveProfile(dir,L"Five",original,saved,error) && readProfile(saved,read,error));
  assert(read[4].max_time==2400 && read[4].start_time==300 && read[4].flags[2699]==(original[4].flags[2699]&IF_Any));
  assert(edit.commit(changed,read,false,error));
  for(int i=0;i<5;++i)assert(fake_slots[i].max_time==original[i].max_time && fake_slots[i].flags[0]==IF_Dash);
  have_slots=false;
  assert(!snapshotSlots(bank,error) && !edit.canUndo() && !edit.undo(error) && !edit.commit(changed,read,false,error));
  have_slots=true;
  assert(edit.undo(error));
  for(int i=5;i<8;i++)for(auto flag:fake_slots[i].flags)assert(flag==0x4545);
  std::string head="StriveLabs Recordings 1\nSlot 1 P1 5 0\n", tail="\nEnd\nSlot 2 empty\nSlot 3 empty\nSlot 4 empty\nSlot 5 empty\n";
  auto invalid=[&](const std::string& text){
    const auto f=dir/"bad.slrec";
    {std::ofstream file(f,std::ios::binary);file<<text;assert(file.good());}
    auto was=read;
    assert(!readProfile(f,read,error) && !memcmp(was.data(),read.data(),sizeof(read)));
    assert(!memcmp(fake_slots,changed.data(),sizeof(changed)));
  };
  for(auto run:{"0 1","5 4096","5 8192","5 16384","5 65536","1 -1","6 0","1 0","1x 0","4294967295 1","5 -8"})invalid(head+run+tail);
  invalid(head+"5 0\nEnd\nSlot 2 empty\nSlot 3 empty\nSlot 4 empty\nSlot 4 empty");
  invalid("StriveLabs Recordings 1\nSlot 1 empty\nSlot 2 empty\nSlot 3 empty\nSlot 4 empty\nSlot 5 empty");
  invalid(head+"5 0"+tail+"garbage");invalid("");invalid("StriveLabs Recordings 2");invalid(std::string(262145,' '));
  invalid("StriveLabs Recordings 1\nSlot 1 P9 5 0\n5 0"+tail);
  invalid("StriveLabs Recordings 1\nSlot 1 P1 5 301\n306 0"+tail);
  invalid("StriveLabs Recordings 1\nSlot 1 P1 2401 0\n2401 0"+tail);
  invalid(head+"5 0\nEnd\nSlot 2 empty\nSlot 3 empty\nSlot 4 empty\nSlot 5 P2 50 0\n20 0\nEnd\n");
  std::cout<<"Profiles OK: sparse, five slots, 2700 words, keep or clear blanks, exact undo, stale changes, invalid files, no overwrite."<<std::endl;
}
void directSlots() {
  fillBank(5);
  std::wstring error;
  SlotBank bank{};
  assert(snapshotSlots(bank,error));
  assert(!mixFromSlots(bank,{},0).ok());
  assert(!mixFromSlots(bank,{0,1,0,0,0},0).ok());
  assert(!mixFromSlots(bank,{1,1,0,0,0},2).ok());
  // Identical play after side conversion and stripping system input.
  auto duplicate=bank;
  auto& second=duplicate[1];
  second=duplicate[0];second.direction=kDirLeft;
  for(int i=0;i<second.max_time;++i)second.flags[i]^=IF_Left|IF_Right|IF_System;
  assert(!mixFromSlots(duplicate,{1,1,0,0,0},0).ok());
  second.start_time=301;
  assert(!mixFromSlots(duplicate,{1,1,0,0,0},0).ok());
  const auto copy=bank;
  for(int side:{kDirRight,kDirLeft}) {
    // Both nonzero weights sum to more than a uint32_t can represent.
    auto parsed=mixFromSlots(bank,{0,UINT32_MAX,0,0,UINT32_MAX},side);
    assert(parsed.ok() && parsed.mix && parsed.shortest==20 && parsed.longest==2400);
    streamArm(std::move(parsed.frames),std::move(parsed.mix));
    // Re-recording a game slot cannot alter an already armed drill.
    fake_slots[1].flags[2]^=IF_Dust;
    bool sawShort=false,sawLong=false;
    for(int i=0;i<96;++i){
      if(i%2)assert(streamPlayMix());else streamOnRoundStart();
      assert(streamLen()==20 || streamLen()==2400);
      sawShort|=streamLen()==20;sawLong|=streamLen()==2400;
      const auto& src=copy[streamLen()==20?1:4];
      for(int j=0;j<src.max_time;++j){
        uint16_t word=src.flags[src.start_time+j]&IF_Any;
        if(side!=src.direction)word^=IF_Left|IF_Right;
        assert(streamNext()==word);
      }
      assert(streamNext()==0 && !streamActive());
    }
    assert(sawShort && sawLong);
    streamStop();
    assert(!std::memcmp(copy.data(),bank.data(),sizeof(bank)));
    fake_slots[1].flags[2]^=IF_Dust;
  }
  std::cout<<"Direct slots OK. Both sides, frozen recordings, 64-bit weights, skipped, duplicate and malformed slots."<<std::endl;
}
void weightedFiles(const fs::path& dir) {
  fillBank(5);
  SlotBank bank{},loaded{};
  MixWeights odds{},weights{4,3,1,1,1};
  std::wstring err;
  fs::path file,other;
  bool extra=false;
  assert(snapshotSlots(bank,err));
  bank[2].flags[2]=IF_Dash|IF_FD;
  bank[3].flags[8]=IF_RC|IF_Respect;
  bank[4].flags[300]=IF_Down|IF_P;
  assert(saveMix(dir,L"Weighted.txt",bank,weights,file,extra,err) && extra);
  assert(file.filename()=="Weighted.txt");
  assert(!saveMix(dir,L"Weighted",bank,weights,other,extra,err));
  for(int side:{0,1}){
    assert(readMixSlots(file,side,loaded,odds,err));
    assert(weights==odds);
    auto clip=parseFile(file,side);
    assert(clip.mix && clip.shortest==10 && clip.longest==2400);
    for(int i=0;i<5;i++){
      const auto& src=bank[i];const auto& dst=loaded[i];
      assert(src.direction==dst.direction && src.max_time==dst.max_time && dst.start_time==0);
      for(int j=0;j<dst.max_time;j++)assert(dst.flags[j]==(src.flags[src.start_time+j]&IF_Any));
    }
  }
  assert(!saveMix(dir,L"none",bank,MixWeights{},other,extra,err));
  auto conflict=bank;conflict[1].flags[4]=IF_Left|IF_Right;
  assert(!saveMix(dir,L"lossy",conflict,weights,other,extra,err) && !fs::exists(dir/"lossy.txt"));
  weights={1,0,0,0,9};
  assert(saveMix(dir,L"Sparse",bank,weights,file,extra,err) && !extra);
  assert(readMixSlots(file,1,loaded,odds,err) && odds==weights);
  assert(loaded[0].max_time==10 && loaded[4].max_time==2400 && loaded[1].max_time==kEmptyMaxTime);
  const auto manual=dir/"manual.txt";
  auto split=[&](const char* txt){
    {std::ofstream out(manual,std::ios::binary);out<<txt;assert(out.good());}
    return readMixSlots(manual,1,loaded,odds,err);
  };
  assert(split("W2\nstartmix\noption 9\n6+K\noption\n4+H W\nendmix\nW2\n"));
  assert(loaded[0].flags[2]==(IF_Left|IF_K) && loaded[1].flags[2]==(IF_Right|IF_H));
  assert(loaded[0].max_time==5 && loaded[1].max_time==6 && odds[0]==9 && odds[1]==1);
  auto stable=loaded;
  assert(!split("W5"));
  assert(!split("loop 2\nstartmix\noption 9\n6+K W5\noption\n4+H W5\nendmix\nendloop\n"));
  assert(!split("startmix\noption\nW5\noption\nW5\noption\nW5\noption\nW5\noption\nW5\noption\nW5\nendmix"));
  assert(!split("# StriveLabs mix 1\nstartmix\n# Slot 5 P1\noption 1\nW5\n# Slot 5 P1\noption 4\nW7\nendmix"));
  assert(!split("# StriveLabs mix 1\nstartmix\n# Slot 6 P2\noption\nW8\nendmix"));
  assert(!split("startmix\noption\nW5\noption\nstartmix\noption\nW5\nendmix\nendmix"));
  assert(!memcmp(stable.data(),loaded.data(),sizeof(loaded)));
  std::cout<<"Weighted TXT round-trip OK: five slots, selected 1 and 5, original sides, lead-in, 2400 frames, 0 weights and standard mix split."<<std::endl;
}
}
#ifndef SL_RECORDING_FIXTURE
int main(){
  auto root=std::filesystem::temp_directory_path()/("StriveLabs-recording-test-"+std::to_string(std::random_device{}()));
  if (!std::filesystem::create_directory(root))return 1;
  recording_test::mixtures();
  recording_test::textRoundTrip(root);
  recording_test::banks(root);
  recording_test::directSlots();
  recording_test::weightedFiles(root);
  for(auto name:{"Three.slrec","Five.slrec","bad.slrec","S1.txt","S2.txt","P1.txt","P2.txt","Weighted.txt","Sparse.txt","manual.txt"})
    std::filesystem::remove(root/name);
  std::filesystem::remove(root);
}
#endif
