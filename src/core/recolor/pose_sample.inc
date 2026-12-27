// Use the same engine bone and camera functions as the color picker.
// Resolve visible components on the game thread, never retain a UObject.
bool pose_guide::measure(int side,const std::string& fighter,pose_guide::Sample& out) {
  using namespace recolor_test;
  using P=pose_guide::V;
  try {
    if(side<0 || side>1 || fighter.size()<3) return false;
    auto* eng=asw_engine::get();
    auto* scene=asw_scene::get();
    auto* e=eng?eng->players[side].entity:nullptr;
    if(!scene || !e) return false;
    SimpleFVector feet{e->get_pos_x()*asw_engine::COORD_SCALE/1000.f,0,e->get_pos_y()*asw_engine::COORD_SCALE/1000.f};
    auto right=feet,up=feet;
    right.x+=100.f; up.z+=100.f;
    scene->camera_transform(&feet,nullptr);
    scene->camera_transform(&right,nullptr);
    scene->camera_transform(&up,nullptr);
    out.feet={feet.x,feet.y,feet.z};
    out.forward=(P{right.x,right.y,right.z}-out.feet).unit()*(e->facing==direction::left?-1.f:1.f);
    out.up=(P{up.x,up.y,up.z}-out.feet).unit();
    out.units=1000.f/asw_engine::COORD_SCALE;
    out.boxScaleX=e->scale_x;out.boxScaleY=e->scale_y;out.boxAngle=e->angle_x;
    UObject* body=nullptr;
    UObject* pawn=nullptr;
    float best=1.e10f;
    const auto code=lowered(fighter.substr(0,3));
    const auto parts=fighterParts();
    const bool machine=code=="bed";
    UObject* legs=nullptr;
    for(auto* part:parts) {
      auto* mesh=shownComp(part);
      if(!mesh || !isVisible(mesh)) continue;
      const auto name=meshNameOf(part);
      // An alternate body is eligible only when it belongs to the same
      // actor as the fighter's own body. Ignore independent summons.
      const bool shadow=code=="zat" && name=="edy_body" &&
        std::any_of(parts.begin(),parts.end(),[&](auto* other){
          return other && other->GetOuterPrivate()==part->GetOuterPrivate() && meshNameOf(other)=="zat_body";
        });
      if(!shadow && (name.find(code)==std::string::npos || (!machine && name.find("body")==std::string::npos)))continue;
      auto* owner=part->GetOuterPrivate();
      const auto loc=actorVec(owner,STR("/Script/Engine.Actor:K2_GetActorLocation"));
      const float error=std::fabs(loc.x-feet.x)+std::fabs(loc.z-feet.z)+(drawnLately(mesh)?0.f:500.f)+(name==code+"_body"?0.f:1.f);
      if(error>=best) continue;
      float q[4],pos[3],scale[3];
      if(!boneWorld(mesh,machine?"G_Arms_chest":"G_chest",q,pos,scale)) continue;
      best=error;body=mesh;pawn=owner;out.shadowBody=shadow;
    }
    if(!body || !pawn) return false;
    if(machine)for(auto* part:parts){
      auto* mesh=shownComp(part);
      if(!mesh || part->GetOuterPrivate()!=pawn || !isVisible(mesh))continue;
      float q[4],pos[3],scale[3];
      if(boneWorld(mesh,"G_Legs_root",q,pos,scale)){legs=mesh;break;}
    }
    {
      float q[4],p[3],scale[3];
      if(boneWorld(body,machine?"G_arms_root":"G_body_root",q,p,scale)){
        out.rootOrigin={p[0],p[1],p[2]};out.hasRoot=out.rootOrigin.finite();
        for(int k=0;k<3;k++){
          if(!std::isfinite(scale[k]) || std::fabs(scale[k])<.0001f){out.hasRoot=false;break;}
          float v[3]={},w[3]={};v[k]=1.f/scale[k];rotateBy(q,v,w);
          out.rootAxes[k]={w[0],w[1],w[2]};
          if(!out.rootAxes[k].finite())out.hasRoot=false;
        }
      }
    }
    const char* names[]={"G_Head_Attach","G_chest","G_clavicle_L","G_clavicle_R","G_uparm_L","G_uparm_R",
                         "G_hand_L","G_hand_R","G_thigh_L","G_thigh_R","G_calf_L","G_calf_R","G_foot_L","G_foot_R",
                         "G_lowarm_L","G_lowarm_R","G_neck","G_fng_L_c1_","G_fng_R_c1_","G_toe_L","G_toe_R","G_pelvis"};
    static_assert(std::size(names)==pose_guide::points);
    for(int i=0;i<pose_guide::points;++i) {
      auto& j=out.joints[i];
      float q[4],pos[3],scale[3];
      auto* source=body;
      const char* bone=names[i];
      if(machine){
        if(i==0 || (i>=16 && i<=18))continue;
        if(i==1)bone="G_Arms_chest";
        if(i==4 || i==5)bone=i==4?"G_uparm_base_L":"G_uparm_base_R";
        if(i==21)bone="G_Legs_pelvis_low";
        if((i>=8 && i<=13) || i>=19)source=legs;
      }
      if(!source || !boneWorld(source,bone,q,pos,scale)) continue;
      j.p={pos[0],pos[1],pos[2]};
      j.ok=j.p.finite();
      j.reflected=(scale[0]<0)^(scale[1]<0)^(scale[2]<0);
      for(int k=0;k<3;++k) {
        int a=(k+1)%3;
        float v[3]={},w[3]={};
        v[a]=(scale[a]<0?-1.f:1.f)*(k==1?1.f:-1.f);
        rotateBy(q,v,w);
        j.axis[k]=P{w[0],w[1],w[2]}.unit();
        if(!j.axis[k].finite() || j.axis[k].length()<.9f || std::fabs(scale[a])<.0001f) j.ok=false;
      }
    }
    auto& a=out.joints;
    if(!a[1].ok || (machine ? !out.hasRoot || (!a[4].ok && !a[5].ok) : !a[0].ok || !a[16].ok)) return false;
    out.origin=a[1].p;
    out.scale=machine?1.f:(a[0].p-a[1].p).length()/32.f;
    if(!std::isfinite(out.scale) || out.scale<.001f || out.scale>500) return false;
    static UObject* gs=cdo(STR("/Script/Engine.Default__GameplayStatics"));
    static UFunction* get=fn(STR("/Script/Engine.GameplayStatics:GetPlayerController"));
    static UFunction* pr=fn(STR("/Script/Engine.GameplayStatics:ProjectWorldToScreen"));
    static UFunction* vp=fn(STR("/Script/Engine.PlayerController:GetViewportSize"));
    if(!gs || !get || !pr || !vp) return false;
    alignas(8) uint8_t buf[24]={};
    std::memcpy(buf,&pawn,sizeof(pawn));
    gs->ProcessEvent(get,buf);
    UObject* pc=nullptr;
    std::memcpy(&pc,buf+16,sizeof(pc));
    if(!pc) return false;
    alignas(8) int sz[4]={};
    pc->ProcessEvent(vp,sz);
    if(sz[0]<1 || sz[1]<1) return false;
    auto projectOne=[&](P v,P& pt) {
      alignas(8) uint8_t b[32]={};
      std::memcpy(b,&pc,sizeof(pc));
      std::memcpy(b+8,&v,12);
      gs->ProcessEvent(pr,b);
      if(!b[0x1D]) return false;
      std::memcpy(&pt.x,b+0x14,4);std::memcpy(&pt.y,b+0x18,4);
      pt.x/=float(sz[0]);pt.y/=float(sz[1]);
      return pt.finite();
    };
    if(!projectOne(out.origin,out.screen)) return false;
    float r=12.f*out.scale;
    const P dx[3]={{r,0,0},{0,r,0},{0,0,r}};
    for(int k=0;k<3;++k) {
      P plus,minus;
      if(!projectOne(out.origin+dx[k],plus) || !projectOne(out.origin-dx[k],minus)) return false;
      out.basis[k]=(plus-minus)*(.5f/r);
    }
    // The side-on fight view draws each fighter on the combat plane.
    // Keep joint depth for the rotations, but remove perspective parallax
    // when drawing the handles and aiming the stroke in this view.
    const P normal=out.forward.cross(out.up).unit();
    const P depth=out.basis[0]*normal.x+out.basis[1]*normal.y+out.basis[2]*normal.z;
    const P horiz=out.basis[0]*out.forward.x+out.basis[1]*out.forward.y+out.basis[2]*out.forward.z;
    const P vert=out.basis[0]*out.up.x+out.basis[1]*out.up.y+out.basis[2]*out.up.z;
    if(normal.length()>.99f && std::fabs(horiz.y)<.05f*std::fabs(horiz.x) &&
       std::fabs(vert.x)<.05f*std::fabs(vert.y) && depth.length()<.8f*horiz.length()) {
      P flat=out.origin-normal*(out.origin-out.feet).dot(normal),u,v,w;
      if(projectOne(flat,u) && projectOne(flat+out.forward*r,v) && projectOne(flat+out.up*r,w)) {
        out.screen=u;
        P dx=(v-u)*(1.f/r),dz=(w-u)*(1.f/r);
        out.basis[0]=dx*out.forward.x+dz*out.up.x;
        out.basis[1]=dx*out.forward.y+dz*out.up.y;
        out.basis[2]=dx*out.forward.z+dz*out.up.z;
      }
    }
    // Hide a control if its attachment is collapsed or wildly displaced.
    for(int i=17;i<19;++i) if(a[i].ok) {
      float distance=(a[i].p-a[i-11].p).length()/out.scale;
      if(distance<3 || distance>28) a[i].ok=false;
    }
    for(int i=8;i<=13;++i) if(a[i].ok && a[pose_guide::ends[i]].ok) {
      const auto dist=(a[i].p-a[pose_guide::ends[i]].p).length()/out.scale;
      if(dist<1 || dist>120) a[i].ok=false;
    }
    return true;
  } catch(...) {return false;}
}

