# Map building standard

The owner set this standard on 2026-12-01: every course map is built like Training. It covers:
- the bundled Savanna Range, `L_SavannaRange`, called Training below because it was the Training map then;
- the [Training range](training_range.md), `L_TrainingRange`;
- every downloadable course, starting with Hunter Ranch.

Training is the reference. Its hole is hand-designed (`Plugins/OpenGolfSavanna/Scripts/savanna_hole.py`). A course
imported from map data gets the same surroundings through `course_layout.clean_regions`.

The owner's `golf-course-designer` skill points here. It lives in the owner's user-level Claude and Codex skill
folders, not in the project. The turf look itself is in the [course turf recipe](../CourseTurf.md).

## Rules

1. **Map data is kept.** Greens, bunkers, tees, cups and lakes stay where the author's map and corrections put them.
   Surfaces the standard adds give way to mapped features, never the reverse.
2. **Every green gets a fringe ring.** The ring is 2 m wide, as on Training. Beside a mapped bunker or tee that is too
   close, it narrows to keep its clearance, but never below 0.5 m.
3. **The fairway stops short of the fringe.** It ends 1 m before the ring, as on Training. The strip between shows as
   first cut and plays as rough. A fairway that runs all round a green meets the fringe directly, because the terrain
   fills a hole with whatever nests inside it.
4. **Draw order.** Regions are drawn fairway, tee, fringe, green, bunker, and later regions win. Outlines are either
   apart or nested, never crossing.
