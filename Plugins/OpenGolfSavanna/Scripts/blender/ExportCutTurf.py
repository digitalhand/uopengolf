# SPDX-License-Identifier: MIT
"""Export original cut turf. Existing Blender edits are preserved unless --regenerate is given."""
import argparse
import json
import os
from pathlib import Path
import shutil
import sys
from datetime import datetime, timezone

import bpy

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[2] / 'OpenGolfCourse/Scripts'))
from turf_rules import (CIRCLES, FOOTPRINTS, ROOTED_FAMILIES, ROOTED_SURFACES, SURFACES, TUFTS, circle_mesh_name,
                        mesh_data, mesh_roots, root_offsets)
from asset_naming import join
from art_root import art_root

PROJECT = HERE.parents[3]
OUT = PROJECT / 'Saved/AssetImport/OpenGolfSavanna/CutTurf'


SHAPES = ('square', 'circle', 'tuft')
# Rooted families renamed on 2026-11-30 (the Training rough became the rough kit's RoughDeep and RoughDeepTuft, with
# identical meshes). Their generated objects are removed when the rooted families are rebuilt and are never exported.
RENAMED_FAMILIES = ('RoughTraining', 'RoughTuftTraining')
# Export subfolder of the rooted families (both roughs of the rough kit, their tufts and the Training first cut).
ROOTED_FOLDER = 'Rooted'
# Unreal's FBX import flips V (v -> 1 - v); the root layers are written flipped so Unreal reads the offsets as stored.
ROOT_LAYERS = ('BladeRoot', 'BladeRootHeight')


def _footprints(family, shapes):
    """(object name, size, shape, seed) of every generated object of a family."""
    if 'square' in shapes:
        for size, label in FOOTPRINTS.get(family, ()):
            for variant in range(4):
                yield join('SM_', f'Turf{family}', label, 'ABCD'[variant]), size, 'square', 1731 + variant
    if 'circle' in shapes:
        for diameter, label in CIRCLES.get(family, ()):
            for variant in range(4):
                yield circle_mesh_name(family, label, variant + 1), (diameter, diameter), 'circle', 1731 + variant
    if 'tuft' in shapes:
        for diameter, label in TUFTS.get(family, ()):
            for variant in range(4):
                yield circle_mesh_name(family, label, variant + 1), (diameter, diameter), 'tuft', 1731 + variant


def _root_layers(mesh, family, size, seed, shape):
    """UV1 = (dx, dy) from each vertex to its blade's root and UV2.x = the vertex's height above that root, in
    centimetres and Unreal's axes (turf_rules.root_offsets), so the blade material can mow each blade by its root."""
    offsets = root_offsets(mesh_data(family, size, seed, shape=shape)[0], mesh_roots(family, size, seed, shape=shape))
    root, height = (mesh.uv_layers.new(name=name) for name in ROOT_LAYERS)
    for loop in mesh.loops:
        dx, dy, dz = offsets[loop.vertex_index]
        root.data[loop.index].uv = (dx, 1 - dy)
        height.data[loop.index].uv = (dz, 1)


def _height_group():
    """Height stays editable without moving the roots."""
    group = bpy.data.node_groups.get('Cut Turf') or bpy.data.node_groups.new('Cut Turf', 'GeometryNodeTree')
    if not group.nodes:
        group.interface.new_socket(name='Geometry', in_out='INPUT', socket_type='NodeSocketGeometry')
        group.interface.new_socket(name='Geometry', in_out='OUTPUT', socket_type='NodeSocketGeometry')
        source = group.nodes.new('NodeGroupInput')
        target = group.nodes.new('NodeGroupOutput')
        height = group.interface.new_socket(name='Height scale', in_out='INPUT', socket_type='NodeSocketFloat')
        height.default_value = 1.0
        height.min_value = 0.1
        height.max_value = 3.0
        position = group.nodes.new('GeometryNodeInputPosition')
        separate = group.nodes.new('ShaderNodeSeparateXYZ')
        combine = group.nodes.new('ShaderNodeCombineXYZ')
        multiply = group.nodes.new('ShaderNodeMath')
        multiply.operation = 'MULTIPLY'
        set_position = group.nodes.new('GeometryNodeSetPosition')
        group.links.new(position.outputs['Position'], separate.inputs[0])
        group.links.new(separate.outputs['X'], combine.inputs['X'])
        group.links.new(separate.outputs['Y'], combine.inputs['Y'])
        group.links.new(separate.outputs['Z'], multiply.inputs[0])
        group.links.new(source.outputs['Height scale'], multiply.inputs[1])
        group.links.new(multiply.outputs[0], combine.inputs['Z'])
        group.links.new(source.outputs['Geometry'], set_position.inputs['Geometry'])
        group.links.new(combine.outputs[0], set_position.inputs['Position'])
        group.links.new(set_position.outputs[0], target.inputs['Geometry'])
    return group


