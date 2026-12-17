# SPDX-License-Identifier: MIT
"""Import the original cut turf into new assets. Existing course materials are preserved."""
import json
from pathlib import Path
import sys

import unreal as ue

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(PROJECT / 'Plugins/OpenGolfCourse/Scripts'))
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE / 'blender'))
import asset_naming as names
import course_assets as a
import BuildTerrainAssets as terrain
import BuildSurfaceTextures as surfaces
import savanna_assets as s
import turf_shading as shading
import turf_field as field
from turf_foliage import CULL_DISTANCE_M
from turf_rules import FOOTPRINTS
from turf_roughs import EDGE_OVERLAP_M

SOURCE = PROJECT / 'Saved/AssetImport/OpenGolfSavanna/CutTurf'
OWNER = 'OpenGolfSavanna.CutTurf.v1'
CONTENT = PROJECT / 'Plugins/OpenGolfSavanna/Content'


# Cull distances (CULL_DISTANCE_M) are shared with the painted clumps in turf_foliage.py.
# The fairway's first cut (DA_TurfFirstCutGrass) is no longer placed (2026-11-23); its preset stays as a rollback.
SURFACE = {'Fairway': 'FAIRWAY', 'Collar': 'FRINGE', 'Rough': 'ROUGH'}
# The rough band replaces the Poly Haven tall rough (DA_TurfTallRough) out to the savanna rough's 12 m
# (savanna_layout.ROUGH_SOLID_M). It meets the fairway directly, with no first cut or edge strip, and comes as close
# to the fairway, fringe, sand and tee outlines as mown rough. Large tiles stay flat on the ground and still and keep
# the band well under the placement budget.
ROUGH_BAND = {'boundary_clearance_m': .08, 'fairway_clearance_m': 0, 'tile_sink_m': .003, 'maximum_tile_tilt_deg': 2,
              'maximum_distance_from_play_m': 12.0, 'wind_motion': False}
# The fairway's seamless square tiles stop this far inside every play edge (2026-11-26). The band is finished by hand
# in Foliage Mode with the feathered patches (turf_foliage.py), which follow a curved edge where squares step. A round
# carpet over the whole fairway was tried first: at the 100,000-point placement cap it left gaps whose flat ground
# texture showed every clump's outline.
FAIRWAY_EDGE_BAND_M = .15


def blade_material():
    return shading.build_blade_material(a.material('CutTurf/Materials', 'M_CutTurfBlades'))


def set_cull_distances():
    for family, distance in CULL_DISTANCE_M.items():
        preset = ue.load_asset(f'/OpenGolfSavanna/CutTurf/Presets/DA_Turf{family}Grass')
        if preset:
            preset.set_editor_property('cull_distance_m', distance)
            a.save(preset)


def import_maps(family):
    textures = {}
    for role in ('Color', 'NormalDX', 'Roughness'):
        # The bake names its files after the role (T_TurfFairway_NormalDX.png); the asset takes the suffix (T_TurfFairway_N).
        name = f'T_Turf{family}_{role}'
        texture = a.import_asset(name+'.png', f'CutTurf/Textures/{family}', names.texture(f'Turf{family}', role))
        texture.set_editor_property('srgb', role == 'Color')
        if role == 'NormalDX':
            texture.set_editor_property('compression_settings', ue.TextureCompressionSettings.TC_NORMALMAP)
        elif role == 'Roughness':
            texture.set_editor_property('compression_settings', ue.TextureCompressionSettings.TC_MASKS)
        textures[role] = a.save(texture)
    return textures


