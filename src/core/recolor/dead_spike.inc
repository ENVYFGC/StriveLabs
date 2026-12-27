// Offline Training only. Ragna's Dead Spike directly references common
// particles. His per-color PTC table has no entry to redirect. Preview the
// matching settings in memory while one Ragna is present, outside every save
// map and the standalone pak writer.
struct SpikePreview {
  dead_spike::Context owner;
  dead_spike::Profile profile;
  Kept pawn,opponent;
  struct Distribution {
    Kept module;
    const TCHAR* prop;
    std::vector<float> before, applied;
  };
  struct Copy {
    Kept source;
    UObject* mid=nullptr;
    std::string picture;
    bool ready=false;
  };
  struct Override { Kept previous; UObject* applied=nullptr; };
  struct Component { Kept psc, tpl; std::map<int,Override> overrides; };
  std::map<UObject*,Component> dressed;
  std::map<std::string,Distribution> particles;
  std::map<UObject*,Copy> copies;
  std::map<UObject*,Kept> templates;
  std::set<std::string> prepared;
  unsigned ticks=0;
  bool active() const { return owner.fight!=nullptr; }
} g_spike;
std::string spike_message,spike_slot;
int spike_project=-1;

void spikeNotice(const std::string& slot,const std::string& message) {
  spike_slot=slot;
  spike_message=message;
  spike_project=mod_projects::current.load();
  g_view_dirty=true;
}
dead_spike::Context spikeContext(const Target* t,std::string& why) {
  if (g_outside || combo_trials::gameModeNow()!=8 || !g_fight || asw_engine::get()!=g_fight || !t ||
      !g_worn || g_worn_key!=keyOf(*t) || !t->pawn || !dead_spike::validSlot(slotOf(*t)) ||
      g_fx_for!=slotOf(*t) || g_cap_slot!=g_fx_for || g_cap_unread.count(g_cap_slot)) {
    why="Wait for this Ragna color to load in Training.";
    return {};
  }
  const auto player=combo_trials::charaCode(combo_trials::playerChara());
  const auto opponent=combo_trials::charaCode(combo_trials::opponentChara());
  const int side=dead_spike::sideFor(player,opponent,combo_trials::localSide());
  if (side<0 || g_pawns.size()!=2 || !g_pawns[0] || !g_pawns[1] || g_pawns[0]==g_pawns[1] ||
      std::find(g_pawns.begin(),g_pawns.end(),t->pawn)==g_pawns.end()) {
    why="Use Ragna against a different fighter. A mirror shares the particle colors.";
    return {};
  }
  const auto other=g_pawns[0]==t->pawn?g_pawns[1]:g_pawns[0];
  const auto& expected=player=="KAO"?opponent:player;
  bool body=false,otherFound=false;
  for (const Target& part:g_targets) {
    if (part.pawn==other && codeOf(part.chr)==expected && !part.mids.empty() && !part.items.empty() &&
        Kept{part.mids.front(),part.items.front()}.alive()) otherFound=true;
    if (codeOf(part.chr)!="KAO") continue;
    if (part.pawn!=t->pawn || slotOf(part)!=g_cap_slot) {
      why="Two Ragna slots were found. Preview is off.";
      return {};
    }
    if (part.kind=="MAIN" && !part.mids.empty() && !part.items.empty() && Kept{part.mids.front(),part.items.front()}.alive()) body=true;
  }
  if (!otherFound || (g_spike.active() && g_spike.opponent.obj!=other)) {
    why="Wait for both fighters to load in Training.";
    return {};
  }
  if (!body || t->mids.empty() || t->items.empty() || !Kept{t->mids.front(),t->items.front()}.alive()) {
    why="Select Ragna's body and wait for the color to finish loading.";
    return {};
  }
  return {g_fight,t->pawn,g_cap_slot,side,mod_projects::current.load()};
}
bool spikeCopyOf(UObject* m) {
  if (g_spike.copies.empty()) return false;
  return std::any_of(g_spike.copies.begin(),g_spike.copies.end(),[m](const auto& kv){return kv.second.mid==m;});
}
// Keep the preview's overrides separate from the regular editor's. A pooled
// component that switches to a different move must drop our material at once.
void spikeUndress(const SpikePreview::Component& component) {
  if (!component.psc.alive()) return;
  auto* psc=component.psc.obj;
  auto** tp=psc->GetValuePtrByPropertyNameInChain<UObject*>(STR("Template"));
  const bool same=tp && *tp==component.tpl.obj && component.tpl.alive();
  for (const auto& [index,change]:component.overrides) {
    auto* em=psc->GetValuePtrByPropertyNameInChain<UArr>(STR("EmitterMaterials"));
    if (!em || !em->data || index<0 || index>=em->num || em->data[index]!=change.applied) continue;
    setEmitterMaterial(psc,index,same && change.previous.alive()?change.previous.obj:nullptr);
  }
}
void spikeDress(UObject* psc,UObject* tpl) {
  if (!g_spike.active() || g_spike.copies.empty()) return;
  auto old=g_spike.dressed.find(psc);
  if (old!=g_spike.dressed.end() && (old->second.tpl.obj!=tpl || !old->second.tpl.alive() || !old->second.psc.alive())) {
    spikeUndress(old->second);
    g_spike.dressed.erase(old);
  }
  auto owned=g_spike.templates.find(tpl);
  if (owned==g_spike.templates.end() || !owned->second.alive()) return;
  for (const auto& [index,mic]:emitterMats(tpl)) {
    auto m=g_spike.copies.find(mic);
    if (m==g_spike.copies.end() || !m->second.ready || !m->second.source.alive()) continue;
    auto* em=psc->GetValuePtrByPropertyNameInChain<UArr>(STR("EmitterMaterials"));
    if (!em || index<0 || em->num<0 || (em->num && !em->data)) continue;
    UObject* before=index<em->num?em->data[index]:nullptr;
    if (before==m->second.mid) continue;
    auto& component=g_spike.dressed[psc];
    component.psc=keep(psc);
    component.tpl=owned->second;
    component.overrides[index]={keep(before),m->second.mid};
    setEmitterMaterial(psc,index,m->second.mid);
  }
}
void stopSpike() {
  if (!g_spike.active()) return;
  // Restore only a distribution that still contains our exact last write.
  for (const auto& [id,change]:g_spike.particles) {
    if (!change.module.alive()) continue;
    auto* d=fxDist(change.module.obj,change.prop);
    if (d && distCount(d)+6==static_cast<int>(change.applied.size()) && distRead(d)==change.applied)
      distWrite(d,change.before,change.before.data());
  }
  // Only undo emitters that are still using a temporary MID. The regular
  // editor's material and the game's previous material both remain available.
  for (const auto& [psc,component]:g_spike.dressed) spikeUndress(component);
  for (const auto& [mic,c]:g_spike.copies) {
    if (!c.picture.empty()) {
      if (c.source.alive()) if (auto* original=chainTexture(mic,"base_tex")) setTexture(c.mid,STR("base_tex"),original);
      fxPicDrop(c.picture);
    }
    // A pooled emitter can retain the MID past this frame. Release it when
    // the pool dies, exactly like other editor materials in matForget().
    g_mat_retired.push_back(c.mid);
  }
  const auto slot=g_spike.owner.slot;
  g_spike={};
  spikeNotice(slot,"Dead Spike preview stopped.");
}
void spikeView(View& v,const Target& t) {
  if (!dead_spike::validSlot(v.effect_slot)) return;
  if (g_cap_slot==v.effect_slot) v.spike_edits=static_cast<int>(dead_spike::count(g_cap_saved));
  v.spike_active=g_spike.active() && g_spike.owner.slot==v.effect_slot && g_spike.owner.project==v.project_id;
  if (v.spike_active) {
    const auto matched=g_spike.particles.size()+g_spike.prepared.size();
    v.spike_message="P"+std::to_string(g_spike.owner.side+1)+"   "+std::to_string(matched)+" of "+
                    std::to_string(g_spike.profile.rows.size())+" settings matched.";
    if (matched<g_spike.profile.rows.size()) v.spike_message+=" Play Dead Spike to load missing effects. Unsupported rows stay unchanged.";
  } else {
    spikeContext(&t,v.spike_unavailable);
    if (spike_project==v.project_id && spike_slot==v.effect_slot) v.spike_message=spike_message;
  }
}
void spikeRequest(const Target* t,const Req& q) {
  using A=SpikeAction;
  if (q.region==static_cast<int>(A::Stop)) { stopSpike(); return; }
  const auto& slot=q.shown_slot;
  auto reply=[&](const std::string& message){spikeNotice(slot,message);};
  if (!g_open || !t || g_outside || !dead_spike::validSlot(slot) || g_cap_slot!=slot || slotOf(*t)!=slot ||
      g_spike.active() || !g_offer_recovery.empty() || !dirtyColorSlots().empty() || g_cap_unread.count(slot) ||
      g_confirm_close || g_probe.on || spotActive() || g_bake || g_export || g_cap_until!=Clock::time_point{}) {
    reply("Finish the current action and save your edits first.");
    return;
  }
  if (q.region==static_cast<int>(A::Export)) {
    std::string name;
    if (!dead_spike::count(g_cap_saved)) reply("No saved Dead Spike settings on this color.");
    else if (!dead_spike::write(g_dir/"export",slot,g_cap_saved,name)) reply("Could not write a new .slfx file. Check the export folder.");
    else reply("Saved StriveLabs_colors/export/"+name);
    return;
  }
  if (q.region!=static_cast<int>(A::Preview)) return;
  std::string why;
  const auto ctx=spikeContext(t,why);
  if (!why.empty()) { reply(why); return; }
  if (fighters()!=g_pawns) { reply("Wait for both fighters to load in Training."); return; }
  dead_spike::Profile profile;
  if (!dead_spike::read(q.wtext,profile)) { reply("Choose a valid local Dead Spike .slfx file."); return; }
  if (!ctx.allows(profile)) {
    reply("This profile needs Ragna "+slotLabel(profile.slot.substr(4))+". No changes made.");
    return;
  }
  g_spike.profile=std::move(profile);
  g_spike.pawn=keep(t->pawn);
  g_spike.opponent=keep(g_pawns[0]==t->pawn?g_pawns[1]:g_pawns[0]);
  g_spike.owner=ctx;
  g_view_dirty=true;
}
// Snapshot the current values on every activation. Profile values never
// initialize a captured or saved row.
void tickSpike() {
  if (!g_spike.active()) return;
  std::string why;
  auto* t=target();
  if (!g_spike.pawn.alive() || !g_spike.opponent.alive() || spikeContext(t,why)!=g_spike.owner || g_probe.on || spotActive()) {
    stopSpike();
    return;
  }
  const auto tick=g_spike.ticks++;
  if (tick%6) return;
  const bool done=g_spike.particles.size()+g_spike.prepared.size()==g_spike.profile.rows.size();
  if (tick%60==0 && (!done || (!g_spike.copies.empty() && g_spike.templates.size()<std::size(dead_spike::emitters)))) {
    // Resolve a fixed list of known gameplay objects only. Nothing supplied
    // in a profile is passed to StaticFindObject or loaded as an asset.
    for (auto name:dead_spike::emitters) {
      const auto path=dead_spike::asset(name,false);
      UObject* tpl=UObjectGlobals::StaticFindObject<UObject*>(nullptr,nullptr,wide(path).c_str());
      if (!tpl || !tpl->GetClassPrivate() || narrow(tpl->GetClassPrivate()->GetName())!="ParticleSystem" ||
          narrow(tpl->GetPathName())!=path) continue;
      auto held=keep(tpl);
      if (!held.alive()) continue;
      g_spike.templates[tpl]=held;
      if (!g_cap_tpls.count(tpl)) { capAdd(tpl); g_view_dirty=true; }
    }
  }
  if (done) return;
  const auto& rows=g_spike.profile.rows;
  for (const CapColor& c:g_cap) {
    if (!dead_spike::particle(c.path) || !c.module.alive()) continue;
    const auto key=c.path+"\t"+std::to_string(c.index);
    const auto found=rows.find(key);
    if (found==rows.end() || g_spike.particles.count(key)) continue;
    auto* d=fxDist(c.module.obj,c.prop);
    if (!d || c.orig.size()<9 || distCount(d)+6!=static_cast<int>(c.orig.size())) continue;
    auto before=distRead(d);
    if (before.size()!=c.orig.size()) continue;
    auto applied=ratioed(c.orig,found->second.data());
    if (!std::all_of(applied.begin(),applied.end(),[](float f){return std::isfinite(f);})) continue;
    auto& row=g_spike.particles[key];
    row={c.module,c.prop,std::move(before),std::move(applied)};
    distWrite(d,c.orig,row.applied.data());
    g_view_dirty=true;
  }
  for (const MatColor& m:g_matc) {
    if (!dead_spike::has(dead_spike::emitters,m.effect) || !m.mic.alive()) continue;
    const auto key=m.path+"\t@"+m.param;
    const auto found=rows.find(key);
    if (found==rows.end() || g_spike.prepared.count(key)) continue;
    auto* mic=m.mic.obj;
    auto entry=g_spike.copies.find(mic);
    if (entry==g_spike.copies.end()) {
      UObject* mid=makeDynamic(t->mids.front(),mic);
      if (!mid) continue;
      root(mid);
      entry=g_spike.copies.emplace(mic,SpikePreview::Copy{m.mic,mid,{}}).first;
      const auto current=g_mat_mid.find(mic);
      if (current!=g_mat_mid.end() && current->second) copyOverrides(mid,current->second);
    }
    auto& copy=entry->second;
    if (isFxPicParam(m.param)) {
      const auto* pic=fxPicOf(mic,"base_tex");
      auto* base=chainTexture(mic,"base_tex");
      if (!pic || !base) continue;
      copy.picture=m.path+"|deadspike";
      bool retry=false;
      auto* tex=fxPicTex(copy.mid,*pic,found->second.data(),texSrgb(base),copy.picture,retry);
      if (!tex) continue;
      setTexture(copy.mid,STR("base_tex"),tex);
    } else {
      const auto tone=ratioed({m.orig[0],m.orig[1],m.orig[2]},found->second.data());
      float color[4]={tone[0],tone[1],tone[2],m.orig[3]};
      if (!std::all_of(color,color+4,[](float f){return std::isfinite(f);})) continue;
      setVector(copy.mid,wide(m.param).c_str(),color);
    }
    copy.ready=true;
    g_spike.prepared.insert(key);
    g_view_dirty=true;
  }
}
