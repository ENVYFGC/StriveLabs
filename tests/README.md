# Offline checks

The C++ files in this folder build as individual test programs. The mod target leaves them out of the DLL. They exercise local data and mock inputs. They cannot confirm the running game's memory layout, controller behavior or how an exported move looks after a restart.

## Example with MSVC

Use an x64 Developer Command Prompt with the repository root as the current folder. Keep assertions enabled. The recordings test and implementation share a filename, so give their object files different names.

```bat
set "SRC=%CD%"
set "WORK=%TEMP%\StriveLabs-check-%RANDOM%-%RANDOM%"
mkdir "%WORK%" && pushd "%WORK%"
set "OPT=/nologo /MD /Od /UNDEBUG /EHsc /bigobj /utf-8 /std:c++20"
cl %OPT% /I"%SRC%\include\recordings" /I"%SRC%\include\game" /c "%SRC%\tests\recordings.cpp" /Forecording_test.obj
cl %OPT% /I"%SRC%\include\recordings" /I"%SRC%\include\game" /c "%SRC%\src\recordings\recordings.cpp" /Forecording_core.obj
link /nologo /out:recording_check.exe recording_test.obj recording_core.obj
recording_check.exe
popd
```

The test supplies an in-memory substitute for Training slots. Keep `training_slots.cpp` out of this executable.

## Preview performance checks

Run these from the same scratch folder. Both programs use synthetic data and can run without a game installation.

```bat
cl %OPT% "%SRC%\tests\preview_script.cpp" /Fepreview_script.exe
preview_script.exe
cl %OPT% "%SRC%\tests\hitbox_clipping.cpp" /Fehitbox_clipping.exe
hitbox_clipping.exe
```

The script test checks that each fighter uses the correct script after a load, a character change or a file swap. It includes a mirror match with different control styles. The hitbox test checks outline order and clipping when an edge has zero length.

## Minimum wall damage

```bat
cl %OPT% "%SRC%\tests\minimum_wall_damage.cpp" /Feminimum_wall_damage.exe
minimum_wall_damage.exe
```

Checks Fixed, Random and Off, saved settings, invalid values and independent rolls for both sides. It also checks that the minimum holds between resets.

## Shortcut checks

This checks all new action bindings with simulated key and pad events, including staggered controller presses, changing a layout, releasing modifiers and the last direct preset target. Run from a scratch folder with the variables above.

```bat
cl %OPT% /I"%SRC%\include\ui" /I"%SRC%\include\core" /I"%SRC%\include" "%SRC%\tests\key_shortcuts.cpp" "%SRC%\src\ui\keybinds.cpp" "%SRC%\src\core\keybindings.cpp" user32.lib xinput.lib /Fekey_shortcuts.exe
key_shortcuts.exe
```

## Other inputs

Use a fresh scratch directory per program. Include `include`, `include/core`, `include/game`, `include/ui`, `include/render` and `include/recordings`.

| Programs | What to supply |
| --- | --- |
| `animation_workspace`, `effect_moves`, `effect_reset`, `frame_pause`, `move_transfer`, `pose_branch_keys`, `pose_editor_3d`, `pose_guide`, `weapon_pose` | Each builds from its own test file with synthetic inputs. |
| `mod_projects` | Pass an absolute path to a new folder inside the scratch directory. The test creates its own projects and deliberately damages one sample save. |
| `pose_forearms` | Also compile `src/core/bake_pkg.cpp`. Run without arguments for the synthetic cases. |
| `ex_channels` | Run without arguments for synthetic cases. Optional arguments are a BBScript RON database, `sizes.dat` and a folder of local fighter script exports. This checks per-command edits and exact reversal in memory. |
| `ex_channel_controls` | Use the same three arguments and an ImGui test-engine build. The screenless test uses saved 5.05 scripts for LUC, ABA, COS, BED and KAO. |
| `move_pose`, `pose_follow`, `pose_smear` | Pass the path to `ue4ss/StriveLabs_scripts/db/GGSTRonRemake.ron` from a full release ZIP. |
| `bake_texture`, `bake_recovery` | Also compile `src/core/bake_pkg.cpp` and `src/core/bake_core.cpp`. Include zlib and link zlib and bcrypt. Run without arguments for synthetic cases. |
| `dead_spike` | Run without arguments for the profile and file checks. Optional arguments are local saved color text files. They are read in memory only. |

The remaining editor tests depend on local game data or a separate ImGui test build. Their source files describe the inputs. Extracted game assets and user saves are excluded from this repository.

## Animation Editor modes

Build `editor_modes.cpp` with the bundled ImGui core, draw, tables and widgets sources. Use C++20 with assertions and `IMGUI_ENABLE_TEST_ENGINE` for all five translation units. Disable the default clipboard, IME and shell functions. Supply the local opcode RON, opcode sizes and a saved Slayer fighter script as arguments. No desktop input, game process or renderer is required. The test checks mode changes through the live ImGui controls with a synthetic capture, then verifies an unsent EX edit using the saved script. It checks both history stacks, keys and controls across switches. It also drags a projected joint, types a value without pressing Enter and switches with a drawn path awaiting confirmation.

The related `forearm_controls.cpp` and `decoy_controls.cpp` exercise both modes against saved fighter data. These checks intercept Apply and Export requests before the engine handles them.