def surface_preset(family, parent, textures, color):
    instance = a.material_instance('CutTurf/Materials', f'MI_Turf{family}', parent)
    for role, parameter in surfaces.TEXTURE_ROLES.items():
        a.MAT.set_material_instance_texture_parameter_value(instance, parameter, textures[role])
    for key, value in {'TextureSizeCm': 50, 'NormalStrength': .03 if family == 'Green' else .08,
                       **shading.ground_finish(family),
                       'DetailStrength': .75, 'StripeContrast': .06 if family == 'Fairway' else 0,
                       'Specular': .08, 'MacroStrength': .03 if family == 'Green' else .08}.items():
        a.MAT.set_material_instance_scalar_parameter_value(instance, key, value)
    for key in ('TargetColor', 'TextureMean'):
        a.MAT.set_material_instance_vector_parameter_value(instance, key, ue.LinearColor(*a.linear_color(color)))
    physical = {'Fairway':'Fairway', 'Collar':'Fringe', 'Green':'Green'}[family]
    instance.set_editor_property('override_phys_material', True)
    instance.set_editor_property('phys_material', ue.load_asset('/OpenGolfCourse/Surfaces/PM_'+physical))
    a.MAT.update_material_instance(instance)
    a.save(instance)
    preset = terrain.create_data('DA_Turf'+family, ue.OpenGolfSurfacePreset, 'CutTurf/Presets')
    preset.set_editor_property('surface', getattr(ue.OpenFairwaySurface, physical.upper()))
    preset.set_editor_property('material', instance)
    return a.save(preset)


def family_meshes(family):
    """The imported tile meshes of one family, by name."""
    meshes = {}
    for _size, label in FOOTPRINTS[family]:
        for variant in 'ABCD':
            name = f'SM_Turf{family}_{label}_{variant}'
            meshes[name] = s.required(f'/OpenGolfSavanna/CutTurf/Meshes/{family}/{name}')
    return meshes


def vegetation(family, meshes):
    """A maintained family's tiled preset. The Training sample's presets come from training_turf.PRESETS
    (ApplyTrainingTurf.py)."""
    preset = terrain.create_data('DA_Turf'+family+'Grass', ue.OpenGolfVegetationPreset, 'CutTurf/Presets')
    settings = {'kind': ue.OpenGolfVegetationKind.GROUND_COVER, 'placement_pattern': ue.OpenGolfPlacementPattern.TILED,
                'surface': getattr(ue.OpenFairwaySurface, SURFACE[family]), 'meshes': [],
                'boundary_clearance_m':0, 'tile_sink_m':.0005, 'cull_distance_m':CULL_DISTANCE_M[family],
                'maximum_slope_deg':35, 'maximum_tile_tilt_deg':3, 'scale_range':ue.Vector2D(1,1), 'seed':1731,
                'use_distance_surface':False, 'maximum_distance_from_play_m':0}
    if family == 'Rough':
        settings.update(ROUGH_BAND)
    if family == 'Fairway':
        settings['boundary_clearance_m'] = FAIRWAY_EDGE_BAND_M
    if family == 'Collar':
        # Cover the last partial tile. The fringe mask trims it to the green's zero crossing.
        settings.update(edge_overlap_m=EDGE_OVERLAP_M, edge_overlap_surfaces=[ue.OpenFairwaySurface.GREEN])
    for key, value in settings.items():
        preset.set_editor_property(key, value)
    tiles = []
    # Edge strips are not tiles: the quadtree halves only the squares.
    for (size, depth), label in FOOTPRINTS[family]:
        if size != depth:
            continue
        tile = ue.OpenGolfGrassTile()
        tile.set_editor_property('size_m', size)
        tile.set_editor_property('meshes', [meshes[f'SM_Turf{family}_{label}_{v}'] for v in 'ABCD'])
        tiles.append(tile)
    preset.set_editor_property('tiles',tiles)
    return a.save(preset)


def import_meshes(entries, instances=None):
    """Import exported turf meshes (tiles and round clumps) with their family's blade instance, as Nanite meshes.
    Without instances, M_CutTurfBlades and every family's MI_Turf<Family>Blades are rebuilt first."""
    blade = None if instances is not None else blade_material()
    instances = {} if instances is None else dict(instances)
    meshes = {}
    for entry in entries:
        family = entry['family']
        if family not in instances:
            if blade is None:
                raise RuntimeError(f'No blade instance was given for {family}')
            instance = a.material_instance('CutTurf/Materials', 'MI_Turf'+family+'Blades', blade)
            if family == 'Collar':
                shading.enable_fringe_mask(instance)
            instances[family] = a.save(instance)
        mesh = a.import_asset(entry['name']+'.fbx','CutTurf/Meshes/'+family,entry['name'],mesh=True,vertex_colors=True)
        mesh.set_material(0,instances[family])
        nanite = mesh.get_editor_property('nanite_settings')
        nanite.set_editor_property('enabled',True)
        nanite.set_editor_property('shape_preservation',ue.NaniteShapePreservation.PRESERVE_AREA)
        ue.get_editor_subsystem(ue.StaticMeshEditorSubsystem).set_nanite_settings(mesh,nanite,True)
        meshes[entry['name']] = a.save(mesh)
    return meshes


