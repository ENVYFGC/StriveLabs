# StriveLabs

Training tools, replay takeover and mod editors for Guilty Gear Strive. Press **F5** in Training to open StriveLabs.

[Download](https://github.com/ENVYFGC/StriveLabs/releases) · [Training and replays](docs/training.md) · [Animation and scripts](docs/editors.md) · [Colors and effects](docs/colors.md)

## What's new in 3.5.8

| Feature | Where to find it |
| --- | --- |
| Play a weighted mix or share all five slots | [Recordings → Mixtree recordings → Manage](docs/training.md#share-a-training-drill) |
| Set fixed or random wall damage | [Training → Minimum wall damage](docs/training.md#minimum-wall-damage) |
| Center the frame bar | [Frame Bar → Frame bar window → Position](docs/training.md#frame-bar-position) |
| Swap recording and frame advance buttons | [Controls → Keybind preset](docs/training.md#switch-keybinds) |
| Bind a key or controller button to a preset | [Controls → Preset shortcuts](docs/training.md#switch-presets-during-a-drill) |
| Play a TXT with a shortcut | [Controls → Recordings and Mixtree → Stream to dummy](docs/training.md#bind-stream-to-dummy) |
| Choose a theme or use compact spacing | [Appearance → Theme or Window spacing](docs/training.md#arrange-the-overlay) |
| Adjust the Timeline background | **Timeline → Timeline window → Opacity** |
| Edit a pose in Quick or Advanced mode | [Ctrl + Alt + B → Animation Editor](docs/editors.md#edit-a-pose) |
| Edit EX commands such as Slayer’s `ex0` | [Ctrl + Alt + B → Moves → EX channels](docs/editors.md#character-specific-controls) |
| Package scripts, colors and animations | [Ctrl + Alt + B → Projects](docs/editors.md#build-a-project) |
| Reset effects for one color | [Ctrl + Alt + E → Effects → Reset all effects](docs/colors.md#reset-effects) |
| Check which colors a bake affects | [Ctrl + Alt + E → Bake](docs/colors.md#bake-a-color) |
| Preview a Dead Spike profile | [Ctrl + Alt + E → Bake → Dead Spike](docs/colors.md#dead-spike-in-training) |

Targets Strive 2.05 and battle version 5.05. Tested in offline Training on Steam. Physical controllers, online play, Proton and Xbox PC remain unverified on this build.

## Install or update

Use the ZIP for your platform under **Assets** on the release page. GitHub's **Source code** archives omit the full color atlas and script database.

| Platform | Download | Extract into |
| --- | --- | --- |
| Steam on Windows | `StriveLabs-v3-5-8.zip` | The game folder containing `RED` |
| Linux or Steam Deck with Proton | `StriveLabs-v3-5-8.zip` | The same game folder, then set the launch option below |
| Xbox PC or Game Pass | `StriveLabs-v3-5-8-xbox.zip` | The game folder containing `Content` |

**Updating from 3.5.7**

Close Strive, back up your current `main.dll` outside the game folder and copy `ue4ss/Mods/StriveLabs/dlls/main.dll` and `ue4ss/StriveLabs_licenses/ImThemes.md` from the matching ZIP. This keeps your UE4SS settings and other mods enabled. The editor data is the same in both versions.

**For a new install or an older version**

1. Close Strive. If you already use UE4SS, back up the existing `ue4ss` folder and loaders outside the game folder. The full ZIP includes shared settings and a mod list.
2. Extract the ZIP into the folder above. If you use other UE4SS mods, merge your entries into `Mods/mods.txt` and review `UE4SS-settings.ini`. Keep `StriveLabs : 1` enabled.
3. Start Training and press **F5**. The menu shows the version number. Press **Ctrl + F** to find a setting.

**Steam files** live under `RED/Binaries/Win64/`. **Xbox PC files** live under `Content/RED/Binaries/WinGDK/`. All paths in the guides beginning with `ue4ss/` start there.

### Linux and Steam Deck

Put this in the game's Steam launch options.

```text
WINEDLLOVERRIDES="sensapi=n,b" %command%
```

Leave `xinput1_3` under Proton's control for Steam Input. If you use Unverum, install the ZIP manually alongside your pak mods.

### Backups and rollback

Back up these files and folders under `ue4ss/` before updating.

- `recordings/`, `StriveLabs_projects/`, `StriveLabs_scripts/` and `StriveLabs_colors/`
- `StriveLabs.txt`, `StriveLabs_keybinds.txt`, `StriveLabs_windows.ini` and `StriveLabs_last_picks.txt`

To disable StriveLabs, close Strive and set its line in `ue4ss/Mods/mods.txt` to `StriveLabs : 0`. To roll back, restore the matching files from your backup. Other mods can depend on the same loaders and UE4SS files. Independently installed paks stay in place when you disable StriveLabs.

## Default shortcuts

**Back/Select + Start** also opens the menu on a controller. Use Up and Down to move, Right to select and Left to go back. The mouse works throughout the overlay.

| Shortcut | Action |
| --- | --- |
| F1 / F2 | Frame bar / hitboxes |
| F3 / F4 | Pause / advance one frame. Hold F4 to keep stepping. |
| F5 | Open or close StriveLabs |
| Ctrl + F | Find a setting while the menu is open |
| F6 | Set a rewind point |
| F7 / F8 | Take over P1 / P2 in a replay. Press again to confirm. |
| F9 | Rewind |
| Ctrl + Alt + B | Script & boxes in Training |
| Ctrl + Alt + E | Color editor in Training |
| Ctrl + O | Online version select outside Training and replays |

Change shortcuts under **Controls**. The **Takeover** page sets the game buttons you use during replay takeover. If you clear both menu bindings, press **Ctrl + Shift + F5** to get back in.

## When the game updates

On a newer Steam build, StriveLabs may stay off and display a notice. F5 shows it again. **Ctrl + F5** opts into running on that game build from the next launch. An incompatible version can crash the game. If you’re unsure, wait for a compatible release.

When the menu first opens each launch, StriveLabs requests the latest release tag from GitHub. Clicking **Update available** opens the release page. Installation is manual.

## Reporting a problem

Open **Appearance → Copy diagnostics**. Review the copied text before pasting it into a [GitHub issue](https://github.com/ENVYFGC/StriveLabs/issues). Include the platform, Strive version and steps to reproduce. For an editor problem, add the fighter, move and color slot. Keep personal saves and crash dumps out of public issues.

## Building and credits

Build the C++ mod with xmake inside an RE-UE4SS checkout. Include this folder's `xmake.lua` from the parent project. The default target is `StriveLabs`. The resulting DLL belongs at `ue4ss/Mods/StriveLabs/dlls/main.dll`. The [offline checks](tests/README.md) can run separately from the game.

StriveLabs builds on [GGST Frame Viewer + Replay Takeover 0.2.4](https://github.com/WistfulHopes/UE4SSMods/releases/tag/replay-0.2.4) by WistfulHopes. The original mod credits include pbozai and Sevoi. StriveLabs is developed with AI assistance from Claude and Codex.

- [Poldraunic](https://github.com/Poldraunic) contributed the [frame bar grid](https://github.com/ENVYFGC/StriveLabs/pull/20), [position and folding controls](https://github.com/ENVYFGC/StriveLabs/pull/21) and [fixed wall damage](https://github.com/ENVYFGC/StriveLabs/pull/22).
- [ImThemes](docs/imthemes.md) lists the 48 included palettes, their designers and the license.
- [UE4SS](https://github.com/UE4SS-RE/RE-UE4SS) and [Dear ImGui](https://github.com/ocornut/imgui) use the MIT license. The ImGui license is in `third_party/imgui`.
- Barlow fonts use the SIL Open Font License in `ue4ss/StriveLabs_fonts`. Pak compression uses [zlib](https://zlib.net).
- Script data comes from [BBScriptDX](https://gamebanana.com/tools/24481) by Sliyne and [bbscript](https://github.com/super-continent/bbscript) by super-continent. The release ZIP includes the database and license files.
- Training notation follows [Eddienput](https://github.com/nirgoren/Eddienput). The [recording guide](docs/training.md#notation) explains which features carry over.
