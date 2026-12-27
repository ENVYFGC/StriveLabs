#pragma once
#include "bake_core.h"
#include <cstring>
#include <cstdint>
#include <string>

namespace sol_rules {
// Accept only the inspected SOL player script. The separate boss EF is identical
// in both modes. All offsets include the cooked 0x34-byte script header.
inline std::string adapt(bake::Bytes& bossUexp,int mode) {
  if (mode!=1 && mode!=2) return "Choose Sol Boss or Sol EX.";
  const auto& b=bossUexp;
  auto word=[&](size_t p) {
    uint32_t n;
    std::memcpy(&n,b.data()+p,4);
    return n;
  };
  auto named=[&](size_t p,uint32_t op,const char* s) {
    return word(p)==op && std::memcmp(b.data()+p+4,s,std::strlen(s)+1)==0;
  };
  auto ex=[&](size_t p) { return word(p)==4 && word(p+4)==2 && word(p+8)==384; };
  if (b.size()!=335880 || word(36)!=b.size()-56 || word(40)!=word(36) || word(52)!=225 ||
      word(b.size()-4)!=0x9E2A83C1u ||
      !named(8156,78,"RoundInit") || !ex(8192) || !named(8204,17,"Init_EX_Boss") ||
      word(8240)!=5 || !named(8248,17,"Init_Boss") ||
      !named(11156,78,"CPUEstimate") || !named(11192,17,"Boss_Estimate") ||
      !ex(11228) || !named(11240,17,"EX_Estimate") || word(11276)!=5 ||
      !named(30644,0,"Gviper"))
    return "Sol boss script differs from the verified version. Export stopped.";
  // GGSTRonRemake: opcode 4 if(AccessedValue), literal tag 0, variable tag 2.
  const uint32_t literal[2]={0,mode==2 ? 1u : 0u};
  for (size_t pos : {8192u,11228u})
    std::memcpy(bossUexp.data()+pos+4,literal,sizeof literal);
  return {};
}
}
