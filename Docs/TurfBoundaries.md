# Turf boundaries

A level can draw its turf with spline boundaries. Each boundary is a closed spline actor (`AOpenGolfSurfaceBoundary`)
in the map. The ground inside it becomes its own mesh, with the turf material, blades and physical surface of its kind.

No shipped map uses boundaries today: courses and the [Training range](CourseDesign/training_range.md) are built from
map data. Use this tool to draw a level by hand.

When you edit a boundary, the turf follows within a few seconds. This page explains how to create, resize, stretch,
duplicate and regenerate boundaries. For the turf's look, see the [course turf recipe](CourseTurf.md).

## Before you start

- Open the level and stop Play. It needs one terrain area (`AOpenGolfTerrainArea`) with a terrain definition; save the
  map first. The boundaries are in the Outliner folder `Terrain/Boundaries`.
- Generated ground and grass go to `Generated/TrainingSplines`, beside the map.
- **One level at a time.** The turf field and its materials are the shared ones in `/OpenGolfSavanna/CutTurf`, so
  regenerating one level redraws the field any other boundary level uses. Courses built from map data have their own.
- Regeneration runs a system Python with NumPy and Shapely. On a fresh Windows checkout, install them from the project
  root:

  ```
  python -m pip install --target Saved/TrainingSplinePython numpy shapely
  ```

  To use another Python environment that has both libraries, set `OPEN_GOLF_NUMPY_PYTHON` to its `python`.
- **If the turf assets are missing.** The blade instances and presets for the fairway, tee box and collar come with the
  project. To build them again, run these in the editor's Python console, in this order:

  ```
  py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --materials
  py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --presets
  ```

  Then select any boundary and click **Rebuild Training Surfaces**.

## Kinds

Each boundary has a **Surface Kind**. The kind's tag is set on the boundary actor and on the ground mesh it makes.

| Surface Kind | Tag | Plays as | Notes |
| --- | --- | --- | --- |
| Bunker | `bunker` | sand | The greenside bunker. |
| Fairway Bunker | `bunker_fairway` | sand | |
| Green | `green` | green | |
| Tee Box | `teebox` | fairway | Drawn in the tee colour, with fairway blades. |
| Collar | `collar` | fringe | Follows the standard round each green, unless you draw it by hand. |
| Fairway | `fairway` | fairway | |
| First Cut | `first_cut` | rough | Follows the standard round each fairway, unless you draw it by hand. |
| (none) | `rough` | rough | All detailed ground that no boundary covers. |

- **Overlaps.** Where boundaries overlap, the kind higher in the table wins.
- **Same kind.** Boundaries of the same kind that overlap join into one shape.
- **Clearances.** The fairway always stops 0.5 m short of every bunker and 1 m short of every collar. That space
  becomes first cut.
- **Height.** Only the outline in plan view counts. The height of the points does not matter.

## How the turf follows an edit

These edits each trigger a regeneration:

- moving one or several points;
- adding or deleting points;
- changing a tangent or a point type;
- moving, rotating or scaling the actor, with the gizmo or the Details panel;
- changing **Surface Kind** or **Follow Standard**;
- duplicating, pasting, placing or deleting a boundary;
- Grow Outline and Shrink Outline;
- undo and redo;
- opening the map with turf that doesn't match its boundaries.

**When it starts.** It starts once the edit is finished: you've released the mouse, no editor action is in progress,
and 0.75 s have passed. A run of quick edits therefore regenerates once. It never starts during Play.

**What it rebuilds.**

1. Every ground mesh, which takes about a second.
2. The terrain regions and the turf textures.
3. The blades, but only in the 64 m squares that the edit reached. A small edit takes a few seconds.

All course grass is placed again instead, which takes about 25 s, in these cases:

- the edit reached more than 40% of the detailed area;
- the grass was baked before this feature existed;
- the last regeneration failed or was stopped before it finished;
- a boundary strip preset is in use.

**Progress.** A notification in the lower right shows when a regeneration starts and how it ends, or why it failed.
The Output Log records `OPEN_GOLF_BOUNDARY_REGENERATED` or `OPEN_GOLF_BOUNDARY_REGENERATION_FAILED`. A failed
regeneration isn't retried until you change a boundary again.

**Settings.** Go to **Editor Preferences > Plugins > Open Golf Boundaries**:

