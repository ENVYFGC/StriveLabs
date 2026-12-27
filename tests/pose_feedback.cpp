#include "box_editor.h"
#include "animation_workspace.h"
#include <cassert>
#include <fstream>
#include <iostream>
using namespace box_editor;
using namespace animation_workspace;
int main(int argc,char** argv){
 assert(argc==3);
 ops::Db db;db.ok=ops::readRon(argv[1],db);assert(db.ok);ops::nameOps(db);
 std::vector<short> sizes(10000);
 for(auto& [op,i]:db.instr)if(op>=0 && op<int(sizes.size()))sizes[op]=short(i.size);
 sizes[1330]=36;
 sizes[1372]=8;
 ops::Ctx c{sizes.data(),int(sizes.size()),&db};
 std::ifstream file(argv[2],std::ios::binary);assert(file);
 ops::Bytes b((std::istreambuf_iterator<char>(file)),{});assert(b.size()>60);
 auto count=ops::rd(b.data()+52);assert(count>0);
 std::map<std::string,ops::Bytes> units[2];std::vector<std::string> states,routines;
 size_t p=56+count*36;
 while(p<b.size()-4){
   int op=ops::rd(b.data()+p);
   if(op!=0 && op!=15){std::cerr<<"unexpected "<<op<<" at "<<p<<std::endl;return 3;}
   auto start=p;auto name=ops::cstr(b.data()+p+4,32);bool r=op==15;
   for(;;){
     assert(p+4<=b.size()-4);int id=ops::rd(b.data()+p);int n=ops::sizeOf(c,id);
     if(n<=0 || p+n>b.size()-4){std::cerr<<"cannot decode "<<name<<" op "<<id<<" pos "<<p<<std::endl;return 4;}
     p+=n;if(id==(r?16:1))break;
   }
   if(units[r].count(name)){std::cerr<<"duplicate "<<name<<std::endl;return 5;}
   units[r][name]={b.begin()+start,b.begin()+p};
   (r?routines:states).push_back(name);
 }
 assert(p==b.size()-4 && int(states.size())==count);
 for(int i=0;i<count;i++)assert(units[0].count(ops::cstr(b.data()+56+36*i,32)));
 auto read=[&](bool r,const std::string& name){return units[r].at(name);};
 std::string text;
 auto err=ops::commonText(c,states,routines,read,text);if(!err.empty())std::cerr<<err<<std::endl;
 assert(err.empty() && !text.empty());
 std::cout<<"CMNEF: "<<states.size()<<" states and "<<routines.size()<<" routines. "<<text.size()<<" bytes of text."<<std::endl;
 for(int k=0;k<2;k++)for(auto& [name,bytes]:units[k]){
   auto line=ops::textOf(c,bytes);
   assert(!line.empty() && text.find(line)!=std::string::npos);
 }
 auto fail=[&](bool r,const std::string& n){auto b=read(r,n);if(n==states.front())b.pop_back();return b;};
 assert(!ops::commonText(c,states,routines,fail,text).empty() && text.empty());
 assert(!ops::commonText(c,states,{},read,text).empty() && text.empty());
 std::cout<<"All exported units verified. Missing routines and truncation rejected."<<std::endl;
 po::Plan plan;plan.duration={2,3,1,6,2,5};plan.original.resize(6);plan.sprites={0,40,80,120,160,200};
 plan.before.resize(240);
 for(int j=0;j<6;j++){auto ptr=plan.before.data()+40*j;ptr[0]=2;ptr[4]='a';ptr[5]='0'+j;}
 for(int joint:{4,8,10,12})for(int axis=0;axis<3;axis++){
   Draft d;Pose set{};set[joint][axis]=-26;
   d.track.set(1,1<<joint,set);Track old=d.track;
   assert(extendRange(plan,d,2).empty());assert(extendRange(plan,d,4).empty());
   auto extended=d.track;
   assert(!extendRange(plan,d,5).empty() && d.track==extended);
   assert(!extendRange(plan,d,3).empty() && d.track==extended);
   auto a=plan;bool u,l;assert(compile(a,d.track,u,l).empty());
   std::vector<Pose> rows;assert(po::preview(a,rows).empty());
   assert(rows.size()==4 && std::all_of(rows.begin(),rows.end(),[&](auto row){return row==set;}));
   assert(a.duration==plan.duration && l==(joint>=8));
   d.undo();d.undo();assert(d.track==old);d.undo(true);d.undo(true);assert(d.track==extended);
   assert(extendRange(plan,d,0).empty() && d.track.keys.size()==5);
   plan.sharedStart=3;d.track=old;assert(!extendRange(plan,d,3).empty() && d.track==old);plan.sharedStart=0;
 }
 std::cout<<"Pose holds passed: all three axes, arm and leg, forward and back, reset, branch and undo."<<std::endl;
}
