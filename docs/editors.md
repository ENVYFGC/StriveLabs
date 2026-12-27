# Poses, scripts and mod projects

[StriveLabs](../README.md) · [Training](training.md) · [Colors](colors.md)

Open **Ctrl + Alt + B** in offline Training and select the fighter you want to edit. If your goal is a playable mod, open **Projects…** and create or open a project before you start editing.

## Edit a pose

Choose **Animation Editor**. The two modes share a single capture, frame selection, draft and Undo/Redo history. Change modes at the top of the window at any time during editing. Switching keeps your work in memory. It does not apply, save, export or recapture anything.

- **Quick** opens first. Drag a joint, adjust its angles and extend the pose. **Range and shape** can hold a pose, build up or fade out a simple range. Individual keys and gaps stay intact when you return from Advanced.
- **Advanced** adds keyframes, saved poses, paths, camera, local rotation rings, weapon controls and hitbox tracks. A selected output stays active in Quick. Check the message above Apply if you have enabled hitbox, streak or weapon changes.

Apply, Export and Undo stay at the bottom of the editor as you scroll through a captured pose. During a temporary replay preview, use its Undo or Export button to return to editing. **Change move** starts a new capture. Choose **Keep editing** to cancel the discard prompt. Apply or export your work before saving a project. Unsaved drafts live only in the current session.

Try a standing kick with Sol.

1. Pick Sol's side. Open **Animation Editor** and choose **Quick**.
2. Perform 5K. When the editor pauses on the attack, choose a thigh or foot. Drag a handle or adjust the joint angle.
3. Choose **Apply pose** and repeat 5K. Check the kick on the fighter. If a control is disabled, check the message or hover over it.
4. To put the leg back, select **Undo leg preview** and repeat the move. To keep it, choose **Export legs** while your project is open.
5. Open **Projects…** and check **Animations included**. Select **Save and export pak** when you're ready to build.

### Keyboard and controller shortcuts

Under **F5 → Controls → Animation Editor**, assign a key or pad combination to open the editor, switch Quick and Advanced, step through the guide, extend a pose, set a key or change the preview. These shortcuts start empty. The same controls work with F5 closed. Advanced commands such as Set key need Advanced mode.

**Apply pose** only runs when the current draft supports Apply. A mixed edit that needs Export still waits for you to choose the export action. **Undo draft** and **Redo draft** stay with the current capture. For applied script changes, use **Controls → Colors and scripts → Undo script edit** outside the pose capture. **Save Training colors** opens the usual review when needed and leaves baked files alone.

### What each action keeps

| Action | Result |
| --- | --- |
| **Set key** or **Keep keys** | Changes the draft on the guide. |
| **Apply pose** | Tests a supported animation on the fighter or applies a script edit. The panel identifies the active change. |
| **Undo draft** / **Clear draft** | Changes the guide. Undo can recover cleared keys. Previously exported files stay on disk. |
| **Undo applied** or the active preview's Undo button | Reverses an applied edit or clears the preview on the fighter. |
| **Export pose**, **Export legs** or **Export body** | Keeps an upper-body, leg or combined animation. Export a temporary animation preview before building. |
| **Save project** | Saves applied project edits. Drafts and temporary animation previews stay out of the build. |
| **Save and export pak** | Packages the selected fighter's changes and selected animations. |

**Guide only** means StriveLabs could not confirm the pose on the paused model. **Playback unconfirmed** means the script changed but Training has yet to show the edit. Replay the full setup, including the follow-up and opponent position. Some edits can only be checked after installing a build and restarting.

## Timing and joints

- A sprite can last several frames. **Extend one sprite** holds the pose for one more sprite. **Extend to here** uses the selected point. **Hold**, **Build up** and **Fade out** shape the range.
- Use the captured frame strip to choose the next pause. **Pause on F… next play** targets the selected frame. Capture covers the first 360 frames of the script timeline. Branches can shorten the editable opening. The final sprite can release a pose.
- Multiple sprites can share an animation sample. **Match repeated sprites** changes the matching occurrences in the move. A clip can also appear in another move or on the other fighter. A **Shared sample** warning names a known use. Some keys stay protected.
- Wrist and ankle rings position the limb. **Rotate** edits local angles. **Tracks** shows boxes alongside pose keys. Hitboxes keep their original positions unless you enable a supported adjustment such as **Move strike hitbox**.
- In **Advanced**, open **Keyframes and saved poses** to save a joint, limb or body pose. Move the keys and select Linear, Smooth or Hold. **Draw path** turns a wrist or ankle stroke into draft keys. Gold is the drawn path and mint shows the reachable motion. **Ghost pose** and **Hold to compare** show the starting point.
- **Weapon hand** and **Weapon parts** control supported grips. **Preview on replay** checks the weapon with a pose. **Stop weapon replay** restores its motion. **Export with weapon** saves the tracks together. **Align smear** and **Smear follows** can adjust a compatible attack streak.

### Character-specific controls

