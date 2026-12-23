# Club Campestre San Jose: OpenStreetMap mapping checklist

Made from the prepared layout with `Plugins/OpenGolfCourse/Scripts/mapping_kit.py`. The list of shapes under each hole
is written by hand. Map a hole in iD, save it as a local edit in `edits/` beside this file (below), then prepare the site again:
the next build uses it. Tick each hole as you save it.

## Before you start

1. Sign in at openstreetmap.org. Each link below opens the iD editor on that spot over **Esri World Imagery**. If a
   spot is blurry or cloudy, switch to **Bing** in the Background panel (keyboard `B`).
2. Load the helper layer: open the **Map Data** panel (the stacked-layers button on the right), find
   **Custom Map Data**, click its `…` button and choose
   `Assets/Data/CourseDesign/CampestreSanJose/mapping/helpers.geojson` in your checkout.
   It shows each hole's line of play, the tees where the game puts them now (`H8 White (now)`), the cups, and the
   estimated surfaces (outlined; marked "do not trace"). It is only there to help you find each hole. It is never
   uploaded.
3. **Trace from the Esri or Bing imagery only.** Never trace from Google Maps or your screenshots: their licence does
   not allow it.

## What to draw

Draw each shape as an area (keyboard `3`), click around its edge, and finish on the first point. Then pick the preset:

| Shape | iD preset | Tags it sets |
| --- | --- | --- |
| Green | Putting Green | `golf=green` (add `landuse=grass` if iD doesn't) |
| Bunker | Sand Trap | `golf=bunker` + `surface=sand`, plus `bunker_type=fairway_bunker` or `greenside_bunker` (the game reads `golf=bunker`) |
| Tee box | Tee Box | `golf=tee`, plus `tee=<colour>` (see below) |
| Fairway | Fairway | `golf=fairway` |
| Rough | Rough | `golf=rough` |
| Lake fix | (drag the existing lake's points) | keep `golf=water_hazard` + `natural=water` |

- **Tee boxes:** draw each separate box (each mown pad) as its own area. Tag it with the game's tee colours, back to
  front: `tee=black`, `tee=blue`, `tee=white`, `tee=red`, or `tee=blue;white` for a box two sets share, as on hole 1.
  The card's Gold set is not used. A tagged box holds its sets even when it stands off the line of play; an untagged
  box gets the set whose yardage it fits. Every hole helps; the ones with review notes about tees matter most.
- **Rough (every hole):** draw one area round each hole's grass, along the line where the grass meets the desert, as
  on holes 2 and 3. The game makes it the hole's grass, with the desert right outside it and a crisp edge between them.
  A hole without one keeps the automatic 12 m band round every surface, which fades into the desert and looks soft
  (hole 1 now); the review flags it. Take in the fairway and green. Tee boxes out in the desert can stay outside it:
  they become grass islands. Where the desert meets a bunker, end the rough at the bunker or draw it across it: a
  bunker within 3 m of the rough's edge gets grass up to the sand on the hole's side and the desert right behind it.
  Grass you draw behind a bunker is kept when it is at least 0.5 m wide.
- **Rough or grass inside a bunker:** leave it out. The game builds anything inside a bunker as sand.
- **A fairway of several rings** (a multipolygon) keeps its tags on the relation, never on the outer way.
- **Bunkers:** one area per bunker. A bunker with lobes is one area; two bunkers separated by grass are two.
- **Don't draw** hole lines (`golf=hole`). The game uses its own lines of play.

## Save the edits locally

Don't upload from here. In iD, click **Save**, then **Download osmChange file** at the bottom of the upload panel.
Name it after the hole, `hole_NN.osc` (`hole_04.osc`), and put it in the `edits` folder beside this checklist. The
site recipe's `osm_edits` applies every file there, in name order, each time the site is prepared. Keep each file:
it is the only copy of that work. Before the next hole, undo that hole's edits (or reload iD and decline to restore
them), so each file holds one hole.

If you upload the holes to OpenStreetMap later, use a changeset comment like
`Club Campestre San José: add greens, bunkers and tee boxes, retag the hole 5 fairway`, with the source
`Esri World Imagery` (or `Bing aerial imagery`). Then remove the uploaded files from `edits/` and fetch the map
again (move `Saved/CourseDesign/CampestreSanJose/source.osm` aside before preparing).

## Holes

### Hole 1 · par 4 · 444 yd

- [ ] Green; greenside bunkers (the Y-shaped cluster and its neighbours); the fairway bunker at the landing area; tee boxes; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=18.00/23.039334/-109.7131175&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.040098/-109.71483&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.038567/-109.7114027&background=EsriWorldImagery)
- Still to map: the rough outline. `hole_01.osc` holds only the grass island inside the greenside bunker, so the
  hole keeps the soft automatic band.
- Review notes now: none

### Hole 2 · par 3 · 179 yd

- [ ] Green; the scalloped bunkers along the north side and the round ones around the green; tee boxes; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=19.00/23.0390515/-109.711055&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.039278/-109.711815&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0388182/-109.7103073&background=EsriWorldImagery)
- Review notes now: none

### Hole 3 · par 4 · 409 yd

