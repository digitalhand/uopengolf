# Manual QGIS and Blender workflow (archived)

> **Superseded.** Build courses with the [Course Designer](course_designer.md). It downloads the elevation and map data,
> reviews the layout and builds the playable map. This page condenses a manual walkthrough of Hunter Ranch written on
> 13 November 2026, before the Course Designer existed. It was never run from end to end. Hunter Ranch itself was built
> by the Course Designer.

Keep it for three things the Course Designer does not teach: where to find source data for a new course, how to check a
scorecard against the map, and how to hand geographic terrain to Blender.

- [Sources](#sources)
- [Scorecard and tees](#scorecard-and-tees)
- [Source records](#source-records)
- [Terrain in QGIS](#terrain-in-qgis)
- [Ground from raw LiDAR](#ground-from-raw-lidar)
- [Trace a layout](#trace-a-layout)
- [Coordinates](#coordinates)
- [Height images and FBX](#height-images-and-fbx)
- [Reading list](#reading-list)

## Sources

| Source | Use |
| --- | --- |
| The club's own site and scorecard | Course identity, pars and yardages. Read the card's image yourself; don't take an aggregator's numbers |
| [USGS LidarExplorer](https://www.usgs.gov/tools/lidarexplorer) and [The National Map](https://apps.nationalmap.gov/downloader/) | US elevation: footprints, metadata and downloads. [3DEP products](https://www.usgs.gov/3d-elevation-program/about-3dep-products-services) explains the product types |
| [USGS NAIP archive](https://www.usgs.gov/centers/eros/science/usgs-eros-archive-aerial-photography-national-agriculture-imagery-program-naip) | US orthophotos to check positions against |
| National or regional mapping agencies, and [OpenTopography](https://opentopography.org/) | Elevation outside the US. For Mexico the project uses INEGI's 1.5 m terrain tiles ([Campestre](campestre_san_jose.md)) |
| [OpenStreetMap](https://www.openstreetmap.org/copyright) | Course outlines, under the ODbL: attribution and share-alike |

- **Prefer a ground DEM of about 1 m.** A surface model includes trees and roofs, which must not become playable ground.
- **Check the metadata,** not the file name: dates, horizontal CRS, vertical datum, height units and stated accuracy.
- **Prefer one acquisition** over a mix of dates and vertical references. Never blend a seam away with sculpting.
- **Download georeferenced files.** A screenshot of a browser map has no reliable position.
- **Being able to view something is not permission to redistribute it.** Record the terms of each source.
- A 1 m pixel does not mean centimetre-accurate greens. Resampling to a finer grid adds samples, not detail.

## Scorecard and tees

1. Transcribe each hole's par and every printed tee row. Leave unreadable cells blank; zero is a real number.
2. Check the transcription: sum the front nine, back nine and total of each row against the card.
3. Convert with `metres = yards × 0.9144`, and keep the yards beside it.
4. Fill the game's four tee sets, **Black (the tips), Blue, White and Red**, from the card's rows by rank, longest
   first. Leave out extra sets such as Combo or Gold. Tag the mapped tee boxes with the same colours, not the card's
   names ([map building standard](map_building_standard.md), rule 11).
5. Identify each hole by at least two landmarks, such as a bunker arrangement and a path junction. The nearest green is
   not always the next hole.

A straight tee-to-green line can differ from a yardage measured along a dogleg. Look for a wrong hole, a wrong tee or old
imagery before you change any geometry, and never rescale a course to make one line agree.

## Source records

Keep the downloads untouched and outside Git, one row per file:

```csv
source_id,provider,product,tile_id,filename,acquired_date,pixel_m,horizontal_crs,vertical_datum,z_units,url,terms,notes
```

Record what is inferred apart from what is measured. A green edge hidden by trees, or a putting contour you shaped by
eye, is an estimate, and the course's `NOTICE.md` should say so.

## Terrain in QGIS

1. Load each raster and read its CRS, pixel size, extent and NoData value in **Properties > Information**. Changing the
   project's CRS changes the view, not the stored data.
2. Join tiles that share units and vertical reference with **Build virtual raster**. A VRT only points at its files.
3. **Warp (reproject)** to the local metre-based CRS, such as EPSG:26910 for central California, with bilinear resampling
   and Float32 output.
4. Convert heights to metres if the metadata says otherwise: × 0.3048 for international feet, × 1200/3937 for US survey
   feet. A change of vertical datum needs its own documented transformation.
5. Clip to the course plus a margin of about 100 m, more where a distant ridge is in view.
6. Inspect a **Hillshade** from two light directions for seams, spikes and tree-shaped mounds. Don't smooth the whole
   raster because the hillshade looks noisy; that also removes green contours.
7. For Blender, cut a north-up rectangle with no NoData inside it.

## Ground from raw LiDAR

Use this only when the supplied DEM is missing or too coarse, and the cloud's ground points are already classified. Try
a small area first. Class 2 is ground in most datasets; check yours.

```json
{
  "pipeline": [
    {"type": "readers.las", "filename": "tile.laz"},
    {"type": "filters.expression", "expression": "Classification == 2"},
    {"type": "filters.reprojection", "out_srs": "EPSG:26910"},
    {"type": "writers.gdal", "filename": "ground.tif", "resolution": 1.0, "radius": 1.5, "output_type": "idw",
     "data_type": "float32", "nodata": -9999}
  ]
}
```

Run it with `pdal pipeline ground.json`. Compare the result with the supplied DEM, and look for holes under trees and
round water. Grid neighbouring tiles together, or their shared edge shows a seam.

## Trace a layout

For the game, trace in iD instead and keep the edits as `.osc` files, which the Course Designer reads
([map edits](course_designer.md)). To trace in QGIS for other uses:

- Keep surfaces (polygons), hole routes (lines) and tees and pins (points) in separate layers of one GeoPackage, in the
  metre-based CRS.
- Final surfaces either nest or stay apart; they never cross.
- Keep a green's centre apart from a proposed cup. A centre is not evidence of a real pin.
- Run **Check validity**, then fix the traced outline rather than the exported copy.

## Coordinates

Pick a course origin `E0, N0, H0` once and keep it for every hole.

```text
Blender  x = E - E0      y = N - N0       z = H - H0        metres, +Y north
Unreal   X = 100 (E-E0)  Y = -100 (N-N0)  Z = 100 (H-H0)    centimetres, +Y south
```

A point 125 m east, 80 m north and 12.5 m up lands at `(12500, -8000, 1250)` in Unreal. Exporters convert axes too, so
check the result with an asymmetric set of markers: a mirrored course still measures the right yardages.

A raster's samples sit at pixel centres. With the north-west outer corner `W, N` and spacing `sx, sy`:

```text
easting(column) = W + (column + 0.5) sx        northing(row) = N - (row + 0.5) sy
```

So `C` columns span `C × sx` between outer edges, but `(C - 1) × sx` between the first and last samples. Neighbouring
patches must share a row of samples to meet without a gap.

## Height images and FBX

- Encode with 16 bits: `code = round(65535 × (H - Hmin) / (Hmax - Hmin))`. Take `Hmin` and `Hmax` from full statistics,
  without NoData, and store them with the image. Over a 40 m range one step is 0.6 mm.

  ```powershell
  gdal_translate -of PNG -ot UInt16 -scale <Hmin> <Hmax> 0 65535 patch.tif patch_height.png
  ```

- Displace a grid whose vertices match the samples, with the UVs inset by half a pixel.
- Export the mesh with the course origin as its own origin, no rotation and scale 1. Convert metres to centimetres once,
  in Blender or in Unreal.
- Import a 10 m test object first. It must measure 1,000 cm, with north and east where you expect them.

The game's own course ground is built from the elevation data by `build_course.py`; it does not import such a mesh.

## Reading list

- [QGIS training manual](https://docs.qgis.org/latest/en/docs/training_manual/): layers, vector editing, reprojection and
  terrain.
- [GDAL geotransforms](https://gdal.org/en/stable/tutorials/geotransforms_tut.html) and
  [gdal_translate](https://gdal.org/en/stable/programs/gdal_translate.html).
- [PDAL](https://pdal.io/en/stable/) for point clouds.
- [Blender manual](https://docs.blender.org/manual/en/latest/).
- [Unreal's FBX static mesh pipeline](https://dev.epicgames.com/documentation/en-us/unreal-engine/fbx-static-mesh-pipeline-in-unreal-engine).
- [GeoJSON (RFC 7946)](https://www.rfc-editor.org/rfc/rfc7946): its coordinates are longitude and latitude, so label local
  metres clearly.

The full 13 November series, with its Blender modelling chapters, is in Git history before 2026-12-21.