- **Auto Regenerate** turns automatic regeneration off. Rebuild Training Surfaces still works.
- **Delay Seconds** sets how long to wait after an edit.

**Which script.** The boundaries belong to the shared course plugin, so the project names the script that redraws the
turf: `RegenerationScript` under `[/Script/OpenGolfCourseEditor.OpenGolfBoundaryEditorSubsystem]` in
`Config/DefaultEditor.ini`, relative to `Plugins`. It is Training's `OpenGolfSavanna/Scripts/TrainingSplines.py`.

## Create a boundary

- **Duplicate.** The easiest way is to duplicate a boundary of the kind you want and reshape the copy. Select it, then
  press Ctrl+D, or hold Alt while you drag the move gizmo.
- **Place a new one.** In the Place Actors panel, search for **Open Golf Surface Boundary** and drag it into the level.
  Then:
  - set its **Surface Kind**;
  - keep **Closed Loop** on;
  - give it at least three points;
  - move it to the `Terrain/Boundaries` folder.
- **Seed from the terrain.** To add any fairway, green, bunker or tee box boundary the map is missing, using the
  terrain regions and the level tee:

  ```
  py "<project>/Plugins/OpenGolfSavanna/Scripts/TrainingSplines.py" --seed
  ```

## Reshape a boundary

Select the boundary, then click a point in the viewport.

- **Move points.** Drag them with the move gizmo. Ctrl-click to select several points and move them together.
- **Add a point.** Right-click the spline and choose **Add Spline Point Here**, or hold Alt while you drag a point.
- **Delete a point.** Select it and press Delete.
- **Curves.** Drag a point's tangent handles to change the curve on either side of it.
- **Point type.** Right-click a point and choose a type under **Spline Point Type**. **Linear** gives sharp corners,
  which suits a tee box.

## Resize, stretch and rotate

- **Resize.** Use the scale gizmo (R) with uniform scale, or set the same X and Y scale under Details > Transform.
  Scaling works about the actor's pivot. A seeded boundary's pivot is at the centre of its points.
- **Stretch.** Scale X or Y on its own.
- **Rotate.** Use the rotate gizmo (E) about Z.
- **Grow or shrink evenly.** Under Details > Boundary > Resize, click **Grow Outline** or **Shrink Outline**.
  - Every point moves **Grow By M** (0.5 m by default) square to the outline.
  - Scaling a large shape moves its edges further than scaling a small one. Grow and Shrink widen or narrow every edge
    by the same distance.
  - Each click is one undo step.

## Duplicate

| You duplicate | What the turf does |
| --- | --- |
| Fairway | An overlapping copy joins the fairway. A separate copy becomes a second fairway, `Fairway2`, with its own first cut, `Boundary_FirstCut2`. |
| Green | The copy becomes a second green with its own collar, `Boundary_Collar2`, and its own `Green2` and `Fringe2` regions. |
| Fairway Bunker, Bunker | The copy becomes another sand region (`Bunker2`, `GreensideBunker2`). The fairway keeps 0.5 m clear of it, and the collar 1.5 m. |
| Tee Box | The copy becomes another tee box. |
| Collar, First Cut | The copy is a hand-drawn ring, because it has moved. It replaces the standard ring of each green or fairway it overlaps. |

**Deleting.**

- The map always needs at least one fairway, green, fairway bunker and greenside bunker. Deleting the last one fails
  with a message; undo the delete.
- If a collar or first cut follows the standard but has no green or fairway left to ring, it builds nothing and the
  Output Log names it. Delete it.

## Collar and first cut

- **The standard.** While a collar or first cut follows the map building standard, every regeneration redraws it
  around its green or stretch of fairway. These are the standard's widths:

  | Ring | Width |
  | --- | --- |
  | Collar | 2 m wide, narrowing to stay 1.5 m from sand and tee boxes, but never below 0.5 m. |
  | First cut | 1.5 m wide. It also fills the approach strip up to the collar. |

- **Drawn by hand.** Move, scale, reshape or grow a ring and it keeps your shape from then on.
- **Undo.** Undoing the hand edit makes the ring follow the standard again.
- **Reset To Standard** makes a hand-drawn ring follow the standard again. The ring is redrawn at once.
- **Follow Standard.** Clear it to keep a ring exactly as it is.

## Undo and redo

