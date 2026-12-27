# Training and replays

[StriveLabs](../README.md) · [Editors](editors.md) · [Colors](colors.md)

## Share a training drill

Record up to five responses with Strive's own Training controls. Set **F5 → Recordings → Player side** for the dummy. P1 faces right and P2 faces left. Open **Mixtree recordings → Manage** from Recordings or the Training Timeline.

To practice immediately, choose **Mix slots** and give at least two different recordings a weight above zero. Press **Play slot mix**. You can leave the name blank. StriveLabs uses a copy of your takes and keeps Round Call as you set it. If you record new takes, choose **Stop mix** and start a new mix to use them.

| Goal | Save | Open |
| --- | --- | --- |
| Give a friend a weighted mix | **Mix slots → Export mix TXT** | **Open mix TXT → Preview → Play mix** |
| Save the five slots together for later | **All five slots → Save profile** | **Open profile → Preview** |
| Save one take | **Save slot as TXT** | **Browse → Load into slot** |

### Make a weighted TXT

1. Select **Mix slots**. Choose **Equal weights** to give all filled slots the same chance.
2. Set a whole-number weight per response. A weight of **0** leaves it out. Empty slots are skipped.
3. Check the percentages, name the drill and choose **Export mix TXT**. Existing files keep their names, so use a fresh name for each export.
4. Share the single TXT from `ue4ss/recordings/`.

![Five example slots with chances of 40%, 30%, 10%, 10% and 10%](images/recording-mix.png)

The [sample TXT](examples/five-mixups.txt) uses five short simulated recordings. The weights **4, 3, 1, 1, 1** give the chances shown above. Changing just the numbers after `option` changes the odds.

### Play a friend's mix

Choose **Mixtree recordings → Manage → Mix slots → Open mix TXT**, select the file, then choose **Preview → Play mix**. Even a nested mix can play without replacing any of your five slots.

Use **Play again**, the StriveLabs **Play dummy** binding or a position reset to play it again. Each playback makes a fresh draw. The same option can come up twice in a row.

The status line shows **Mix ready**, **Mix playing** or **Mix finished** without revealing the option or its length. Toggle **Takeover → Status line** to hide or show it. **Stop mix** returns Play dummy to ordinary slot playback and restores the previous player side if you have left it unchanged.

**Load** puts a simple mix of up to five options into the native slots. A StriveLabs export preserves the source slot numbers and recorded sides. Other simple mixes use file order and the side you picked. The weights belong to Mixtree playback. Native slots hold fixed takes and use Strive's own playback settings.

### Play one TXT on every round

Use **Recordings → Browse** to choose a single recording and **Stream to dummy** to play it from the start of each round without using a slot. This temporarily turns on Round Call for timing. Stop the stream to restore its settings. A weighted TXT opened through this shortcut starts Mixtree playback and leaves Round Call alone.

### Keep all five slots

Select **All five slots**, enter a name and choose **Save profile**. The resulting `.slrec` file includes the five slots, their sides, lead-ins and blanks. Share it from `ue4ss/recordings/profiles/`. A friend can open the file from another folder.

**Open profile** shows what will change. If the file uses only slots 1 to 3, keep slots 4 and 5 or clear them to match the file. Check the number of replacements and clears before loading. **Undo load** restores the previous set until the next slot edit, another load or leaving Training. The game can save changes to its slots. A profile gives you a backup you can return to later.

### Notation

A TXT can contain a prefix, one or more decisions and a follow-up. A mix inside a loop draws again on every visit. A nested mix, multiple decisions or more than five options can stream directly. To get one fixed take from a mix, choose **Browse → Load into slot**. Loading again samples another take.

```text
startmix
  option 3
    W10 K W30
  option 1
    W10 6+D W30
endmix
```

The kick has three chances in four. The second branch presses forward and Dust together. Numpad directions are relative to the player side.

| Input | Meaning |
| --- | --- |
| `W10` | Wait ten frames |
| `6+K` | Press forward and kick together |
| `[4]` and `]4[` | Hold and release back |
| `loop 3` and `endloop` | Repeat the block three times |
| `#` | Comment to the end of the line |

