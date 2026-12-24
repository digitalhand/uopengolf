# SPDX-License-Identifier: MIT
"""Hex tiling for the turf ground textures, so a 50 cm bake never repeats on a grid.

A texture sampled at P.xy / TextureSizeCm repeats exactly every 50 cm. Looking down a fairway, each screen ray
crosses the same column of that square again and again, and the eye adds the columns up into straight lines along
the grid and its diagonals (owner review, 2026-11-26).

Hex tiling (offset-only stochastic texturing; Heitz and Neyret 2018, Mikkelsen 2022) breaks the repeat. A triangle
grid, turned off the course axes, gives every point three vertices and barycentric weights. Each vertex samples
the texture at its own hashed offset, and the three samples are blended around the texture's mean with a
variance-preserving weight, so the grain keeps its contrast everywhere. A plain blend would soften the grain in a
lattice of blend zones, which shows as lines of its own. Every sample uses the derivatives of the unshifted
coordinates, so mip selection matches the single sample it replaces and cell edges leave no seams.

The HLSL here is the Custom-node code turf_field.py builds into the turf materials. hex_sample is the same scheme in
numpy, for the tests and offline checks. This module imports nothing from Unreal.
"""
import math

# One hex cell spans one texture repeat. The triangle grid's three directions are 60 degrees apart, so against the
# course axes and diagonals (every 45 degrees) they fall 15 degrees apart; at 22.5 degrees each stays 7.5 degrees,
# the most possible, off any fairway axis or diagonal.
HEX_CELL = 1.0
HEX_ANGLE_DEG = 22.5
# Families whose ground is sampled with hex tiling: the large areas seen at grazing angles. The collar, tee and green
# keep a single sample; add a family here to cover it. The blades keep a single sample (turf_shading.BLADE_HEX_FAMILIES).
HEX_TILED_FAMILIES = ('Fairway', 'Rough')
# PCG2D (Jarzynski and Olano 2020) of each vertex's integer coordinates; the top 24 bits give the offset.
PCG_MULTIPLIER = 1664525
PCG_INCREMENT = 1013904223
OFFSET_BITS = 24
_SKEW_X = 1 / math.sqrt(3)
_SKEW_Y = 2 / math.sqrt(3)
_MASK = 0xFFFFFFFF


def _grid_hlsl():
    """Sets uv, dx, dy, the three vertices v[3] and their weights w for the point UV."""
    cos_a, sin_a = math.cos(math.radians(HEX_ANGLE_DEG)), math.sin(math.radians(HEX_ANGLE_DEG))
    return (
        'float2 dx=ddx(UV)*View.MaterialTextureDerivativeMultiply, dy=ddy(UV)*View.MaterialTextureDerivativeMultiply;\n'
        f'float2 g=float2({cos_a:.8f}*UV.x-{sin_a:.8f}*UV.y,{sin_a:.8f}*UV.x+{cos_a:.8f}*UV.y)/{HEX_CELL:.8f};\n'
        f'float2 k=float2(g.x+g.y*{_SKEW_X:.8f},g.y*{_SKEW_Y:.8f});\n'
        'float2 b=floor(k); float2 f=k-b; bool up=f.x+f.y>1;\n'
        'float2 v[3]; v[0]=up?b+1:b; v[1]=b+float2(1,0); v[2]=b+float2(0,1);\n'
        'float3 w=up?float3(f.x+f.y-1,1-f.y,1-f.x):float3(1-f.x-f.y,f.x,f.y);\n'
        'float norm=rsqrt(max(dot(w,w),0.0001));\n')


def _offset_hlsl():
    """Sets o, vertex i's offset in texture repeats."""
    m, c = f'{PCG_MULTIPLIER}u', f'{PCG_INCREMENT}u'
    return (f'uint2 h=uint2(int2(v[i]))*{m}+{c};\n'
            f'h.x+=h.y*{m}; h.y+=h.x*{m}; h^=h>>16u;\n'
            f'h.x+=h.y*{m}; h.y+=h.x*{m}; h^=h>>16u;\n'
            f'float2 o=float2(h>>{32 - OFFSET_BITS}u)/{float(1 << OFFSET_BITS):.1f};\n')


def _sampler_hlsl(shared_sampler):
    # A Custom node's texture input brings the texture's own sampler; a family on the shared wrap sampler picks it
    # here as the engine does for its texture samples.
    if shared_sampler:
        return 'SamplerState s=GetMaterialSharedSampler(TexSampler,View.MaterialTextureBilinearWrapedSampler);\n'
    return 'SamplerState s=TexSampler;\n'