#include "pose_follow.h"
// Only on an explicit Pose apply/align, on the game thread. No UObject is
// kept in the capture or passed to the drawing thread.
namespace box_editor::pose::follow {namespace {using namespace recolor_test;bool localMesh(UObject* tpl,ClipLayers* matched=nullptr);}}
bool box_editor::pose::follow::limbMesh(const std::string& fighter,const std::string& name,Bounds& out,bool localOnly) {
  using namespace recolor_test;
  try {
    std::vector<UObject*> all;
    allOf(STR("ParticleSystem"),all);
    const std::string want=lowered(name),who="/chara/"+lowered(fighter)+"/";
    for(auto* tpl:all) {
      if(!tpl || lowered(narrow(tpl->GetName()))!=want ||
         lowered(narrow(tpl->GetPathName())).find(who)==std::string::npos) continue;
      ClipLayers linked(want);
      if(localOnly || linked.good){
        const bool local=localMesh(tpl,&linked);
        if(localOnly && !local)continue;
      }
      if(linked.clip.substr(0,3)!=lowered(fighter))linked.good=false;
      auto* em=tpl->GetValuePtrByPropertyNameInChain<UArr>(STR("Emitters"));
      if(!em || !em->data || em->num<1 || em->num>6) continue;
      for(int e=0;e<em->num;++e) {
        if(!em->data[e]) continue;
        auto* lods=em->data[e]->GetValuePtrByPropertyNameInChain<UArr>(STR("LODLevels"));
        if(!lods || lods->num<1 || !lods->data || !lods->data[0]) continue;
        auto* lod=lods->data[0];
        auto* mods=lod->GetValuePtrByPropertyNameInChain<UArr>(STR("Modules"));
        if(!mods || !mods->data || mods->num>64) continue;
        std::string tag;
        for(int i=0;i<mods->num;++i) {
          auto* mod=mods->data[i];
          auto n=lowered(fxPattern(mod));
          if(n.ends_with("_hand") || n.ends_with("_fist") || n.ends_with("_glove")) tag="hand";
          if(n.ends_with("_hakama") || n.ends_with("_foot") || n.ends_with("_leg") || n.ends_with("_boot")) tag="leg";
          if(mod && mod->GetClassPrivate() && narrow(mod->GetClassPrivate()->GetName())=="REDParticleModuleMaterialByName") {
            auto* mat=mod->GetValuePtrByPropertyNameInChain<FName>(STR("MaterialName"));
            if(mat && lowered(narrow(mat->ToString())).ends_with("_base") && want.find("bake")!=std::string::npos) tag="body";
          }
        }
        const bool anonymous=tag.empty();
        if(anonymous && !linked.valid() && (!localOnly || (em->num!=1 && !want.ends_with("_slash01") && !want.ends_with("_slash02"))))continue;
        auto** td=lod->GetValuePtrByPropertyNameInChain<UObject*>(STR("TypeDataModule"));
        if(!td || !*td || !(*td)->GetClassPrivate() || narrow((*td)->GetClassPrivate()->GetName())!="ParticleModuleTypeDataMesh") continue;
        auto** mesh=(*td)->GetValuePtrByPropertyNameInChain<UObject*>(STR("Mesh"));
        if(!mesh || !*mesh) continue;
        if(linked.valid()){
          auto meshId=lowered(narrow((*mesh)->GetName()));
          if(linked.sweep && meshId!=linked.bakedName)continue;
          if(anonymous)tag="body";
        }else if(anonymous){
          // A single local mesh can be named after its clip without a
          // material selector. Never infer this from the particle alone.
          auto id=lowered(narrow((*mesh)->GetName()));
          if(id.size()<7 || id.substr(0,4)!=lowered(fighter)+"_" ||
             id.substr(4,3).find_first_not_of("0123456789")!=std::string::npos)continue;
          if(!((id.size()==7 && want==id+"_eff") ||
               ((id.ends_with("_bake") || id.ends_with("_slash")) &&
                want.size()==id.size()+2 && want.rfind(id,0)==0 &&
                want.find_first_not_of("0123456789",id.size())==std::string::npos)))continue;
          tag="body";
        }
        if(!linked.valid() && !anonymous && tag=="body" && lowered(narrow((*mesh)->GetName())).find("bake")==std::string::npos) continue;
        struct Box {float x,y,z,ex,ey,ez,r;};
        auto* b=(*mesh)->GetValuePtrByPropertyNameInChain<Box>(STR("ExtendedBounds"));
        if(!b || !std::isfinite(b->r) || b->r<=0) continue;
        out={{b->x,b->y,b->z},{b->ex,b->ey,b->ez},tag,linked.valid() && (linked.w1 || linked.strike)};
        return true;
      }
    }
  } catch(...) {}
  return false;
}


