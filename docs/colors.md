# Colors and effects

[StriveLabs](../README.md) · [Training](training.md) · [Poses and scripts](editors.md)

Enter Training with the fighter and color you want. Press **Ctrl + Alt + E**. Check the fighter, costume, color and project at the top before you save or reset anything.

| Goal | Action |
| --- | --- |
| Keep your edits in Training | **Save** or **Ctrl + S** |
| Share a recolor someone can edit | **Save & share → Export recolor** |
| Export the textures as images | **Save & share → Export textures** |
| Use your edits outside Training | **Bake** and review which files will change |
| Return one color's effects to their starting values | **Effects → Reset all effects…** |
| Share Dead Spike settings for one Ragna color in Training | **Bake → Dead Spike → Export profile** |
| Remove a managed bake | **Bake → Unbake** on the matching row, then restart |

## Edit a color

Select Body, Weapon or another part. **Regions** shows lit colors on the left and shadows on the right. **Material colors**, **Material numbers** and **Material pictures** cover parameters such as outlines and glows. Pick a spot on the fighter to identify the part. **What draws this** shows the material. **Show files on hover** identifies the game file and the package supplying it.

**Effects** can follow the current move. Pin a move or recent effects, search by name or use **Pick effect** on screen. Holding the fight keeps effects visible for inspection. **Edited only** filters the list. **Expand all** and **Collapse all** work across groups.

- Hold Shift over a swatch to preview its tint. **Multi** edits several swatches together. **Replace range**, **Keep whites** and **Keep blacks** narrow the change.
- **Links** stores groups of regions, materials and effect swatches for that color. **Keep shading** preserves relative shades. **Hold to compare** can show the original, last save or values from before the edit.
- For Ragna's Dead Spike, **Apply to all four** changes the four startup colors together. The flash, materials and hit effects have separate controls.
- **Ctrl + Z** undoes an edit and **Ctrl + Y** redoes it. With pending changes on several colors, **Save all** lists the affected colors before it saves.

Part coverage varies by costume. Axl's second costume hair gradient, Dizzy's second costume pattern and Unika's Thunderseal have no dedicated tab.

## Reset effects

1. Open **Effects → Reset all effects…** on the color you want.
2. Check the confirmation. For Color 7, choose **Reset Color 7 effects**. This includes collapsed groups and moves that have yet to play.
3. Replay the move. Use **Undo** to reverse the reset in one step or **Save** to keep it.

The reset covers that color's effect palette, emitters and effect materials. It leaves the outfit, paint, other slots and existing bakes alone. To recover after saving or restarting, open **Reset all effects… → Restore previous effects…**, choose **Restore effects**, then **Save**. The backup belongs to the project, fighter, costume and color. Another reset can replace it.

To reset just one move, filter the list or pin the move, then choose **Reset matches…**. Review the affected edits. Shared materials start unchecked when StriveLabs knows another result uses them. Moves that haven't loaded can also use those materials.

Under **Save & share**, **Reset Body** leaves paint, weapons and effects alone. **Reset whole color** clears outfit, weapon, paint and effects for that color. Loading a palette, importing a recolor or copying to another color replaces the destination's saved edits. **Restore previous color…** brings back its most recent backup.

## Bake a color

**Save** keeps Training edits. **Bake** builds a pak and matching signature in `ue4ss/StriveLabs_colors/baked/`. The original game packages stay intact.

- **Bake Color 7** writes files specific to that color. **More colors…** does the same for the slots you select. Shared edits stay in Training. If every change uses shared files, there is no new color-only pak.
- **Include shared files…** opens a separate review. Confirming **Bake across colors** can change effects or weapon skins on every color using those files. Some files are shared between fighters.
- An **All colors** row and a numbered color row are separate. An existing shared bake can keep affecting other colors after you save a new color-only bake. Managed bakes remain active across projects.

For example, an effect edited on Ragna Color 9 may use a Dead Spike material shared with Colors 1 and 7. The shared bake can change all three. A color-only bake skips the shared material. It cannot turn that material into a private copy for Color 9.

Follow the bake result for when to reload or restart. Rebuild older bakes after a game update. The game can keep assets in memory until the next launch.

### Rebaking over an old color

If an older StriveLabs bake is supplying a material, the editor checks the mounted packages beneath it for a matching pair of original files. A compatible mod underneath can supply the pair. If the source is missing, split between packages or ambiguous, the bake stops and identifies the problem. Use **Files** to check the packages in the message. This check leaves standalone paks in `~mods` alone.

### Dead Spike in Training

1. Use Ragna's default costume in Training against a different fighter. Save the edits for the color you want.
2. Under **Bake → Dead Spike**, choose **Export profile**. This writes a new `.slfx` file under `ue4ss/StriveLabs_colors/export/`. Share that file with someone using a build that supports these profiles.
3. On the matching color, choose **Try profile...** and select the file. Play Dead Spike to load its effects. Check the count of matched settings.
4. **Stop preview** restores the prior live values. Switching colors or projects, beginning an edit or leaving Training also ends the preview. Already spawned particles can take a moment to disappear.

This temporary preview covers recognized Dead Spike emitters, materials and tints. It leaves saved edits and installed paks alone. It turns off in Ragna mirrors because both fighters can use the same effect definitions. A standalone shared bake can still affect every color that uses those files.

### Why a reset can still look different

Check the **Bake** list for the numbered color and **All colors**. **Unbake** takes effect after a restart. **Undo unbake** cancels a pending removal before then. **Unbake shared…** targets the whole shared bake, including changes contributed by other slots.

A standalone pak installed under `RED/Content/Paks/~mods/` on Steam is independent, even if its name matches a managed bake. Reset and Unbake leave that copy alone. Check the package reported for the asset if the change persists.

## Share or import

- **Playable mod**. Share the matching `.pak` and `.sig` together. Review any separate All colors pair first so the recipient knows which other slots it affects.
- **Editable color**. Export a recolor as an STPL file. With pending edits, the button reads **Save & export**. Import recolor previews the destination before replacement.
- **Images**. Export textures writes available lit and shadow PNGs. The alpha folder has PNG and TGA copies retaining the alpha channel. Some material and effect values export as text. The result covers the available parts and can omit effects that have separate textures or parameters.
- **Import textures**. Select PNG, BMP, TIF, TIFF, `effects.txt` or `*_material_colors.txt` files. Select across folders, then choose **Review** to check the list before import.

Outside a project, Training edits live under `ue4ss/StriveLabs_colors/saved/`. Palettes and exports live under `recolors/` in the same parent folder. Projects keep separate color workspaces.