def build_source(path, families=None, shapes=SHAPES):
    """Rebuild the generated objects of the given families (default: all) and shapes (square tiles, round clumps)
    and save the source. Other families' and shapes' objects, including their artist adjustments, are left as they
    are."""
    known = tuple(dict.fromkeys((*FOOTPRINTS, *CIRCLES, *TUFTS)))
    families = tuple(f for f in known if f not in ROOTED_SURFACES) if families is None else tuple(families)
    shapes = tuple(shapes)
    unknown = [family for family in families if family not in known]
    if unknown:
        raise ValueError(f'No meshes are exported for {unknown}; choose from {known}')
    if not shapes or any(shape not in SHAPES for shape in shapes):
        raise ValueError(f'Choose shapes from {SHAPES}, not {shapes}')
    for obj in list(bpy.context.scene.objects):
        if obj.type == 'MESH' and obj.name.startswith('SM_Turf') and obj.get('family') in RENAMED_FAMILIES:
            bpy.data.objects.remove(obj, do_unlink=True)
        elif (obj.type == 'MESH' and obj.name.startswith('SM_Turf') and obj.get('family') in families and
                obj.get('shape', 'square') in shapes):
            bpy.data.objects.remove(obj, do_unlink=True)
    for family in families:
        for name, size, shape, seed in _footprints(family, shapes):
            vertices, faces, uvs, colors = mesh_data(family, size, seed, shape=shape)
            mesh = bpy.data.meshes.new(name)
            mesh.from_pydata(vertices, [], faces)
            mesh.update()
            uv = mesh.uv_layers.new(name='BladeUV')
            data = mesh.color_attributes.new(name='BladeHeight', type='FLOAT_COLOR', domain='CORNER')
            for loop in mesh.loops:
                uv.data[loop.index].uv = uvs[loop.vertex_index]
                data.data[loop.index].color = colors[loop.vertex_index]
            if family in ROOTED_FAMILIES:
                _root_layers(mesh, family, size, seed, shape)
            obj = bpy.data.objects.new(name, mesh)
            bpy.context.scene.collection.objects.link(obj)
            obj['family'] = family
            obj['footprint_m'] = list(size)
            obj['shape'] = shape
            obj.modifiers.new('Artist adjustments', 'NODES').node_group = _height_group()
    path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(path))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--regenerate', action='store_true')
    parser.add_argument('--current', action='store_true', help='Export the open scene through MCP')
    parser.add_argument('--rooted', action='store_true',
                        help='The rooted families, with blade roots: the rough kit (primary and deep roughs and '
                             'their tufts) and the Training first cut')
    parser.add_argument('--art-root', type=Path)
    args = parser.parse_args(sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else [])
    root = args.art_root or art_root()
    source = root / 'CutTurf/CutTurf.blend'
    if args.rooted:
        if args.current or args.regenerate:
            parser.error('Rooted turf exports use the saved CutTurf source')
        bpy.ops.wm.open_mainfile(filepath=str(source))
        stamp = datetime.now(timezone.utc).strftime('%Y%m%d-%H%M%S-%f')
        backup = source.with_name(f'CutTurf-{stamp}-before-rooted.blend')
        shutil.copy2(source, backup)
        build_source(source, families=ROOTED_FAMILIES, shapes=('square', 'tuft'))
    elif args.current:
        if Path(bpy.data.filepath) != source:
            raise RuntimeError(f'Open {source} before exporting the current scene')
    elif not source.exists() or args.regenerate:
        build_source(source)
    else:
        bpy.ops.wm.open_mainfile(filepath=str(source))
    output = OUT / (ROOTED_FOLDER if args.rooted else '')
    output.mkdir(parents=True, exist_ok=True)
    entries = []
    for obj in sorted(bpy.context.scene.objects, key=lambda o: o.name):
        if obj.type != 'MESH' or 'family' not in obj:
            continue
        # --rooted exports only the rooted families; a full export leaves them to --rooted.
        if obj['family'] in RENAMED_FAMILIES or (obj['family'] in ROOTED_SURFACES) != args.rooted:
            continue
        maximum_height = max(v.co.z for v in obj.data.vertices)
        colors = obj.data.color_attributes.get('BladeHeight')
        if colors is None:
            colors = obj.data.color_attributes.new(name='BladeHeight', type='FLOAT_COLOR', domain='CORNER')
            for loop in obj.data.loops:
                height = obj.data.vertices[loop.vertex_index].co.z/max(maximum_height, 1e-6)
                colors.data[loop.index].color = (height, height, height, 1)
        bpy.ops.object.select_all(action='DESELECT')
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
        with bpy.context.temp_override(scene=bpy.context.scene, view_layer=bpy.context.scene.view_layers[0],
                                       selected_objects=[obj], selected_editable_objects=[obj], active_object=obj, object=obj):
            bpy.ops.export_scene.fbx(filepath=str(output / (obj.name + '.fbx')), use_selection=True,
                                     object_types={'MESH'}, global_scale=1, apply_unit_scale=True,
                                     bake_anim=False, add_leaf_bones=False, axis_forward='-Y', axis_up='Z')
        entries.append({'name': obj.name, 'family': obj['family'], 'shape': obj.get('shape', 'square'),
                        'size_m': list(obj['footprint_m']), 'height_cm': float(obj.evaluated_get(bpy.context.evaluated_depsgraph_get()).dimensions.z*100)})
    (output / 'export.json').write_text(json.dumps({'meshes': entries, 'colors': {k:v.color for k,v in SURFACES.items()}}, indent=2)+'\n')
    print(f'OPEN_GOLF_CUT_TURF_EXPORTED {len(entries)}', flush=True)


if __name__ == '__main__':
    main()
    os._exit(0)