**Slayer** has a left forearm labeled **Left forearm (ex0)**. Select it in the joint list to rotate the forearm and hand. To edit his existing scripted rotation, select **EX channels** in the **Moves** list, search for `ex0` and double-click `HomingJump`. Change the angles and choose **Apply EX rotation**. Use **Undo applied** to reverse it.

**EX channels** lists moves and fighter routines with existing EX or lower-arm commands in the base script. Search by move, channel, property or a known bone. Expand **Default body targets** to see the known mappings. They depend on both fighter and property. For example, Lucy's `ex0` rotates her left forearm, positions her pelvis and scales her left thigh. A raw channel with an unknown target keeps its script name. A custom rig can use different targets.

Open a result to inspect its active script. The same controls also appear on a captured move in both Animation Editor modes. Choose the channel and property, then the specific command if it occurs more than once. The number after + is the byte offset. Angles use degrees, position uses integer offsets and 1.000 is normal scale. **Apply** changes the three selected values together, keeping the original timing. Replay the setup to check it. Editing a routine can affect several moves. Pre/post callbacks are read-only. This panel edits commands that already exist. Use animation keys for an ordinary joint when the script has no matching command.

**Bedman?** can preview the machine's supported arms and legs against a different fighter. **Export machine pose** saves the changed parts. The companion, head and torso are excluded.

**Happy Chaos** can reset left-arm script edits early in Decoy. Leave **Use animation keys** on for the opening three frames. For Jack-O's Summon Servant, animation keys can also keep a change that a script preview misses. Aim, blends and follow-up choices can still change what plays.

## Edit a script or hitbox

**Open script** follows the playing move. Search by name or label. Double-click a routine call to open it. The list also includes Objects, Shared and Shared objects. Shared routines can affect both sides.

- Click a box on the fighter, resize it or edit its values. Add a hurtbox, hitbox or combo hitbox. A box usually belongs to a sprite. **Pick this move only** limits a supported edit to that move.
- Change startup, active frames, recovery or attack level. Hover over instruction names for help. Use **Replace with…**, **Insert after…**, **Duplicate line**, **Remove line** or **Paste lines** to edit the script. Undo, Redo and History cover applied edits.
- **Copy move** and **Paste move…** preview compatible timing and damage changes. Replacing a whole move script needs the same fighter and battle version. The destination keeps its name and input. Follow-ups still use their original targets. Boxes are separate.
- **New state…** creates a fighter or object state from a copy or BBScript. **Link new state…** can jump to it or spawn an object. New states and routines in a loaded BBS file can run in Training.
- **Version** loads a move from an older battle version. **Save as text** and **From file…** work with individual entries. **Load whole file…** takes a whole script. **Reload file** refreshes entries still linked to that file. **Reload database** refreshes the instruction database.
- **Save whole file as text…** can export shared object states and routines to `ue4ss/StriveLabs_scripts/CMN/CMNEF_whole.bbs`. CMNEF currently supports text export only.
- **Save edits…** and **Load edits…** keep script changes outside a project. **Make mod pak** exports the character's edited files under `ue4ss/StriveLabs_scripts/export/`.

**Keep edits for new fights** can reapply changes in later Training fights during the session. Closing the editor leaves active edits in place. Open projects keep this enabled. Live edits apply in Training. A separately installed gameplay pak can load outside Training, so keep testing offline and remove it before online play.

## Build a project

1. **Projects… → Create and open** starts an empty workspace. Give it a name, author and version. Close the Color editor and resolve pending color edits before switching projects. Switching starts a new undo history.
2. Save the applied gameplay edits and colors. Export temporary animations into the project. **Save and close project** returns to your regular workspace.
3. In **Animations included**, choose one version per clip. The newest is selected initially. Check the fighter and script base. Sol supports Standard, Arcade boss and Arcade EX boss. A move edit replaces the entire matching boss state.
4. **Save and export pak** creates the build. **Copy folder** gives you its location. Projects and revisions live in `ue4ss/StriveLabs_projects/`.
5. On Steam, close the game and put the matching `.pak` and `.sig` together in a new folder under `RED/Content/Paks/~mods/`. Keep earlier builds of the same files outside the game's Paks directory. Restart offline and repeat the move. **Check installed build** compares the latest export for that fighter and base with the files Strive loaded.
6. To roll back an installed build, close Strive and move only that build's folder outside Paks. Restart. Changing a draft or using Undo leaves exported and installed files in place.

An animation exported without a project goes under `ue4ss/StriveLabs_scripts/export/<fighter>/legs/`. This folder can also contain arm and combined clips.

## Camera and screenshots

Bind **Free camera**, **Hold fight** and **Step forward one frame** under Controls. Left drag orbits, right drag pans and the wheel zooms. While the fight is held, WASD, Q/E and the arrows move the camera. R frames the fighter. **Field of view** changes the viewing angle.

**Hide all HUD** toggles the game HUD and the overlay in supported offline modes. **Appearance → Keep editors with HUD hidden** keeps the editor panels visible. Under **Screenshots**, you can hide a fighter, choose whose boxes to show or replace the stage with a plain background. A hidden fighter cannot be hit.
