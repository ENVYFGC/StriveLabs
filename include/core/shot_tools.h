#pragma once

namespace RC::Unreal { class UObject; }

namespace shot_tools {
  int hiddenFighter();
  void setHiddenFighter(int side);
  int boxes();
  void setBoxes(int which);
  int stage();
  void setStage(int color);
  bool drawsBoxesOf(int player_index);
  void noteEffect(RC::Unreal::UObject* psc);
  void tick();
  void off();
}
