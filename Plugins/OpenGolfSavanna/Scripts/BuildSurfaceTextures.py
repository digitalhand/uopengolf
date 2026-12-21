# SPDX-License-Identifier: MIT
"""The parent material of the shared cut turf: the course kit's surface graph plus a roughness map, a normal fade with
distance and a MacroStrength control. BuildCutTurf.py builds M_CutTurfSurface with it. The kit's own turf parent is never
changed.
"""
from pathlib import Path
import sys
import unreal as ue

PROJECT = Path(ue.Paths.project_dir()).resolve()
sys.path.insert(0, str(PROJECT / 'Plugins/OpenGolfCourse/Scripts'))
import course_assets as a
import BuildTerrainAssets as terrain

PARENT = 'M_CutTurfSurface'
TEXTURE_ROLES = {'Color': 'TurfTexture', 'NormalDX': 'TurfNormal', 'Roughness': 'RoughnessTexture'}


def build_parent(textures, folder='CutTurf/Materials'):
    terrain.FOLDER = folder
    parent = terrain.build_material(PARENT)
    # Fine normal detail fades with distance, so far turf does not shimmer.
    depth = a.node(parent, ue.MaterialExpressionPixelDepth, 'SurfaceDepth')
    strength = a.scalar(parent, 'NormalStrength', 0.12, 'Surface')
    faded = a.custom(parent, 'SurfaceNormalFade', 'return S*(1-smoothstep(500.0,2500.0,D));',
                     {'S': (strength, ''), 'D': (depth, '')}, ue.CustomMaterialOutputType.CMOT_FLOAT1)
    a.connect(faded, a.node(parent, ue.MaterialExpressionCustom, 'NormalStrength'), 'Strength')
    # Unlike the kit's palette graph, which keeps only the texture's luminance, the photo texture
    # carries the colour detail: it is scaled so its mean lands on TargetColor. The macro
    # variation is exposed so greens can stay even.
    color = a.node(parent, ue.MaterialExpressionTextureSampleParameter2D, 'TurfTexture')
    position = a.node(parent, ue.MaterialExpressionWorldPosition, 'Position')
    palette = a.custom(parent, 'SurfaceColor',
                       'float3 tex=C*T/max(M,0.001);\n'
                       'float stripe=0.5+0.5*sin(P.y/400.0*3.14159265);\n'
                       'float band=Contrast*(stripe-0.5)*(1-smoothstep(40.0,200.0,fwidth(P.y)));\n'
                       'return lerp(T,tex,Detail)*(1+(Macro-0.5)*MacroStrength+band);',
                       {'C': (color, 'RGB'), 'P': (position, ''),
                        'T': (a.vector(parent, 'TargetColor', a.linear_color('5F7F3C'), 'Surface'), 'RGB'),
                        'M': (a.vector(parent, 'TextureMean', a.linear_color('66852D'), 'Surface'), 'RGB'),
                        'Macro': (a.node(parent, ue.MaterialExpressionCustom, 'MacroVariation'), ''),
                        'MacroStrength': (a.scalar(parent, 'MacroStrength', 0.35, 'Surface'), ''),
                        'Detail': (a.scalar(parent, 'DetailStrength', 0.5, 'Surface'), ''),
                        'Contrast': (a.scalar(parent, 'StripeContrast', 0, 'Surface'), '')},
                       ue.CustomMaterialOutputType.CMOT_FLOAT3)
    a.output(parent, palette, ue.MaterialProperty.MP_BASE_COLOR)
    rough = a.node(parent, ue.MaterialExpressionTextureSampleParameter2D, 'SurfaceRoughnessMap',
                   parameter_name='RoughnessTexture', texture=textures['Roughness'],
                   sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_MASKS)
    a.connect(a.node(parent, ue.MaterialExpressionCustom, 'UV'), rough, 'UVs')
    floor = a.scalar(parent, 'Roughness', 0.9, 'Surface')
    remap = a.custom(parent, 'SurfaceRoughness', 'return max(F,R);',
                     {'F': (floor, ''), 'R': (rough, 'R')}, ue.CustomMaterialOutputType.CMOT_FLOAT1)
    a.output(parent, remap, ue.MaterialProperty.MP_ROUGHNESS)
    return a.finish_material(parent)
