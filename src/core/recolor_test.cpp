// Live color editor for the fighters in training (Ctrl+Alt+E, or the window's close box):
// 1. the character's official colors are loaded and read from the running game (each
// color's BaseMap / SssMap drawn into a render target and saved as PNG), one per frame;
// the body (MI_MAIN_BASE) and the weapon (MI_WEP_BASE) have their own;
// 2. a worker builds the region map: pixels with the same lit and shadow color in every
// color are one region (only the big ones are listed);
// 3. edits start from the worn color's own textures: every pixel of a region moves by the
// same offset, so edges and line details stay; the new textures go into the game's
// own material (its pooled dynamic instance), and the originals come back on reset;
// 4. the parts of the model are mapped once per character and kind (kept on disk): the free
// camera looks at the fighter from three sides while the regions light up in a binary
// code, so one short scan per side says where every region is on screen; the skeleton's
// bones under each region's pixels say what it is ("Jacket", "Hair", "Grip"). Selecting a
// region then glides the camera straight to it.
#include <polyhook2/Detour/x64Detour.hpp>
#include "recolor_test.h"
#include "bind_watcher.h"
#include "pose_guide.h"
#include "mod_projects.h"
#include "shot_tools.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <compressapi.h>
#pragma comment(lib, "cabinet.lib")  // the Compression API, for recolor sharing
#include "paint_layer.h"
#include "part_preview.h"
#include "arcsys.h"
#include "combo_log.h"
#include "combo_trials.h"
#include "timeline.h"
#include "sigscan.h"
#include "bake_core.h"
#include "bake_pkg.h"
#include "effect_backup.h"
#include "dead_spike_files.h"
#include "tex_upload.h"
namespace crash_log { void quiet(bool on); }
#include "matpics.h"
#include "pak_mount.h"
#include "mesh_read.h"
#include "mesh_data.h"
#include "perf_log.h"
#include "object_scan.h"

#include <Unreal/FProperty.hpp>
#include <Unreal/CoreUObject/UObject/UnrealType.hpp>
#include <Unreal/FString.hpp>
#include <Unreal/Hooks.hpp>
#include <Unreal/NameTypes.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/UObject.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Windows.h>
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <deque>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <thread>
#include <fstream>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
#include "offsets.h"

#pragma comment(lib, "windowscodecs.lib")

using namespace RC;
using namespace RC::Unreal;

static_assert(sizeof(RC::Unreal::FString) == 16 && sizeof(RC::Unreal::FName) == 8, "parameter layouts below");

namespace recolor_test {
namespace {
#include "recolor/engine_images.inc"
#include "recolor/region_map.inc"
#include "recolor/editor_state.inc"
#include "recolor/material_colors.inc"
#include "recolor/effects.inc"
#include "recolor/painting.inc"
#include "recolor/saves.inc"
#include "recolor/menu_sharing.inc"
#include "recolor/export.inc"
#include "recolor/baking.inc"
#include "recolor/skeleton_parts.inc"
#include "recolor/camera_mapping.inc"
#include "recolor/dead_spike.inc"
#include "recolor/rows_view.inc"
#include "recolor/requests.inc"
#include "recolor/share_camera_preview.inc"
#include "recolor/atlas_picking.inc"
#include "recolor/mesh_mods.inc"
#include "recolor/frame_update.inc"
}  // namespace recolor_test

#include "recolor/pose_sample.inc"

namespace mod_projects {
#include "recolor/project_colors.inc"
}