- [ ] Greenside bunkers (heart- and Y-shaped); fairway bunkers; tee boxes; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=18.00/23.039872/-109.710829&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.039173/-109.709177&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.040579/-109.712525&background=EsriWorldImagery)
- Review notes now: White tee 22 m off the line of play

### Hole 4 · par 5 · 553 yd

- [ ] Greenside bunkers; the fairway bunkers along the hole; tee boxes; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=18.00/23.043507/-109.711089&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.041336/-109.711602&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0456743/-109.7105937&background=EsriWorldImagery)
- Review notes now: Blue tee 23 m off the line of play

### Hole 5 · par 4 · 343 yd

- [ ] **Don't draw a new fairway.** The big area tagged *Tee Box* over this fairway (way 1057791189, 15,000 m²) is the fairway: check that it covers the fairway, then change its preset to *Fairway*. Then trace the real tee boxes (three ovals behind the fairway and the small forward one at its tip); the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=18.00/23.048073/-109.7106665&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.047112/-109.70957&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0489788/-109.7117147&background=EsriWorldImagery)
- Review notes now: none

### Hole 6 · par 3 · 170 yd

- [ ] Bunkers on the green's south side; tee boxes; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=19.00/23.0503885/-109.710698&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.050698/-109.711379&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0500959/-109.7100084&background=EsriWorldImagery)
- Review notes now: Black tee has no level ground within 25 m; Black tee slope 23.4 %

### Hole 7 · par 5 · 541 yd

- [ ] Greenside and fairway bunkers; tee boxes; check the lake in front of the green against the imagery; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=18.00/23.0483915/-109.710012&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.050094/-109.711208&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0466788/-109.7087909&background=EsriWorldImagery)
- Review notes now: Blue tee has no level ground within 25 m; Blue tee slope 22.4 %; White tee 23 m off the line of play

### Hole 8 · par 4 · 350 yd

- [ ] Greenside bunkers and the fairway bunker; tee boxes; check both lakes' shores; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=18.00/23.0445335/-109.712529&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.045814/-109.711818&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0432718/-109.7132296&background=EsriWorldImagery)
- Review notes now: Red tee 21 m off the line of play

### Hole 9 · par 3 · 228 yd

- [ ] Tee boxes (back ovals and the forward one north-west of the lake); check the lake's shore; check the bunkers; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=19.00/23.0433665/-109.7146765&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.043917/-109.713852&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0429328/-109.7155294&background=EsriWorldImagery)
- Review notes now: cup slope 2.7 % with 2.5 m to the edge

### Hole 10 · par 4 · 400 yd

- [ ] Check that the 3 mapped bunkers match; tee boxes; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=18.00/23.040219/-109.7164415&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.040862/-109.714883&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0395793/-109.7179094&background=EsriWorldImagery)
- Review notes now: cup slope 3.7 % with 5.4 m to the edge

### Hole 11 · par 3 · 216 yd

- [ ] Look for bunkers (none are mapped); tee boxes; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=19.00/23.0388485/-109.718384&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.039593/-109.718911&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0381445/-109.7178674&background=EsriWorldImagery)
- Review notes now: none

### Hole 12 · par 4 · 461 yd

- [ ] Check the mapped bunker matches; tee boxes; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=18.00/23.037804/-109.715496&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.037921/-109.717211&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0376906/-109.7137856&background=EsriWorldImagery)
- Review notes now: none

### Hole 13 · par 5 · 565 yd

- [ ] Check the 5 mapped bunkers match; tee boxes; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=18.00/23.037357/-109.7156385&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0372/-109.713122&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0375079/-109.7181941&background=EsriWorldImagery)
- Review notes now: none

### Hole 14 · par 4 · 422 yd

- [ ] Check the 3 mapped bunkers match; tee boxes; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=18.00/23.0356325/-109.719748&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.03697/-109.718902&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.034282/-109.7206205&background=EsriWorldImagery)
- Review notes now: none

### Hole 15 · par 3 · 193 yd

- [ ] Check the 2 mapped bunkers and the lake shore by the forward tees; tee boxes; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=19.00/23.034516/-109.721328&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.033817/-109.720924&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0352178/-109.7217315&background=EsriWorldImagery)
- Review notes now: none

### Hole 16 · par 4 · 464 yd

- [ ] Check the 3 mapped bunkers match; tee boxes; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=18.00/23.03814/-109.722522&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.03636/-109.721807&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0399649/-109.7232372&background=EsriWorldImagery)
- Review notes now: none

### Hole 17 · par 5 · 606 yd

- [ ] Check the mapped bunker matches; tee boxes; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=18.00/23.0404265/-109.7208695&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.04038/-109.72359&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0404288/-109.7181111&background=EsriWorldImagery)
- Review notes now: none

### Hole 18 · par 4 · 422 yd

- [ ] Tee boxes; check the 2 mapped bunkers match; the rough outline.
- Open in iD: [whole hole](https://www.openstreetmap.org/edit?editor=id#map=18.00/23.0412305/-109.716702&background=EsriWorldImagery) · [tees](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.040918/-109.718552&background=EsriWorldImagery) · [green](https://www.openstreetmap.org/edit?editor=id#map=20.00/23.0415698/-109.7148136&background=EsriWorldImagery)
- Review notes now: Black tee has no level ground within 25 m; Black tee slope 9.0 %