def color_hlsl(shared_sampler=False, alpha=False):
    """Custom-node code for a colour map: inputs Tex (texture object), UV (texture repeats) and M (the texture's
    mean, linear RGB). Returns the hex-tiled colour, with the same mean and grain contrast as a single sample. With
    alpha, M and the result have a fourth channel, tiled the same way."""
    kind, channels = ('float4', '') if alpha else ('float3', '.rgb')
    return (_grid_hlsl() + _sampler_hlsl(shared_sampler) +
            f'{kind} acc=0;\n'
            '[unroll] for(int i=0;i<3;i++){\n' + _offset_hlsl() +
            f'acc+=w[i]*(Texture2DSampleGrad(Tex,s,UV+o,dx,dy){channels}-M);}}\n'
            'return max(M+acc*norm,0);')


def relief_hlsl():
    """Custom-node code for a normal map: inputs Tex (texture object) and UV. Returns the unpacked normal, its xy
    hex-tiled around zero and z rebuilt, for the relief code that reads N.xy."""
    return (_grid_hlsl() + _sampler_hlsl(False) +
            'float2 acc=0;\n'
            '[unroll] for(int i=0;i<3;i++){\n' + _offset_hlsl() +
            'acc+=w[i]*UnpackNormalMap(Texture2DSampleGrad(Tex,s,UV+o,dx,dy)).xy;}\n'
            'float2 n=acc*norm; return float3(n,sqrt(saturate(1-dot(n,n))));')


def vertex_offsets(vx, vy):
    """The offset (in texture repeats) of each triangle-grid vertex, as the HLSL hashes it."""
    import numpy as np
    m, c = np.uint32(PCG_MULTIPLIER), np.uint32(PCG_INCREMENT)
    hx = (np.asarray(vx, np.int64) & _MASK).astype(np.uint32)
    hy = (np.asarray(vy, np.int64) & _MASK).astype(np.uint32)
    with np.errstate(over='ignore'):
        hx = hx * m + c
        hy = hy * m + c
        for _ in range(2):
            hx = hx + hy * m
            hy = hy + hx * m
            hx ^= hx >> np.uint32(16)
            hy ^= hy >> np.uint32(16)
    scale = float(1 << OFFSET_BITS)
    shift = np.uint32(32 - OFFSET_BITS)
    return (hx >> shift).astype(np.float64) / scale, (hy >> shift).astype(np.float64) / scale


def hex_grid(u, v):
    """The three vertices (integer arrays) and barycentric weights of each point, as the HLSL computes them."""
    import numpy as np
    u, v = np.asarray(u, np.float64), np.asarray(v, np.float64)
    cos_a, sin_a = math.cos(math.radians(HEX_ANGLE_DEG)), math.sin(math.radians(HEX_ANGLE_DEG))
    gx, gy = (cos_a * u - sin_a * v) / HEX_CELL, (sin_a * u + cos_a * v) / HEX_CELL
    kx, ky = gx + gy * _SKEW_X, gy * _SKEW_Y
    bx, by = np.floor(kx), np.floor(ky)
    fx, fy = kx - bx, ky - by
    up = fx + fy > 1
    vertices = [(np.where(up, bx + 1, bx), np.where(up, by + 1, by)), (bx + 1, by), (bx, by + 1)]
    weights = [np.where(up, fx + fy - 1, 1 - fx - fy), np.where(up, 1 - fy, fx), np.where(up, 1 - fx, fy)]
    return [(x.astype(np.int64), y.astype(np.int64)) for x, y in vertices], weights


def bilinear(texture, u, v):
    """Wrapped bilinear sample of an (H, W) or (H, W, C) array at u, v in texture repeats."""
    import numpy as np
    texture = np.asarray(texture)
    height, width = texture.shape[:2]
    x = (np.asarray(u) % 1) * width - .5
    y = (np.asarray(v) % 1) * height - .5
    x0, y0 = np.floor(x).astype(np.int64), np.floor(y).astype(np.int64)
    fx, fy = x - x0, y - y0
    if texture.ndim == 3:
        fx, fy = fx[..., None], fy[..., None]
    x0, y0 = x0 % width, y0 % height
    x1, y1 = (x0 + 1) % width, (y0 + 1) % height
    return (texture[y0, x0] * (1 - fx) * (1 - fy) + texture[y0, x1] * fx * (1 - fy) +
            texture[y1, x0] * (1 - fx) * fy + texture[y1, x1] * fx * fy)


def hex_sample(texture, u, v, mean=None):
    """The hex-tiled sample of texture at u, v (texture repeats), blended around mean (the texture's own by
    default), as color_hlsl computes it without mip filtering."""
    import numpy as np
    texture = np.asarray(texture, np.float64)
    mean = texture.mean(axis=(0, 1)) if mean is None else np.asarray(mean, np.float64)
    vertices, weights = hex_grid(u, v)
    total = 0
    squares = 0
    for (vx, vy), weight in zip(vertices, weights):
        ox, oy = vertex_offsets(vx, vy)
        sample = bilinear(texture, np.asarray(u) + ox, np.asarray(v) + oy)
        if texture.ndim == 3:
            weight = weight[..., None]
        total = total + weight * (sample - mean)
        squares = squares + weight * weight
    return np.maximum(mean + total / np.sqrt(np.maximum(squares, 1e-4)), 0)
