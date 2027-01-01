# StriveLabs

[Discord Server](https://discord.gg/MFEXmgmNj6) · 
[Wiki](https://github.com/ENVYFGC/StriveLabs/wiki) · [Download](https://github.com/ENVYFGC/StriveLabs/releases) · [Training and replays](docs/training.md) · [Animation and scripts](docs/editors.md) · [Colors and effects](docs/colors.md)

StriveLabs is a UE4SS mod for Guilty Gear Strive. It adds frame data, hitboxes, meter info, wall damage, replay takeover and recordings to the game itself, so you don't need anything open on the side.

> StriveLabs is developed with AI assistance (Claude). Everything is tested in game before release.

**3.5.8** targets Strive 2.05 and battle version 5.05. Tested in offline Training on Steam. Physical controller input, online play, Proton and Xbox PC remain unverified for this build.

## What's new in 3.5.8

Press **F5** in Training, then **Ctrl+F** to find a setting.

| Feature | Where to find it |
| --- | --- |
| Play a weighted mix or share all five slots | [Recordings → Mixtree recordings → Manage](docs/training.md#share-a-training-drill) |
| Set fixed or random wall damage | [Training → Minimum wall damage](docs/training.md#minimum-wall-damage) |
| Center the frame bar or place it freely | [Frame Bar → Frame bar window → Position](docs/training.md#frame-bar-position) |
| Swap recording and frame advance buttons | [Controls → Keybind preset](docs/training.md#switch-keybinds) |
| Bind a key or controller button to a preset | [Controls → Preset shortcuts](docs/training.md#switch-presets-during-a-drill) |
| Play a TXT with a shortcut | [Controls → Recordings and Mixtree → Stream to dummy](docs/training.md#bind-stream-to-dummy) |
| Choose from 48 ImThemes palettes or use compact spacing | [Appearance → Theme or Window spacing](docs/training.md#arrange-the-overlay) |
| Adjust the Timeline background | **Timeline → Timeline window → Opacity** |
| Edit a pose in Quick or Advanced mode | [Ctrl + Alt + B → Animation Editor](docs/editors.md#edit-a-pose) |
| Edit EX commands such as Slayer’s `ex0` | [Ctrl + Alt + B → Moves → EX channels](docs/editors.md#character-specific-controls) |
| Export shared object scripts as `CMNEF_whole.bbs` | [Shared objects → Save whole file as text](docs/editors.md#edit-a-script-or-hitbox) |
| Package scripts, colors and animations | [Ctrl + Alt + B → Projects](docs/editors.md#build-a-project) |
| Reset effects for one color | [Ctrl + Alt + E → Effects → Reset all effects](docs/colors.md#reset-effects) |
| Check which colors a bake affects | [Ctrl + Alt + E → Bake](docs/colors.md#bake-a-color) |
| Preview a Dead Spike profile | [Ctrl + Alt + E → Bake → Dead Spike](docs/colors.md#dead-spike-in-training) |

Folding long stretches on the frame bar keeps the other cells at their usual width. This update also fixes Leo's stance recovery, the display of parry and armor frames, and clipped menu labels. StriveLabs skips unnecessary work when drawing hitboxes, updating editor windows and previewing poses.

## What it does

- A frame bar that shows startup, active and recovery frames as you play, with an optional row of inputs under it. You can show both players or just P1 or P2, for the frame bar and the input row separately. It can draw long stretches as one block with their last few frames as cells, and mark moves that came out on the first frame they could. It can also show which active frame a move hit on, the gaps between stuns, and a countdown of the stun and recovery frames left, and fold long stretches after 2 to 30 frames, or never.
- Hitboxes and hurtboxes.
- Meters for tension gain, burst, tension pulse, tension penalty and wall damage.
- Replay takeover, so you can jump into either side of a replay and play it out yourself. Replay Assist can start you a moment early, so you're already in the flow when control is handed to you.
- Recordings. Save your training slots as .txt files you can edit, share and load back in, or record a player straight from a replay.
- A timeline with rewind, pause, frame step and record. Experimental: jumping back and forth in a replay, a second at a time.
- Combo Trials. Pick any combo you've saved or downloaded in Combo Maker and try it: it starts the game's own Combo Recipe fight for that combo, with its opponent, its battle version and the game's step list and demo. Record a combo opens the game's Combo Maker recording on the battle version you picked. Training can also run on an older battle version.
- Combo Search. Find Combo Maker combos online for your character, sorted and filtered, and download them straight into Combo Trials.
- A damage panel window for P1, P2 or both, which can hide the game's own.
- A color editor. Recolor any character's outfit, weapon and effects live in training, save named palettes, and bake your recolors into the game's files to see them in character select, versus and online.
- Script & boxes. See and edit any fighter's hitboxes and move scripts live in training, load moves from older battle versions or from text files, and save what you changed.
- Online version select (Ctrl+O). Pick the battle version for Park and room matches, so two players on StriveLabs can play an older version together.
- A menu you can set up how you like. Move, resize, minimize and pop out any window, and pick your own colors and size. The line at the bottom says what the selected row does.
- Copy diagnostics. One click copies what a bug report needs, with your file, folder and mod names left out.
- Hide all HUD. One key takes the game's HUD and every StriveLabs window off the screen, for screenshots and clips.
- Character select remembers your last character, color, stage and music after a restart.

## Installing

**Updating from a full 3.5.7 install?** Close Strive and back up your current `main.dll` outside the game folder. Copy just these two files from the ZIP for your platform to keep your settings and other mods.

- `ue4ss/Mods/StriveLabs/dlls/main.dll`
- `ue4ss/StriveLabs_licenses/ImThemes.md`

On Steam, `ue4ss/` is under `RED/Binaries/Win64/`. On Xbox PC, it's under `Content/RED/Binaries/WinGDK/`.

**New install or older version**

Get the zip from the [Releases](../../releases) page. It works on both the Steam and Xbox PC versions.

Use the ZIP for your platform under **Assets** on the release page. GitHub's **Source code** archives omit the full color atlas and script database.

| Platform | Download | Extract into |
| --- | --- | --- |
| Steam on Windows | `StriveLabs-v3-5-8.zip` | The game folder containing `RED` |
| Linux or Steam Deck with Proton | `StriveLabs-v3-5-8.zip` | The same game folder, then set the launch option below |
| Xbox PC or Game Pass | `StriveLabs-v3-5-8-xbox.zip` | The game folder containing `Content` |

On Steam, extract the zip into your `GUILTY GEAR STRIVE` folder (the one with `RED` in it).

On Xbox PC / Game Pass, get the xbox zip and extract it into `C:\XboxGames\GUILTY GEAR STRIVE\`.

On Linux or Steam Deck, use the same files as Steam and put this in the game's launch options:

```
WINEDLLOVERRIDES="sensapi=n,b" %command%
```

Please don't use an `xinput1_3` override, it breaks Steam Input.

If you use Unverum, StriveLabs works fine next to your pak mods. Just install it manually instead of using 1-Click.

If you already use UE4SS, back up your `ue4ss` folder and loaders outside the game folder first. A full extraction replaces `Mods/mods.txt` and `UE4SS-settings.ini`. Merge your other mod entries and keep `StriveLabs : 1` enabled.

### Backups and rollback

Back up these files and folders under `ue4ss/` before updating.

- `recordings/`, `StriveLabs_projects/`, `StriveLabs_scripts/` and `StriveLabs_colors/`
- `StriveLabs.txt`, `StriveLabs_keybinds.txt`, `StriveLabs_windows.ini` and `StriveLabs_last_picks.txt`

To disable StriveLabs, close Strive and set its line in `ue4ss/Mods/mods.txt` to `StriveLabs : 0`. To roll back, restore the matching files from your backup. Other mods can depend on the same loaders and UE4SS files. Independently installed paks stay in place when you disable StriveLabs.

## Controls

F5 opens the menu, or Back(select) + Start on a controller. Up and Down to move, Right to select, Left to go back. The mouse works too.

| Key | What it does |
|-----|--------------|
| F1 | Frame bar |
| F2 | Hitboxes |
| F3 | Freeze |
| F4 | Advance one frame (hold it to keep stepping) |
| F5 | Menu |
| F6 | Set a rewind point |
| F7 | Take over P1 (asks first, press again to stop) |
| F8 | Take over P2 (asks first, press again to stop) |
| F9 | Rewind to your saved point |
| Ctrl+O | Online version select (outside training and replays) |
| Ctrl+Alt+E | Color editor (training) |
| Ctrl+Alt+B | Script & boxes (training) |

You can rebind all of them on the Controls and Takeover pages. Keyboard, pad buttons, triggers and the left stick all work, and Backspace clears a bind. The buttons you play with during replay takeover are set on the Takeover page. Training Record, Training Playback and Training Reset Position (unbound by default) do the same as the game's own buttons, so you can put them on a key or a button combo. While you type in a text field, only the F keys still work as hotkeys.

Hide all HUD is on the Controls page, unbound by default. It hides the game's HUD and every StriveLabs window, and pressing it again brings them back. With Editor panels while the HUD is hidden turned on (Appearance page), the color editor and Script & boxes stay usable on the clean screen. It does nothing in online matches.

Free camera is on the Controls page, unbound by default. WASD, Q/E, R and the arrows move it while the fight is held with Hold fight (Controls page, Hold the fight section), or anytime with the color editor open; the mouse orbits, pans and zooms anytime. Field of view, in the Free camera section, sets how wide it sees (Game's own keeps the game's view), and Free camera wider view / narrower view change it by 5 degrees while the camera is on.

### Keybind presets

Under **Controls → Keybind preset**, choose **New → Swap buttons** to reuse Record dummy and Play dummy for Pause and Advance Frame. Pick Keyboard, Controller or Both. **Preset shortcuts** lets you bind a preset by name. Ctrl+Alt+Home switches between your last two presets. Ctrl+Alt+Page Up and Ctrl+Alt+Page Down cycle through them.

Select **Key** or **Pad** before clearing a binding to keep the other device's assignment. **Clear all bindings** and **Restore default bindings** affect the active preset. **Undo last reset** works until you edit a binding, switch presets or end the session. If both menu bindings are empty, press **Ctrl+Shift+F5** to reopen the menu.

### Appearance and file browser

Under **Appearance → Theme**, search by name or designer. **Compact** reduces the spacing without shrinking the text. You can undo or redo up to 20 window layout changes per session. In the in-game file browser, Ctrl+F filters files, Ctrl+L edits the path and Backspace goes up one folder.

## Training

The Training page has Input delay, 0 to 7 frames: your own inputs reach your fighter that many frames late. Slow motion slows the whole fight instead.

Training runs on picks the battle version training runs on, from the next load. It lists the versions both characters were in. With Fighters with edits keep today's script on, a fighter with Script & boxes edits keeps today's script and boxes on an older version. The rules, the shared script and the other fighter stay on the old one. Rules from older versions brings back two things on today's version: the hurtboxes characters had when hit or blocking before 5.00, and the R.I.S.C. rules of 4.09 or 4.06.

**Minimum wall damage** applies to the fighter taking the hit. Choose Off, Fixed (0 to 10,000) or Random for each side. Random picks a minimum from 0 to 2,999 when you turn it on and each time you reset positions. Hits can raise wall damage above that minimum.

## Replay takeover

In a replay, F7 or F8 pauses on the current frame and asks before taking over. Press the same key again for yes, or Esc for no. On a pad, Right on the d-pad is yes and Left is no. Stopping asks the same way, and takes you back to your rewind point if you set one.

With Replay Assist on (Takeover page, in seconds), F9 goes back a little before your rewind point and lets the replay play both sides. A bar counts down, and at the exact frame you picked, control is handed to you.

A small status line shows what's going on: replay or training, the rewind point, Replay Assist and who you're taking over. Drag it anywhere while the menu is open, or turn it off on the Takeover page.

## Timeline

The Timeline window has rewind, pause, frame step and record. Turn it on with Timeline window on the Timeline page.

Experimental: with Run on replay startup on, the Timeline opens in every replay with marks one second apart. Click or drag to a mark and the replay jumps there and stays paused. On the Controls page you can set keys for three things: going back a single frame, jumping to the mark before, and jumping to the mark after. Leaving it on uses about 450 MB more RAM in replays: the fight is saved about once a second so you can jump back.

## Color editor

In training, press Ctrl+Alt+E with the character and color you want to recolor. The fight pauses and the camera is yours. The buttons at the top are the parts of the outfit (Body, Weapon, DI and so on). Regions lists the part's colors: the left swatch is the lit color, the right one is the shadow. Material colors covers outlines and glows, and Effects covers the fire and the other effects. Save with Ctrl+S.

Your recolor shows in training as you make it. To see it everywhere else (character select, versus, replays and online, where only you see it), bake it: see Baking below. Palettes save a recolor with a title, your name as the author, and a note. A palette keeps exactly how it looked, so it looks the same when someone else loads it, even with a skin mod. Parts you didn't recolor are left alone.

Your work is kept in `RED/Binaries/Win64/ue4ss/StriveLabs_colors/` (on Xbox, `Content/RED/Binaries/WinGDK/ue4ss/StriveLabs_colors/`). Saves are in `saved/`, palettes and exports in `recolors/`. A palette you delete or replace, and the recolor a Load or Reset replaces, go to `recolors/palettes/<character>/.trash`.

Material colors, Material numbers and Material pictures list every color, number and picture of the part's materials, each with the material it belongs to. A picture can be swapped for another color's picture or for a PNG of your own (From a PNG file...). Picking on the fighter finds the part by itself, and What draws this tells you which material draws the spot you clicked. Weapon skins are parts of their own, and so is Giovanna's Powered up look.

Captured effects also list their pictures and the material colors that live in the effect's base material. A color material that only effects draw gets a part of its own, and a summon drawn by its own model, like Zato's Eddie, takes the part's Material colors. A fighter wearing a mesh from a mod gets its regions from that mesh. With Show files on hover on, each control names the game file it changes and the pak that file comes from.

Axl's second costume hair gradient, Dizzy's second costume pattern and Unika's Thunderseal have no tab and can't be recolored yet.

**Effects → Reset all effects** resets the selected color's effects, including collapsed groups and moves you haven't played. Undo reverses the reset in one step. After saving, use **Restore previous effects** to recover the backup. To reset one move, pin or filter it and choose **Reset matches**.

Under **Save & share**, choose **Export recolor** to share an editable palette or **Export textures** to save the available images. Automatic recolor sharing during matches stays off.

## Baking

The color editor's Bake tab writes a slot's saved recolor into the game's own files, so it shows everywhere, with nothing put on during fights. Bake this slot bakes the slot you're editing; Bake saved slots... lists every saved recolor with what it holds and only bakes the ones you tick. Reload instance (back to the main menu and in again) to see it. Unbake puts the game's colors back. Bakes are compressed paks in `StriveLabs_colors/baked/`; the game's own files are never changed. Bake again after changing a recolor and after a game update (bakes made before an update are left off until then). Files shared by all of a character's colors go into their own All colors pak, with its own Unbake. Recolor sharing is turned off.

### Baking in 3.5.8

**Bake Color 7**, for example, includes only files specific to Color 7. Shared edits stay in Training unless you choose **Include shared files** and confirm **Bake across colors**. Check both the numbered color and **All colors** when removing a bake. Restart after unbaking. A standalone pak in `~mods` stays in place.

To try Ragna's Dead Spike settings on one color in Training, use **Bake → Dead Spike → Export profile** and share the `.slfx` file. Choose **Try profile** on the matching color against a different fighter. **Stop preview** restores the previous live values.

## Script & boxes

Press Ctrl+Alt+B in training. It shows each fighter's move, sprite, hitboxes and the move's script as it plays. With Hitboxes on, boxes can be picked, resized and moved on the fighter, or edited by their numbers. Script values can be changed live: startup, active and recovery, each hit's attack level, and any line's numbers (hover a name for what it does). Number fields have up and down arrows, with Ctrl for steps of 10, and Reset line puts a line back the way the game has it. Replace with... turns a line into another instruction of the same size, Version loads the move as it was in an older battle version, and From file... loads it from a `.bbs` text file you can add lines to (Save as text writes one to start from). Search finds lines, and Save edits... / Load edits... keep everything you changed. Right-click a move to give it your own label: labels are kept in `StriveLabs_scripts/move_labels.txt` and the game's script isn't changed. Edits only apply in training: they're put back before any other fight, online included.

Undo, Redo and History cover everything you change: boxes, lines and loaded files. Insert after..., Duplicate line, Remove line and Paste lines add and take away lines, with a preview on hover, and Copy lines as text copies them out. Names in a line can be edited too. Open routine, or a double-click on a call line, opens the routine it calls.

The list has one dropdown: Moves, Routines, Objects, Shared, Shared objects, Favourites and Recent. Objects are the fighter's projectiles and effects, and they can be edited without spawning them. Shared routines and Shared objects come from the common script every character uses: changing a shared routine makes your own copy for both fighters, and Put the game's routine back undoes it. On a createObject line, its lines lists the object's own lines under it.

From file... also takes a `.bbs` that holds many moves or routines, and Reload file reloads everything loaded from a file. Make mod pak writes the character's edited script as a pak in `StriveLabs_scripts/export/<character>/`, with your box changes and any new states and routines in it.

The Add row puts a new Hurtbox, Hitbox or Combo hitbox on the sprite, and a right-click on a box in the list changes its type, copies it or removes it. Box edits belong to the sprite, so every move that shows it changes. Pick this move only to keep them inside the move playing. Open script opens the script of the move that is playing. Whole script shows every move and routine of the file as blocks you unfold, and Load whole file... and Save whole file as text... take a whole `.bbs` in and out. Reload database re-reads `StriveLabs_scripts/db/` without a restart.

Screenshots hides a fighter (it can't be hit while hidden), shows boxes for one player or both, and puts a plain color behind the fight in place of the stage.

### Animation Editor

Press Ctrl+Alt+B in Training and choose **Animation Editor**. Quick and Advanced share your capture, selected frame, keys and undo history. Use **Extend one sprite** to hold a pose for another sprite or **Extend to here** to pick the end of the range. Advanced adds keyframes, paths, local rotation, weapons and hitbox tracks.

To rotate Slayer's forearm, select **Left forearm (ex0)**. For an existing scripted rotation, open **Moves → EX channels**, search for `ex0` and choose `HomingJump`. Channel targets depend on the fighter and property.

### Mod projects

Open **Projects** before you edit. **Apply pose** lets you check a supported edit on the fighter. Export temporary animation previews into the project to keep them. Saving the project keeps applied edits and revisions. Choose the clips under **Animations included**, then **Save and export pak** to package scripts, colors and animations together. After installing a build and restarting offline, **Check installed build** compares the loaded files with your latest export. Remove gameplay paks before playing online.

For a text copy of the shared object script, select **Shared objects → Save whole file as text**. This writes `ue4ss/StriveLabs_scripts/CMN/CMNEF_whole.bbs`. CMNEF currently supports text export only.

## Online version select

Outside training and replays, Ctrl+O opens StriveLabs Online. Pick a battle version there before a Park or room match. Your opponent needs StriveLabs with the same version picked. Pick a version both characters exist in: a character has no data on versions before their own (Ragna before Ver. 5.04). The pick is dropped when you go back to the main menu.

## Update notifier

StriveLabs tells you when a new update is out. The first time you open the menu each launch, it asks GitHub (api.github.com) for the latest release. If there's a newer one, the menu's title says "Update available", and clicking it opens the Releases page. Nothing is downloaded or installed.

### When the game updates

On a newer Steam build, StriveLabs may stay off and display a notice. F5 shows it again. **Ctrl + F5** opts into running on that game build from the next launch. An incompatible version can crash the game. If you’re unsure, wait for a compatible release.

## Reporting a problem

On the Appearance page, Copy diagnostics puts the StriveLabs version, your settings and parts of the log on the clipboard: the start and end of this run, and the end of the run before. Paste it into your GitHub issue. Nothing is sent anywhere. File names, folder paths and the names of your other mods are left out.

Review the copied text before posting a [GitHub issue](https://github.com/ENVYFGC/StriveLabs/issues). Include your platform, Strive version and steps to reproduce the problem. For an editor issue, add the fighter, move and color slot.

## Recordings

Save to file saves a training slot as a text file, named after the date, length and the first inputs. The File row steps through your recordings, and Browse picks one with a file window in the menu. Player side picks P1 or P2, and Load into slot puts the file back into a slot: you play it with the game's own playback button. Stream to dummy plays a file on the dummy from each round call, and Capture from replay records a player's inputs in a replay, up to 40 seconds. Your files go in `RED/Binaries/Win64/ue4ss/recordings/`.

They use Eddienput notation: `W` wait, `X` tap, `[X]` hold, `]X[` release, `+` same frame and `#` for comments. Inputs are numpad 1 to 9, P K S H D, Dash, RC, FD and Respect. Loops work too. A slot holds up to 2400 frames, which is 40 seconds.

### Mixtree recordings and profiles

Record your options in Strive's five Training slots. Open **Recordings → Mixtree recordings → Manage → Mix slots**, give at least two different takes a weight above zero and choose **Play slot mix**. Each playback or position reset draws again. The same option can repeat.

**Export mix TXT** saves the weighted choices in one file. **Open mix TXT → Preview → Play mix** plays a friend's mix without replacing your slots. Try the [five-slot example](docs/examples/five-mixups.txt).

**All five slots → Save profile** keeps all five takes, sides, lead-ins and empty slots in a `.slrec` file. **Open profile** previews the changes. **Undo load** restores your previous slots until you edit a slot, load another file or leave Training.

**Stream to dummy** has its own shortcut. A fixed TXT turns on Round Call for timing and restores the setting when stopped. A weighted mix leaves Round Call alone.

## Building

It's a UE4SS C++ mod, built with xmake inside an RE-UE4SS checkout. Built on [GGST Frame Viewer + Replay Takeover 0.2.4](https://github.com/WistfulHopes/UE4SSMods/releases/tag/replay-0.2.4) by WistfulHopes. The DLL goes in `ue4ss/Mods/StriveLabs/dlls/main.dll`. The menu uses [Dear ImGui](https://github.com/ocornut/imgui) (MIT, in `third_party/imgui`) and the Barlow fonts (SIL Open Font License, in `ue4ss/StriveLabs_fonts`). Baked paks are compressed with [zlib](https://zlib.net) (zlib license, fetched by xmake). Script & boxes' instruction database: [BBScriptDX](https://gamebanana.com/tools/24481) by Sliyne, [bbscript](https://github.com/super-continent/bbscript) by super-continent.

Include this folder's `xmake.lua` from the parent project. The default target is `StriveLabs`. The [offline checks](tests/README.md) can run separately from the game.

### Credits and licenses

The original mod credits include pbozai and Sevoi.

- [Poldraunic](https://github.com/Poldraunic) contributed the [frame bar grid](https://github.com/ENVYFGC/StriveLabs/pull/20), [position and folding controls](https://github.com/ENVYFGC/StriveLabs/pull/21) and [fixed wall damage](https://github.com/ENVYFGC/StriveLabs/pull/22).
- [ImThemes](docs/imthemes.md) lists the 48 included palettes, their designers and the license.
- [UE4SS](https://github.com/UE4SS-RE/RE-UE4SS) also uses the MIT license. The script database and its licenses are included in the release ZIP.
- Training notation follows [Eddienput](https://github.com/nirgoren/Eddienput). The [recording guide](docs/training.md#notation) explains which features carry over.