5. **Tees are finely cut, with no first cut round them and no blades on them,** as on Training.
   - Tees get their own surface preset, `DA_<Course>_TurfTee`, which plays as fairway.
   - Its material draws the Tee cut over the whole pad, through a tee box that covers everything.
   - It sets `bKeepVegetationOff`, so every blade keeps off tee pads as it keeps off Training's tee box.
   - Tees are not a field channel.

   See [Hunter Ranch turf, Tees](hunter_ranch_turf.md#3-tees).
6. **Turf.** The turf follows the [course turf recipe](../CourseTurf.md):
   - the fairway is mown in 3.2 m passes along each hole's tee-to-cup line;
   - a 1.5 m first cut;
   - the Primary rough;
   - edge overlap on the folded grass.
   - **Never mow lines on rough.**

   Each course names its turf surface presets and mowing collection in its site recipe's `turf` block, so every
   `build_course.py` rebuild keeps them.
7. **Course field.** A full course uses one uncompressed 4096 × 4096 field, baked with `turf_mask.py --size 4096 4096`.
   Re-bake it after any outline change. The target is p95 ≤ 1.5 cm along every outline and the first cut's line. The
   measured accuracy is in [Hunter Ranch turf](hunter_ranch_turf.md#field-accuracy).
8. **Blades.**
   - Every map bakes its blades into the map. Training keeps its own placement; a course built in squares uses
     `ApplyCourseTurf.py --blades`, one actor per 64 m ground square (decided 2026-12-03, instead of runtime
     placement).
   - `ApplyCourseTurf.py --preview-hole N` is an optional review tool that saves one hole's blades in the map. Take them
     out with `--remove-preview` before the map is committed.
   - Each preset stays under 100,000 tiles.
9. **Names.** Every asset, folder and actor follows [Content naming](../ContentNaming.md). Never use "draft" or
   "Coastal".
10. **Generated ground is not edited by hand.**
    - Change outlines in the Course Designer, saved as corrections.
    - Change looks through surface presets.
    - Change mesh build settings in the builder.

    See [Editing the generated ground](course_designer.md#editing-the-generated-ground).
11. **Tee sets.** Every course has four tee sets: **Black (the tips), Blue, White and Red**, in order of distance
    (decided 2026-12-18). The recipe fills them from the club's card by rank and leaves out extra card sets such as
    Combo or Gold. Mapped tee boxes carry the same colours, `tee=black` at the back to `tee=red` at the front, so
    each set stands in its own box. See [the recipe](course_designer.md).

## Numbers

`Plugins/OpenGolfCourse/Scripts/test_map_building_standard.py` checks every row against the code. It also checks that
the rows marked Training equal `savanna_hole.py`.

| Rule | Standard | Code | Value |
| --- | --- | --- | --- |
| Fringe ring width | 2 m | `course_layout.FRINGE_WIDTH_M` | `2.0` |
| Fairway gap before the fringe (Training) | 1 m | `course_layout.FAIRWAY_FRINGE_GAP_M` | `1.0` |
| Fringe clearance from bunkers and tees (Training) | 1.5 m | `course_layout.FRINGE_CLEARANCE_M` | `1.5` |
| Narrowest fringe | 0.5 m | `course_layout.FRINGE_MIN_WIDTH_M` | `0.5` |
| Clearance between other surface edges | 0.5 m | `course_layout.GAP_M` | `0.5` |
| Bunker or tee clearance from a green | 1.1 m | `course_layout.PEER_GAP_M` | `1.1` |
| Cup distance inside the green edge | 4 m | `course_layout.CUP_EDGE_M` | `4.0` |
| Fringe ground detail spacing | 0.5 m | `build_course.SPACING_M['fringe']` | `0.5` |

## Building a course map

1. **Prepare.** Run `python3 Plugins/OpenGolfCourse/Scripts/prepare_course_site.py <site recipe> <source folder>`. It
   works offline once its downloads are cached. It writes `source_layout.json` with the fringe rings. Back up the
   source folder first, to `Saved/CourseDesign/Backups/`.
2. **Review.** Run `review_course_layout.py` on the source folder. Check that each tee is on a tee pad and each cup is
   on a flat green. Look from tee toward green and check a known landmark on each side against the aerial.
3. **Build.** Run `build_course.py` in the editor. The rules for that run:
   - use one editor only, and check the process list first;
   - back up and empty the course's content folder first.

   After the map saves, the build copies `source_layout.json` and `source.geojson` to
   `Assets/Data/CourseDesign/<Course>/` (log marker `COURSE_LAYOUT_SNAPSHOT`). Commit them with the map: the release
   workflows publish that layout beside the course pack, as the Open Database License requires.
4. **Field.** Bake it in a shell with `python3 Plugins/OpenGolfSavanna/Scripts/course_turf.py bake <Course>` (4096²,
   from the layout as built, with the author's corrections).
5. **Turf.**
   - In the editor, run `ApplyCourseTurf.py --course <Course>`. It imports the field and makes the course's own
     material instances and surface presets under `/<Course>/Turf`.
   - List the presets in the site recipe's `turf` block.
   - Prepare and build again, so the ground squares take them.
   - **Blades.** After that last build, run `ApplyCourseTurf.py --course <Course> --blades`. Every full build makes a
     new map without blades, so run it again after any rebuild, and after a Course Designer edit. A headless run must
     wait a few editor ticks after `load_level`, or the bake finds no ground and fails.

   The [course turf recipe](../CourseTurf.md#a-course-built-in-squares) has the details.
6. **Validate.**
   - Run the recipe's [Validate](../CourseTurf.md#validate) checks: captures, shimmer and GPU time.
   - Run the course's Unreal tests.
   - Record the results in [Phase status](../PhasesStatus.md).
7. **Release.** A downloadable course ships through the release workflows, which cook, check and publish its pack;
   see [Course packs](../Releases.md#course-packs).

## Where each map stands · 2026-12-03

- **Training (`L_SavannaRange`)** is the reference. The [Training range](training_range.md) that replaced it as the
  Training map (2026-12-16) follows Campestre's version of the standard.
- **Hunter Ranch.**
  - Its layout was prepared with fringe rings on 2026-12-01:
    - 25 rings with about 3,900 m² of fringe;
    - 21 approach fairways now stop 1 m short;
    - two rings narrow to 0.5 m beside close bunkers;
    - greens, bunkers, tees and cups are unchanged.
  - The Unreal course was rebuilt from that layout the same day, and every `UOpenGolf.Course` test passes on it.
  - The Training ground look was applied to the whole course the same day, and the owner accepted its colours.
  - Blades were placed on hole 1 as an editor preview for the owner's look, then removed at the owner's request.
  - On 2026-12-03 blades were baked over the whole course with `ApplyCourseTurf.py --blades`: 4.43 million blades in
    175 square actors. `UOpenGolf.Course.Terrain.CourseTurf` tests the bake. Captures, shimmer and GPU time are next.
  - See the [Hunter Ranch turf rollout](hunter_ranch_turf.md#rollout).
