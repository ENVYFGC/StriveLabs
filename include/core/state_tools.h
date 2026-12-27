#pragma once
#include <string>
namespace box_editor::author {
inline bool nameOk(const std::string& name){
 return !name.empty() && name.size()<=31 && name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")==std::string::npos;
}
// The command following a sprite executes at its START. The extra sprite
// gives the jump its own boundary, after all requested frames have elapsed.
inline std::string grounded(const std::string& sprite,int frames){
 if(!nameOk(sprite) || sprite=="null" || sprite=="keep" || frames<1 || frames>999)return {};
 auto line="sprite: s32'"+sprite+"', ";
 return line+std::to_string(frames)+"\n"+line+"1\njumpToState: s32'CmnActStand'";
}
inline std::string link(const std::string& caller,const std::string& key) {
 const bool object=key.starts_with("obj:");
 const std::string name=object?key.substr(4):key;
 if(!nameOk(caller) || !nameOk(name) || caller==key)return {};
 return object?"createObject: s32'"+name+"', (PLAYER)":"jumpToState: s32'"+name+"'";
}
}