namespace box_editor::pose::follow {
namespace {
using namespace recolor_test;
struct alignas(16) FXTransform { float q[4]; V pos; float pad; V scale; float pad2; };
static_assert(sizeof(FXTransform)==48 && offsetof(FXTransform,pos)==16);
bool worldOf(UObject* obj,FXTransform& t) {
  static UFunction* get=fn(STR("/Script/Engine.SceneComponent:K2_GetComponentToWorld"));
  if(!get)return false;
  obj->ProcessEvent(get,&t);
  V v{t.q[0],t.q[1],t.q[2]};
  return t.pos.finite() && t.scale.finite() && std::fabs(v.dot(v)+t.q[3]*t.q[3]-1)<.005f;
}
bool worldTo(UObject* obj,const FXTransform& t) {
  static UFunction* put=fn(STR("/Script/Engine.SceneComponent:K2_SetWorldTransform"));
  if(!put)return false;
  alignas(16) uint8_t buf[512]{};
  std::memcpy(buf,&t,sizeof(t));
  obj->ProcessEvent(put,buf);
  return true;
}
bool sameFx(const FXTransform& a,const FXTransform& b) {
  float dot=0;
  for(int j=0;j<4;++j)dot+=a.q[j]*b.q[j];
  return (a.pos-b.pos).length()<.05f && (a.scale-b.scale).length()<.001f && std::fabs(dot)>.99999f;
}
struct HeldStreak {
  Kept live{},asset{};
  FXTransform base{},last{};
  int joint=-1;
  bool moved=false;
  int settle=0;
  bool current() const {
    if(!live.alive() || !asset.alive()) return false;
    auto** tp=live.obj->GetValuePtrByPropertyNameInChain<UObject*>(STR("Template"));
    return tp && *tp==asset.obj;
  }
} streak;
bool localMesh(UObject* tpl,ClipLayers* matched) {
  // Linked overlays (ink line, fill, outline) must move together. Never
  // pull unrelated world particles or camera sprites along with a limb.
  auto* em=tpl->GetValuePtrByPropertyNameInChain<UArr>(STR("Emitters"));
  if(!em || !em->data || em->num<1 || em->num>6)return false;
  LayerSet layers;
  ClipLayers linked(lowered(narrow(tpl->GetName())));
  bool normal=true;
  for(int i=0;i<em->num;++i) {
    if(!em->data[i])return false;
    auto* levels=em->data[i]->GetValuePtrByPropertyNameInChain<UArr>(STR("LODLevels"));
    if(!levels || levels->num!=1 || !levels->data || !levels->data[0])return false;
    auto* lod=levels->data[0];
    auto** req=lod->GetValuePtrByPropertyNameInChain<UObject*>(STR("RequiredModule"));
    auto** td=lod->GetValuePtrByPropertyNameInChain<UObject*>(STR("TypeDataModule"));
    if(!req || !*req || !td || !*td || !(*td)->GetClassPrivate() ||
       narrow((*td)->GetClassPrivate()->GetName())!="ParticleModuleTypeDataMesh")return false;
    auto* local=CastField<FBoolProperty>((*req)->GetPropertyByNameInChain(STR("bUseLocalSpace")));
    if(!local || !local->GetPropertyValueInContainer(*req))return false;
    if(em->num==1 && !matched)continue;
    auto** mesh=(*td)->GetValuePtrByPropertyNameInChain<UObject*>(STR("Mesh"));
    if(!mesh || !*mesh)return false;
    auto name=lowered(narrow((*mesh)->GetName()));
    linked.add(name);
    if(normal)normal=layers.add(name);
  }
  if(matched && linked.valid())*matched=linked;
  if(em->num==1)return true;
  if(linked.valid())return true;
  if(!normal || !layers.valid())return false;
  if(layers.slash || (layers.hasWind && layers.group.ends_with("_bake"))){
    auto id=lowered(narrow(tpl->GetName()));
    return id.size()==layers.group.size()+2 && id.rfind(layers.group,0)==0 &&
           id.find_first_not_of("0123456789",layers.group.size())==std::string::npos;
  }
  return true;
}
}
void releaseStreak() {
  FXTransform t{};
  if(streak.moved && streak.current() && worldOf(streak.live.obj,t) && sameFx(t,streak.last)) {
    worldTo(streak.live.obj,streak.base);
    COMBO_LOG(std::string("live smear: ")+(worldOf(streak.live.obj,t) && sameFx(t,streak.base)?"restored":"check restore"));
  }
  streak={};
}
// Try baked body layers without a material tag for live preview only.
// Reject weapon groups before looking for a nearby hand or leg.
bool heldBake(UObject* tpl,const std::string& name,Bounds& out) {
  auto* em=tpl->GetValuePtrByPropertyNameInChain<UArr>(STR("Emitters"));
  if(!em || !em->data || em->num<1 || em->num>6)return false;
  bool ok=false;
  for(int i=0;i<em->num;i++) {
    if(!em->data[i])return false;
    auto* levels=em->data[i]->GetValuePtrByPropertyNameInChain<UArr>(STR("LODLevels"));
    if(!levels || levels->num!=1 || !levels->data || !levels->data[0])return false;
    auto* lod=levels->data[0];
    auto* mods=lod->GetValuePtrByPropertyNameInChain<UArr>(STR("Modules"));
    if(!mods || mods->num<0 || mods->num>64 || (mods->num && !mods->data))return false;
    for(int j=0;j<mods->num;j++) {
      auto* mod=mods->data[j];
      if(!mod || !mod->GetClassPrivate())continue;
      auto tag=lowered(fxPattern(mod));
      if(narrow(mod->GetClassPrivate()->GetName())=="REDParticleModuleMaterialByName") {
        auto* mat=mod->GetValuePtrByPropertyNameInChain<FName>(STR("MaterialName"));
        if(mat)tag+=lowered(narrow(mat->ToString()));
      }
      if(tag.find("wep")!=std::string::npos || tag.find("weapon")!=std::string::npos)return false;
    }
    auto** td=lod->GetValuePtrByPropertyNameInChain<UObject*>(STR("TypeDataModule"));
    if(!td || !*td)return false;
    auto** mesh=(*td)->GetValuePtrByPropertyNameInChain<UObject*>(STR("Mesh"));
    if(!mesh || !*mesh)return false;
    auto id=lowered(narrow((*mesh)->GetName()));
    bool baked=id.find("bake")!=std::string::npos;
    if(!baked && (ok || name.find("bake")==std::string::npos))continue;
    struct Box {float x,y,z,ex,ey,ez,r;};
    auto* b=(*mesh)->GetValuePtrByPropertyNameInChain<Box>(STR("ExtendedBounds"));
    if(!b || !std::isfinite(b->r) || b->r<=0)return false;
    out={{b->x,b->y,b->z},{b->ex,b->ey,b->ez},"body"};
    ok=true;
  }
  return ok;
}

void bindStreak(const Sample& sample,const std::string& fighter,const std::vector<std::string>& names,int mode) {
  releaseStreak();
  std::vector<UObject*> all;
  allOf(STR("ParticleSystemComponent"),all);
  const auto path="/chara/"+lowered(fighter)+"/";
  std::set<std::string> wanted;
  for(auto& name:names)wanted.insert(lowered(name));
  std::string selected;
  HeldStreak found;
  for(auto* c:all) {
    if(!c || !c->GetObjectItem() || !c->GetClassPrivate())continue;
    auto** tp=c->GetValuePtrByPropertyNameInChain<UObject*>(STR("Template"));
    if(!tp || !*tp)continue;
    auto name=lowered(narrow((*tp)->GetName()));
    if(!wanted.count(name) ||
       lowered(narrow((*tp)->GetPathName())).find(path)==std::string::npos)continue;
    static UFunction* active=fn(STR("/Script/Engine.ActorComponent:IsActive"));
    alignas(8) unsigned char state[16]{};
    if(active)c->ProcessEvent(active,state);
    FXTransform t{};
    if(!worldOf(c,t))continue;
    float dist=(t.pos-sample.feet).length();
    bool local=localMesh(*tp);
    COMBO_LOG("live smear: "+name+" active "+std::to_string(state[0])+" visible "+std::to_string(isVisible(c))+
      " local "+std::to_string(local)+" drawn "+std::to_string(drawnLately(c))+" distance "+std::to_string(dist));
    if(!state[0] || !isVisible(c) || !local || !drawnLately(c) || !std::isfinite(dist) || dist>90.f*sample.scale)continue;
    Bounds b;
    if(!limbMesh(fighter,name,b) && !heldBake(*tp,name,b))continue;
    auto hit=match(sample,b,mode);
    COMBO_LOG("live smear: "+name+" "+b.tag+" joint "+std::to_string(hit.arm));
    if(hit.arm<0)continue;
    if(found.live.obj)return; // Ambiguous mirror or overlapping phases.
    selected=name;
    found={keep(c),keep(*tp),t,t,hit.arm,false};
  }
  if(found.live.obj)COMBO_LOG("live smear: selected "+selected);
  streak=found;
}
// Convert the change of orthonormal bone bases to a world-space rotation.
// Both bases can be mirrored. The product must be a proper rotation.
inline bool boneRotation(const Joint& before,const Joint& after,V& q,float& w) {
  if(!before.ok || !after.ok)return false;
  auto map=[&](V v){
    V r{};
    for(int k=0;k<3;++k) r=r+after.axis[k]*before.axis[k].dot(v);
    return r;
  };
  V x=map({1,0,0}),y=map({0,1,0}),z=map({0,0,1});
  if(!x.finite() || !y.finite() || !z.finite() || std::fabs(x.cross(y).dot(z)-1)>.01f)return false;
  const float trace=x.x+y.y+z.z;
  if(trace>0) {
    w=trace+1;q={y.z-z.y,z.x-x.z,x.y-y.x};
  } else if(x.x>=y.y && x.x>=z.z) {
    w=y.z-z.y;q={1+x.x-y.y-z.z,x.y+y.x,x.z+z.x};
  } else if(y.y>=z.z) {
    w=z.x-x.z;q={x.y+y.x,1+y.y-x.x-z.z,y.z+z.y};
  } else {
    w=x.y-y.x;q={x.z+z.x,y.z+z.y,1+z.z-x.x-y.y};
  }
  const float n=std::sqrt(q.dot(q)+w*w);
  if(!std::isfinite(n) || n<.001f)return false;
  q=q*(1.f/n);w/=n;
  return true;
}
inline V rotateVector(V r,V q,float w) {
  return r+(q.cross(r)*w+q.cross(q.cross(r)))*2.f;
}

bool moveStreak(const Sample& s,int side,const std::string& fighter,bool edited) {
  if(!streak.current())return false;
  // The animation is evaluated after the edit reaches the game thread.
  // Read the result over the next draws. Do no bone queries while idle.
  if(edited)streak.settle=4;
  else if(streak.settle==0)return streak.moved;
  else --streak.settle;
  FXTransform t{};
  if(!worldOf(streak.live.obj,t) || !sameFx(t,streak.last)) {streak={};return false;}
  Sample live;
  if(!pose_guide::measure(side,fighter,live) || (s.feet-live.feet).length()>1.f)return streak.moved;
  const int limb=streak.joint,tip=limb+(limb>=8?4:2);
  const int joint=limb>=8?limb+2:limb+10;
  if(!s.joints[tip].ok || !live.joints[tip].ok)return streak.moved;
  V q;float w;
  if(!boneRotation(s.joints[joint],live.joints[joint],q,w))return streak.moved;
  V from=s.joints[tip].p,to=live.joints[tip].p;
  if(limb<8) {
    V a,b;
    if(punchPlane(s,live,limb,q,w,a,b)) {from=a;to=b;}
  }
  const auto& src=streak.base;
  V orig{src.q[0],src.q[1],src.q[2]};
  V out=orig*w+q*src.q[3]+q.cross(orig);
  t=src;
  t.q[0]=out.x;t.q[1]=out.y;t.q[2]=out.z;t.q[3]=w*src.q[3]-q.dot(orig);
  t.pos=to+rotateVector(src.pos-from,q,w);
  if(sameFx(t,streak.last))return streak.moved;
  if(!t.pos.finite() || !worldTo(streak.live.obj,t)) {releaseStreak();return false;}
  FXTransform actual{};
  if(!worldOf(streak.live.obj,actual) || !sameFx(actual,t)) {
    worldTo(streak.live.obj,src);streak={};return false;
  }
  if(!streak.moved)COMBO_LOG("live smear: following");
  streak.last=actual;streak.moved=true;
  return true;
}
}