def build(textures_only=False, refresh=False, families=None):
    """families limits a --textures-only import to those families' maps, so unchanged textures are not resaved."""
    manifest = json.loads((SOURCE/'export.json').read_text())
    families = list(manifest['colors']) if families is None else list(families)
    unknown = [f for f in families if f not in manifest['colors']]
    if unknown or (families != list(manifest['colors']) and not textures_only):
        raise RuntimeError(f'--family needs --textures-only and families from {list(manifest["colors"])}; got {families}')
    required = [SOURCE/f'T_Turf{f}_{r}.png' for f in families for r in ('Color','NormalDX','Roughness')]
    missing = [str(p) for p in required if not p.exists()]
    if missing:
        raise RuntimeError('BakeCutTurf.py must finish first: '+', '.join(missing))
    if not textures_only and not hasattr(ue.OpenGolfTerrainDefinition, 'distance_from_surface'):
        raise RuntimeError('Restart the editor with the built native turf controls before importing')
    previous_source, previous_parent, previous_folder = a.SOURCE, surfaces.PARENT, terrain.FOLDER
    try:
        with s.course_helpers('/OpenGolfSavanna', CONTENT, OWNER):
            a.SOURCE = SOURCE
            textures = {f: import_maps(f) for f in families}
            if textures_only:
                ue.log('OPEN_GOLF_CUT_TURF_TEXTURES_COMPLETE')
                return
            if not refresh:
                surfaces.PARENT = 'M_CutTurfSurface'
                parent = surfaces.build_parent(textures['Fairway'], 'CutTurf/Materials')
                # Rough has maps for the turf field but no surface preset: its ground is MI_TurfRough.
                for family in shading.GROUND_FAMILIES:
                    surface_preset(family, parent, textures[family], manifest['colors'][family])
            parent = ue.load_asset('/OpenGolfSavanna/CutTurf/Materials/M_CutTurfSurface')
            a.output(parent, shading.surface_color(parent), ue.MaterialProperty.MP_BASE_COLOR)
            parent.set_editor_property('tangent_space_normal', False)
            a.output(parent, field.surface_normal(parent, 'Fairway', 'TurfNormal'), ue.MaterialProperty.MP_NORMAL)
            a.finish_material(parent)
            meshes = import_meshes(manifest['meshes'])
            if not refresh:
                for family in shading.BLADE_FAMILIES:
                    vegetation(family,meshes)
            set_cull_distances()
            world=ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
            if world and world.get_path_name().split('.')[0]=='/Game/UOpenGolf/Maps/L_SavannaRange':
                areas=[actor for actor in ue.get_editor_subsystem(ue.EditorActorSubsystem).get_all_level_actors() if isinstance(actor,ue.OpenGolfTerrainArea)]
                # Until FixTurfTransitions.py bakes the course field, the instances keep their previous settings.
                if len(areas)==1 and (SOURCE/'T_CourseSurfaceField.json').exists() and ue.load_asset(shading.field.FIELD_PATH):
                    shading.configure_all(areas[0], SOURCE)
            ue.log('OPEN_GOLF_CUT_TURF_REFRESH_COMPLETE' if refresh else 'OPEN_GOLF_CUT_TURF_BUILD_COMPLETE')
    finally:
        a.SOURCE, surfaces.PARENT, terrain.FOLDER = previous_source, previous_parent, previous_folder


def _families(argv):
    """The values of every --family FAMILY in argv, or None."""
    chosen = [argv[i + 1] for i, arg in enumerate(argv[:-1]) if arg == '--family']
    return chosen or None


if __name__ == '__main__':
    build(textures_only='--textures-only' in sys.argv, refresh='--refresh' in sys.argv, families=_families(sys.argv))