Ctrl+Z and Ctrl+Y restore the boundary, and the turf regenerates to match it. The regeneration itself isn't an undo
step.

## Saving

- **What is saved straight away.** A regeneration saves the ground meshes, the terrain definition and the turf
  textures.
- **What you save.** The map stays unsaved (its tab shows an asterisk). Save it to keep the edit.
- **Closing without saving.** If you close the map without saving, the terrain definition no longer matches the
  boundaries. The turf regenerates the next time you open the map.
- **Cleanup.** After you save the map, generated ground and grass folders that nothing uses are removed. A folder
  still loaded in the editor is kept until you restart the editor.
- **Backups.** Automatic regeneration makes no backup. Rebuild Training Surfaces makes one.

## Rebuild Training Surfaces

**Rebuild Training Surfaces** is in the Details panel of any boundary. Once no edit is under way and the delay has
passed, it runs a full rebuild:

1. It backs up the map and terrain definition to `Saved/TerrainBackups`.
2. It adds a tee box on the level tee if the map has none.
3. It rebuilds all the ground.
4. It places and bakes all course grass.
5. It saves the map.

Use it after changing turf presets or blade materials, or whenever the turf looks wrong. The Output Log shows
`OPEN_GOLF_COURSE_GRASS_COMPLETE` when it finishes.

You can also run the same scripts from the editor's Python console:

```
py "<project>/Plugins/OpenGolfSavanna/Scripts/TrainingSplines.py"           # full rebuild
py "<project>/Plugins/OpenGolfSavanna/Scripts/TrainingSplines.py" --auto    # what an edit runs
```

## Tee box

- **Ground.** A tee box is ground of its own: tag `teebox`, drawn in the tee colour, with fairway blades. It
  plays as fairway.
- **Collar.** The collar keeps 1.5 m clear of every tee box.
- **Levelled ground.** The levelled ground under the tee is set by **Level Tee Center M** and **Level Tee Half Size M**
  in the terrain definition. Moving the tee box changes the turf only, not that ground. Move the levelled ground
  separately if you need to.

## Water bodies

A pond is a water body (`AOpenGolfWaterBody`): a closed spline like a boundary, in the Outliner folder `Water`,
labelled `Water_<Descriptor>`. A water body is not a kind. The ground under it keeps
its kind, and the body carves its bed into it.

- **Create.** Place an `OpenGolfWaterBody` and shape its outline as you would a boundary's. Then press **Fit Level To
  Banks** in its Details: the surface goes `FreeboardCm` (8 cm) under the lowest point of the bank.
- **Reshape.** Edit the spline and the surface follows at once. The bed is carved into the terrain, and the turf
  regenerates as after a boundary edit.
  - The bed is `BedDepthCm` deep, reached `BankWidthCm` in from the edge.
  - Press **Fit Level To Banks** again if the bank under the new outline is lower.
- **The water fills its hole.** The outline is the penalty line and where the water starts. The water fills all the
  ground below its level that joins up with it, so the water's edge is wherever the level meets the ground, not the
  spline. Drawing the outline smaller than the hole still fills the whole hole.
  - The fill never runs more than **Spill Limit** (`SpillLimitCm`, 10 m) past the outline. If it reaches that far, the
    bank is too low somewhere: the log names the spot. Press **Fit Level To Banks**, raise the bank there, or widen the
    limit.
  - If no ground is below the level, there is no water, and the log says so. Carve the bed or lower the level.
  - The water runs a metre on under the bank, so the terrain draws the shoreline.