Standard [Eddienput](https://github.com/nirgoren/Eddienput) Guilty Gear motions are supported. A JSON heading identifies the format. StriveLabs uses its own control mappings. Menu and beep cues in a mix keep their timing without sending menu actions or playing audio. Other readers may need symbols for Dash, RC and FD. Preserve the `# StriveLabs mix 1` line in generated files for exact timing.

A native slot holds 5 to 2,400 frames. A streamed route can last up to one hour. **Capture from replay** records a player's inputs for up to 40 seconds.

## Switch keybinds

Open **F5 → Controls → Keybind preset**. The current bindings start as **My controls**. A preset remembers keyboard, controller and takeover assignments.

1. Bind **Record dummy** and **Play dummy** to the buttons you want to reuse.
2. Choose **New… → Swap buttons**. Pick **Controller**, **Keyboard** or **Both**.
3. Name the second preset and review the swap. Record dummy trades places with Pause. Play dummy trades places with Advance Frame.
4. Choose **Create and use**. Switch back from the list or press Left or Right on the preset row.

![Controller-only swap with the keyboard assignments preserved](images/keybind-swap.png)

**Copy current** starts with your bindings. **Defaults** starts with the original bindings. Changes stay with the active preset. The list can hold up to 64 presets.

Select **Key** or **Pad** for one action, then **Clear** or Backspace. The other device keeps its assignment. In the text-only menu, Backspace clears the keyboard and Ctrl + Backspace clears the controller while binding.

**Clear all bindings** and **Restore default bindings** affect only the active preset. **Undo last reset** works until you edit a binding, change presets or end the session. If both menu bindings are empty, **Ctrl + Shift + F5** reopens the menu.

### Switch presets during a drill

Open **Controls → Preset shortcuts**. These bindings work across all layouts with F5 closed in Training and replays.

| Action | Starting keyboard shortcut |
| --- | --- |
| Next preset | Ctrl + Alt + Page Down |
| Previous preset | Ctrl + Alt + Page Up |
| Last used preset | Ctrl + Alt + Home |
| Switch to the active preset by name | Choose a key or pad combination |

**Last used preset** switches between the two layouts you used most recently. With just two layouts it works immediately. With more, switch once to establish the previous layout.

For a direct shortcut, select **Recording** in the preset list, then set **Switch to Recording**. You can return to Recording from any layout. Do the same for **Frame advance**. Renaming the preset keeps its shortcut. Deleting it frees that shortcut.

![Two example presets with direct keyboard and controller shortcuts](images/preset-targets.png)

Choose **Pad**, press the buttons together and release to finish. A button that can start a longer shortcut waits for release or up to 90 ms for the rest of the combination. The same key and button can perform different actions in different layouts. Preset switches are shared, so they need a combination that is free in every layout. If a proposed default is already taken, your previous binding takes priority.

Clear a switch on its own row. Clearing or restoring a layout keeps your preset shortcuts. If a shortcut is using a key you want to restore, change or clear the shortcut first. During a full pause, resume before switching to a layout without a Pause binding.

Older preset files load automatically. The first change or switch saves a copy of the original as `StriveLabs_keybinds.txt.v1.bak` beside the new file. If that name is taken by a different backup, a numbered backup preserves both.

### Bind Stream to dummy

Go to **F5 → Controls → Recordings and Mixtree → Stream to dummy**. Select **Key**, **Pad** or both, one at a time. These bindings start empty and stay with the active layout. The keys in the picture are examples.

![Keyboard and controller shortcuts for Stream to dummy](images/stream-shortcut.png)

Choose a TXT and player side in **Recordings**. Close F5 and press your shortcut once to start. Press it again to stop. No recording slot is replaced.

- A fixed TXT uses Round Call for timing. Stopping restores the previous setting.
- A weighted TXT or **Play slot mix** leaves Round Call unchanged. **Play mix again** makes another weighted choice. The same route can repeat.
- **Play slot mix** starts from the five Training slots with the last confirmed weights. Changed takes start at weight 1. If a mix is already active, this plays that mix again.
- **Stop stream or mix** only stops playback. **Mixtree recordings** opens the manager directly. You can also bind previous and next file, previous and next target slot, dummy side and the Recordings page.

Search for “Show timeline” to find the setting or “Show timeline hotkey” to find its binding. The [Animation Editor](editors.md#edit-a-pose) also has its own shortcuts under Controls.

## Arrange the overlay

- **Ctrl + F** finds settings in F5. Choose a result to jump to its row. Sections remember which groups you opened.
- **Appearance → Theme** offers the original StriveLabs look and [48 ImThemes presets](imthemes.md). Open the swatches to search by name or designer, or use Left and Right to cycle. **Restore StriveLabs** returns to the original palette. The theme and your window spacing are saved separately.
- **Appearance → Window spacing → Compact** reduces gaps at the same text size. **Menu size** also scales the text. Narrow windows wrap longer labels and controls.
- **Appearance → Window layout** can undo or redo up to 20 layout changes during a session, including a window reset. Gameplay toggles have their own controls.
- **Timeline → Timeline window → Opacity** adjusts its background separately. Damage and battle version windows have independent size settings.
- In the file browser, **Ctrl + F** filters the folder, **Ctrl + L** edits the path and Backspace goes up. Alt + Left and Alt + Right retrace your steps. Double-click a file or choose it and confirm.

![Theme picker with a search field, light and dark filters and color previews](images/theme-picker.png)

- **Appearance → Font and HUD → Overlay font** accepts TTF and OTF files. Fonts and recordings picked elsewhere are copied into the corresponding StriveLabs folder. Different files with the same name get numbered copies.

## Minimum wall damage

Go to **F5 → Training → Minimum wall damage**. Choose the fighter taking the hit. To practice a combo against P2, change P2.

- **Off** uses normal wall damage. Both sides start here.
- **Fixed** sets a minimum from 0 to 10,000. Type a number and press Enter, or use the arrows to change it by 100. Clear the field and press Enter to turn it off.
- **Random** picks a minimum from 0 to 2,999 when enabled and on each position reset. Each side rolls separately. A value can repeat.

Hits can raise wall damage above the minimum. The number beside **Random** shows the minimum. Turn on **Meters → Wall damage** to see the current value.

![P1 set to Fixed at 1273 and P2 set to Random with a minimum of 1925](images/wall-damage.png)

## Frame bar position

Open **F5 → Frame Bar → Frame bar window → Position**. **Free** lets you drag the bar anywhere. **Centered** keeps it horizontally centered at the height you choose.

**Frame Bar → Folding** controls which stretches to shorten. Each fold takes two columns. Regular cells keep their width.

![Frame bar position set to Centered](images/frame-bar-position.png)

## Frame data and Training

F1 shows startup, active frames and recovery. The frame bar and inputs can each show P1, P2 or both. Folding shortens long stretches. Markers show first-frame actions, hits, gaps, stun and recovery. Leo's Brynhildr Stance attacks count recovery until he can act. Parry and armor windows appear as active frames.

F2 shows hitboxes and hurtboxes. **Meters** covers tension gain, pulse, penalty, burst and wall damage. The damage panel can show either side or both and hide the game's own panel.

**Training** can delay your inputs by up to seven frames or slow the fight. Change the battle version to practice older rules on the next load. The available versions depend on both fighters. Ragna starts at 5.04. With today's script enabled for edited fighters, an edited fighter can retain newer scripts and boxes while the other fighter and shared rules use the selected version.

**Combo Trials** opens saved or downloaded Combo Maker combos with the opponent, version, step list and demonstration. **Record a combo** uses the selected version. **Combo Search** finds and downloads combos for Trials. Character select can remember your previous matchup, colors, stage and music.

The optional `-SLQuickTraining` launch argument requests offline Training with your most recent compatible picks. Remove it to return to normal startup.

## Replay takeover

F6 marks a rewind point. Press F7 or F8 to take over P1 or P2. Repeat to confirm, or use Esc to cancel. On a controller, Right confirms and Left cancels. Stop the same way. With a rewind point set, stopping returns you to that point.

Set **Replay assist** to start the replay a little before your rewind point. F9 plays the lead-in and hands you control at your chosen frame.

The Timeline can pause, step, rewind and record. **Run on replay startup** adds seek points about a second apart. This experimental setting uses about 450 MB of extra memory in replays. Timeline shortcuts can move between marks or step back one frame.

## Online version select

Outside Training and replays, **Ctrl + O** opens the version picker for Park and room matches. Both players need StriveLabs and the same version. Choose a version that contains both characters. Returning to the main menu clears the selection. This build has no two-player online verification.