- **Unreal's Water plugin draws it.** Rebuilding the body fits a plugin lake to each stretch of water, labelled
  `<Body>_Lake<N>` under the body, and sizes the level's one Water Zone to all its water. Don't edit the lakes: the
  body remakes them. Their look is `MI_GolfPond`; a body's **Water Material** can replace it. See
  [Water](Architecture.md#water) for who does what.
- **In the water.** Only a ball in the water takes the penalty: one that plunged in, or came to rest with any part of
  it under the surface, even past the outline. A ball at rest dry inside the outline, on the bank or a dry bed, is
  played as it lies.
- **Under the surface.** Any camera below the level, the editor viewport included, sees the plugin's underwater view:
  haze that deepens with depth and the surface from below. The shot camera never follows the ball under.
- **Waves follow the wind.** With no wind the water is flat and still; with wind, small waves run downwind.
- **Keep the outline simple.** An outline that crosses itself logs a warning and fills wrongly; untangle its points.
- **The bank.** Enable **Natural Bank** on a water body to carry the adjacent turf to the water. The turf treats
  that water as play, so rough grass and its blades surround it, and the blades by the edge grow a little longer.
  A boundary level draws a 1.5 m first-cut ring around ponds with this setting off.
  - **Bank face.** **Bank Slope Width Cm** (Details > Water > Shore) gives a natural bank a bare face, as round a
    maintained course pond. The turf rolls over a short lip and the face falls from it, curving inward: steepest just
    under the lip, easing out where it meets the water. The width is the face's run from the waterline to the turf
    where the bank is lowest, which is the freeboard. Taller banks run further and stand steeper. At the outline the
    face stands between **Bank Face Min Cm** and **Bank Face Max Cm** over the water, wandering along the edge, so the
    waterline wanders a little inside it. Past the face's foot, 5 cm under the water, the bank falls away again to the
    bed. The soil covers the face up to the lip. The face replaces the cut, and the ground across it is built in rows a
    few centimetres apart, with a fine grid down to the bed, so the curve and the bowl are drawn rather than smoothed
    over. Fit Level To Banks fits the ground as designed, and the face is laid from that level.
  - **The cut.** **Lip Width Cm** (Details > Water > Bed) carves a steep cut that wide, in from the outline, down to
    10 cm under the surface. The freeboard stands above the water as a soil face, so a freeboard of 20 cm gives a
    20 cm cut. Press **Fit Level To Banks** after changing the freeboard. The ground round a cut is built finer, so the
    cut is drawn rather than smoothed over.
  - **Soil under the blades.** **Shore Min Width Cm** and **Shore Max Width Cm** (Details > Water > Shore) let the
    soil show that far out from the outline, wandering between the two, and keep the grass back by as much.
  - **Look.** The soil is a plain colour broken up by noise, with no texture to repeat. It is dry above the water,
    wet, dark and glossy within a few centimetres of it, stained green-grey at the waterline, and turns to dark silt
    with depth under it. Tune it on `MI_TurfRough`, parameter group Shore.
  - **Natural bank profile.** Courses' lakes use `training_shore.NATURAL_BANK`: a 16 cm freeboard, a 1.95 m deep bed
    and a 17 cm face, about 52° under the lip and 32° at the water, standing 2–7 cm over the water at the outline, with
    its soil edge wandering by up to 4 cm. Their water is `MI_TrainingPond`.
  - **Setup.** `py ".../ApplyTrainingShore.py"` builds the shared shore material and the pond water; run it again after
    changing either in `training_shore.py`. For a course, `ApplyCourseWater.py --course <Course>` gives its lakes the
    bank and the water. On a boundary level, call `training_shore.apply_natural_bank(body)` on a water body, then
    rebuild its terrain and water.

A full rebuild (`TrainingSplines.py`) carves the beds before it fills the water. On a course map, which has no
boundaries to regenerate, run `Plugins/OpenGolfCourse/Scripts/RebuildWater.py --map <map>` after changing the ground: it
refills every body, fits its lakes and zone, and saves the map. The plugin builds lake meshes only in the editor, so a
map whose water was never rebuilt there plays its water's physics but draws none, and warns at play.

## Troubleshooting

| Message or symptom | What to do |
| --- | --- |
| `The level needs at least one ... boundary` | Undo the delete, or duplicate a boundary of that kind. |
| `Boundary_...: invalid outline (Self-intersection ...)` | The outline crosses itself. Move the points apart until it doesn't. |
| `...: its boundary crosses ...; keep it inside or apart` | Two regions partly overlap. For example, a green poking out of its hand-drawn collar. Keep one inside the other, or apart. |
| `...: the other boundaries cover it completely` | A higher kind hides this one entirely. Move one of them. |
| `Training turf assets are missing` | Run the first-time steps under [Before you start](#before-you-start). |
| `A grass bake is pending` | Wait for the running bake to finish. |
| `No module named 'shapely'` | Install it as shown under [Before you start](#before-you-start). |
| The turf doesn't follow edits | Check that Play is stopped and that **Auto Regenerate** is on, then read the notification and the Output Log. |
