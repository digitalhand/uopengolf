# SPDX-License-Identifier: MIT
"""The course kit's water content, for the hybrid water (Docs/Architecture.md#water): Unreal's Water plugin draws the
surface, the shore, the view from under it and the rings a ball starts (its ripple simulation, driven by
UOpenGolfWaterEffects); these are the course kit's own parts.

- MI_GolfPond: the plugin's lake surface (Water_Material_Lake), tinted as a golf course's pond, murky green-brown: the
  plugin's absorption is the distance each colour travels before it fades, so red goes first and green last.
- M_WaterDroplet: lit, glassy drops of water, which the splash flies on the engine sphere.
- M_WaterSpray: a soft, pale drop on a sprite, for the fine spray (streaked along its flight) and the mist.
- M_WaterFoam: the froth a ball leaves where it went in: films between bubbles, thinning in patches and popping as it
  ages.
- FXS_WaterSplash: the splash every ball that meets water throws up: a plunge's crown of drops and fine spray leaning
  the way the ball travels, the jet that rises as the hole closes, a fast ball's mist and the froth left behind; a
  skip's spray ahead. Its shape comes from OpenGolfSplash::ShapeFor through user parameters; Niagara only flies and
  draws it.
- lake_body places a surveyed lake in the open level as a water body; set_outline reshapes one. squares and
  rebuild_squares rebuild the ground squares a bed reaches (bed_box), after its bed is carved again.

Python cannot set Niagara module inputs, so the splash is built through UOpenGolfNiagaraAuthoring (C++). It
keeps to edits that save cleanly: plain and expression inputs, modules, enums and renderers. Rebuilding
empties the splash and builds it again in place, and reapplies the materials' defaults, like the other course kit
builders. retire() deletes the generated assets of the custom water and rings this replaced, once nothing uses them.
"""
import json
import math

import unreal as ue

import asset_naming as names
import course_assets as assets
import course_corrections
from course_coordinates import unreal_xy
import layout_snapshot

FOLDER = "Water"
POND = "MI_GolfPond"
DROPLET = "M_WaterDroplet"
SPRAY = "M_WaterSpray"
FOAM = "M_WaterFoam"
SPLASH = "FXS_WaterSplash"
# The custom water's generated assets, which the plugin's surface, shore, underwater view and ripple simulation replace.
RETIRED = ("M_Water", "M_Underwater", "M_WaterCaustics", "MPC_Water", "M_WaterRipple")

LAKE_MATERIAL = "/Water/Materials/WaterSurface/Water_Material_Lake"
POND_ABSORPTION = (60.0, 180.0, 90.0, 8.0)
POND_SCATTERING = (0.30, 0.70, 0.50, 0.5)
POND_ALBEDO = (0.55, 0.65, 0.55, 0.5)

SPLASH_TEMPLATE_SYSTEM = "/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst"
SPLASH_TEMPLATE_EMITTER = "/Niagara/DefaultAssets/Templates/Emitters/DirectionalBurst"
MODULES = "/Niagara/Modules/Update"
SPHERE = "/Engine/BasicShapes/Sphere.Sphere"
SPHERE_RADIUS_CM = 50.0
# The froth's plane is 100 cm across at scale 1 (User.FoamScale).
PLANE = "/Engine/BasicShapes/Plane.Plane"
# The drops fly under these, as OpenGolfSplash::GravityCmS2 and DropDragPerS (OpenGolfWaterEffects.h) work out where and
# when they land for the ripple simulation's drop splashes: change both together.
GRAVITY_CM_S2 = 981.0
DROP_DRAG_PER_S = 0.6
# A steady per-drop random from its id (the classic shader hash), as an expression can hold no random of its own.
DROP_RANDOM = "frac(sin(float(Particles.UniqueID) * 12.9898) * 43758.5453)"
# The crown's cone: up, leaning the way the ball travels, further for a ball coming in flatter.
CROWN_AXIS = "normalize(float3(0.0, 0.0, 1.0) + User.Lean * User.Direction)"
# Gone where it falls back through the surface.
BELOW_SURFACE = "Particles.Position.z < Engine.Owner.Position.z && Particles.Velocity.z < 0.0"
# Each drop emitter: its count and speed parameters (set per splash), when the drops leave (s), the share of the speed
# the slowest drop leaves with, its cone (axis as HLSL, outer and inner angle from it, deg) and drop radii (cm). The
# kinematics are OpenGolfSplash's: a crown 55-80 deg up; a jet straight up, its drops' speeds spread so they rise as a
# column that breaks up at its tip; a skip's spray 15-40 deg up, fanned about the path.
DROPS = {
    "Crown": ("User.CrownCount", "User.CrownSpeed", 0.0, 0.6, CROWN_AXIS, 35.0, 10.0, (0.4, 1.3)),
    "Jet": ("User.JetCount", "User.JetSpeed", 0.12, 0.45, "float3(0.0, 0.0, 1.0)", 3.0, 0.0, (0.6, 1.6)),
    "Spray": ("User.SprayCount", "User.SpraySpeed", 0.0, 0.4, "normalize(User.Direction * 0.887 + float3(0.0, 0.0, 0.462))", 35.0, 0.0, (0.3, 0.9)),
}
USER_FLOATS = ("User.CrownCount", "User.CrownSpeed", "User.Lean", "User.FineSprayCount", "User.FineSpraySpeed", "User.JetCount",
               "User.JetSpeed", "User.SprayCount", "User.SpraySpeed", "User.MistCount", "User.FoamScale")
USER_VECTORS = (("User.Direction", (1.0, 0.0, 0.0)), ("User.Wind", (0.0, 0.0, 0.0)))
# Fine spray: sprite sizes (cm, before streaking along the flight) and how pale each is; it is many of them together
# that read white.
FINE_SPRAY_SIZE_CM = (0.5, 1.3)
FINE_SPRAY_ALPHA = 0.5
# Mist: a few faint, broad puffs that slow quickly in the air and drift with the wind.
MIST_SIZE_CM = (25.0, 55.0)
MIST_ALPHA = 0.08
MIST_DRAG_PER_S = 3.0
# Froth: how long it lasts and how fast it drifts with the surface, a share of the wind (m/s to cm/s).
FOAM_LIFE_S = (2.2, 3.0)
FOAM_DRIFT = 3.0

# A soft round drop on a sprite: opaque in the middle, gone at the edge.
SPRAY_DROP_HLSL = r"""
float R = length(UV * 2.0 - 1.0);
return pow(saturate(1.0 - R), 1.5);
"""

# Froth over the particle's life T (0 to 1): the films between bubbles (where the nearest two cells of a jittered grid
# are about as close), thinned in coarse patches that open up as it ages, inside a soft round edge. Seed moves the
# pattern so no two look alike.
FOAM_HLSL = r"""
float2 P = UV * 2.0 - 1.0;
float R = length(P);
float2 G = UV * 10.0 + Seed * 37.0;
float2 I = floor(G);
float2 F = frac(G);
float D1 = 8.0;
float D2 = 8.0;
for (int Y = -1; Y <= 1; ++Y)
{
    for (int X = -1; X <= 1; ++X)
    {
        float2 C = float2(X, Y);
        float2 H = frac(sin(float2(dot(I + C, float2(127.1, 311.7)), dot(I + C, float2(269.5, 183.3)))) * 43758.5453);
        float D = length(C + H - F);
        if (D < D1) { D2 = D1; D1 = D; } else if (D < D2) { D2 = D; }
    }
}
float Film = 1.0 - smoothstep(0.03, 0.14, D2 - D1);
float2 Q = UV * 3.0 + Seed * 11.0;
float2 Q0 = floor(Q);
float2 Qf = frac(Q);
Qf = Qf * Qf * (3.0 - 2.0 * Qf);
float A = frac(sin(dot(Q0, float2(12.9898, 78.233))) * 43758.5453);
float B = frac(sin(dot(Q0 + float2(1, 0), float2(12.9898, 78.233))) * 43758.5453);
float C2 = frac(sin(dot(Q0 + float2(0, 1), float2(12.9898, 78.233))) * 43758.5453);
float D3 = frac(sin(dot(Q0 + float2(1, 1), float2(12.9898, 78.233))) * 43758.5453);
float Patch = lerp(lerp(A, B, Qf.x), lerp(C2, D3, Qf.x), Qf.y);
float Open = smoothstep(T * 0.9, T * 0.9 + 0.25, Patch);
float Edge = saturate((1.0 - R) * 2.5);
return Film * Open * Edge * pow(saturate(1.0 - T), 1.2);
"""


def lake_body(outline_cm, number):
    """Water_Lake<NN> (number from 1): a water body over a surveyed lake outline, given as world cm in plan, straight
    between its points (a curve would bulge past the banks) at a level just under its lowest bank. The terrain's
    definition must already hold the ground. Carve the beds with OpenGolfTerrainBuilder.sync_water_beds afterwards."""
    count = len(outline_cm)
    middle = ue.Vector(sum(p.x for p in outline_cm) / count, sum(p.y for p in outline_cm) / count, 0)
    body = ue.get_editor_subsystem(ue.EditorActorSubsystem).spawn_actor_from_class(ue.OpenGolfWaterBody, middle)
    body.set_actor_label(names.water_body(names.lake(number)))
    body.set_folder_path(names.WATER_BODY_FOLDER)
    set_outline(body, outline_cm)
    return body


def corrected_lakes(map_path):
    """The lake outlines of the course whose map is map_path (L_<Course>), in world cm, from its committed layout
    (Assets/Data/CourseDesign/<Course>/source_layout.json) with the author's corrections (corrections.json "water",
    water_trace.py). Water_Lake<NN> follows the NNth."""
    course = map_path.rsplit('/', 1)[1].removeprefix('L_')
    site = layout_snapshot.site_folder(course)
    layout = site / layout_snapshot.FILES[0]
    if not layout.is_file():
        raise RuntimeError(f'No committed layout for {course} at {layout}')
    fixes = site / 'corrections.json'
    corrected = course_corrections.apply(json.loads(layout.read_text(encoding='utf-8')),
                                         json.loads(fixes.read_text(encoding='utf-8')) if fixes.is_file() else None)
    return [[ue.Vector2D(*unreal_xy(p, 100)) for p in lake['outline_m']] for lake in corrected.get('water', [])]


def set_outline(body, outline_cm):
    """Lays a water body's outline on a lake outline, world cm in plan, straight between its points, and fits its level
    to the banks. Carve the beds with OpenGolfTerrainBuilder.sync_water_beds afterwards."""
    body.modify()
    outline = body.outline
    outline.modify()
    outline.set_spline_points([ue.Vector(p.x, p.y, 0) for p in outline_cm], ue.SplineCoordinateSpace.WORLD, False)
    for index in range(len(outline_cm)):
        outline.set_spline_point_type(index, ue.SplinePointType.LINEAR, False)
    outline.set_closed_loop(True, False)
    outline.update_spline()
    body.fit_level_to_banks()


# OpenGolfTerrainTiles::TileM: an imported course's ground is built in squares of this size, in terrain-local metres.
TILE_M = 64.0
# Rebuild a square that comes this close to a bed, so the squares either side of its edge agree.
TILE_REACH_M = 2.0


def bed_box(bed):
    """A bed's plan bounds in terrain metres, (x0, y0, x1, y1), out to what it changes: its outline, its bare shore and
    a natural bank's face and graded slope."""
    xs = [p.x for p in bed.outline_m]
    ys = [p.y for p in bed.outline_m]
    reach = max(bed.shore_min_width_m, bed.shore_max_width_m,
                max(bed.bank_slope_width_m, bed.grade_reach_m) if bed.natural_bank else 0.0)
    return min(xs) - reach, min(ys) - reach, max(xs) + reach, max(ys) + reach


def squares(boxes):
    """The ground squares, as (col, row), that boxes (terrain metres, as bed_box gives them) reach."""
    found = set()
    for x0, y0, x1, y1 in boxes:
        for col in range(math.floor((x0 - TILE_REACH_M) / TILE_M), math.floor((x1 + TILE_REACH_M) / TILE_M) + 1):
            for row in range(math.floor((y0 - TILE_REACH_M) / TILE_M), math.floor((y1 + TILE_REACH_M) / TILE_M) + 1):
                found.add((col, row))
    return sorted(found)


def rebuild_squares(area, root, tiles):
    """Rebuilds the course ground squares tiles ((col, row)) of the map whose content root is root."""
    with ue.ScopedSlowTask(len(tiles), 'Rebuilding the ground round the water') as task:
        for col, row in tiles:
            task.enter_progress_frame(1)
            # A bool function with an out parameter gives None when it fails, and otherwise its (empty) error.
            if ue.OpenGolfTerrainBuilder.build_course_tile(area, ue.IntPoint(col, row), names.generated_tiles(root), False) is None:
                raise RuntimeError(f'Could not rebuild the ground square {col},{row}')
    # Once, after the last square, rather than after each one.
    ue.OpenGolfTerrainBuilder.update_water_zone(area)


def pond_material():
    """MI_GolfPond: the plugin's lake surface, tinted as a golf course's pond. Its ripples are the plugin's, scaled by
    the wind at play (UOpenGolfWaterWaves)."""
    parent = ue.load_asset(LAKE_MATERIAL)
    if not parent:
        raise RuntimeError(f"{LAKE_MATERIAL} is missing: enable the Water plugin")
    pond = assets.material_instance(FOLDER, POND, parent)
    for name, value in (("Absorption", POND_ABSORPTION), ("Scattering", POND_SCATTERING), ("Water Albedo", POND_ALBEDO)):
        assets.MAT.set_material_instance_vector_parameter_value(pond, name, ue.LinearColor(*value))
    assets.MAT.update_material_instance(pond)
    return assets.save(pond)


def droplet():
    """M_WaterDroplet: lit, glassy drops of water, on the splash's mesh particles."""
    drop = assets.material(FOLDER, DROPLET)
    drop.set_editor_property("blend_mode", ue.BlendMode.BLEND_TRANSLUCENT)
    drop.set_editor_property("translucency_lighting_mode", ue.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    drop.set_editor_property("used_with_niagara_mesh_particles", True)
    assets.output(drop, assets.vector(drop, "Colour", assets.linear_color("E4EEF0"), "Droplet", 0), ue.MaterialProperty.MP_BASE_COLOR)
    assets.output(drop, assets.scalar(drop, "Opacity", 0.45, "Droplet", 1), ue.MaterialProperty.MP_OPACITY)
    assets.output(drop, assets.scalar(drop, "Roughness", 0.05, "Droplet", 2), ue.MaterialProperty.MP_ROUGHNESS)
    assets.output(drop, assets.scalar(drop, "Specular", 0.5, "Droplet", 3), ue.MaterialProperty.MP_SPECULAR)
    return assets.finish_material(drop)


def spray():
    """M_WaterSpray: a soft, pale drop on a sprite, lit by the light around it rather than as a surface, so a crowd of
    them reads as fine spray or mist. The particle's colour tints it and its alpha sets how pale each one is."""
    drop = assets.material(FOLDER, SPRAY)
    drop.set_editor_property("blend_mode", ue.BlendMode.BLEND_TRANSLUCENT)
    drop.set_editor_property("translucency_lighting_mode", ue.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
    drop.set_editor_property("used_with_niagara_sprites", True)
    shape = assets.custom(drop, "Drop", SPRAY_DROP_HLSL, {
        "UV": (assets.node(drop, ue.MaterialExpressionTextureCoordinate, "UV"), ""),
    }, ue.CustomMaterialOutputType.CMOT_FLOAT1)
    particle = assets.node(drop, ue.MaterialExpressionParticleColor, "ParticleColor")
    tint = assets.node(drop, ue.MaterialExpressionMultiply, "Tint")
    assets.connect(assets.vector(drop, "Colour", assets.linear_color("E8EEF0"), "Spray", 0), tint, "A")
    assets.connect(particle, tint, "B", "RGB")
    pale = assets.node(drop, ue.MaterialExpressionMultiply, "Pale")
    assets.connect(shape, pale, "A")
    assets.connect(particle, pale, "B", "A")
    opacity = assets.node(drop, ue.MaterialExpressionMultiply, "Opacity")
    assets.connect(pale, opacity, "A")
    assets.connect(assets.scalar(drop, "Opacity", 1.0, "Spray", 1), opacity, "B")
    assets.output(drop, tint, ue.MaterialProperty.MP_BASE_COLOR)
    assets.output(drop, opacity, ue.MaterialProperty.MP_OPACITY)
    assets.output(drop, assets.scalar(drop, "Roughness", 0.3, "Spray", 2), ue.MaterialProperty.MP_ROUGHNESS)
    return assets.finish_material(drop)


def foam():
    """M_WaterFoam: the froth left where a ball went in, on a flat mesh particle: lit films between bubbles that thin in
    patches and pop over the particle's life, no two patches alike."""
    froth = assets.material(FOLDER, FOAM)
    froth.set_editor_property("blend_mode", ue.BlendMode.BLEND_TRANSLUCENT)
    froth.set_editor_property("translucency_lighting_mode", ue.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    froth.set_editor_property("used_with_niagara_mesh_particles", True)
    mask = assets.custom(froth, "Froth", FOAM_HLSL, {
        "UV": (assets.node(froth, ue.MaterialExpressionTextureCoordinate, "UV"), ""),
        "T": (assets.node(froth, ue.MaterialExpressionParticleRelativeTime, "Age"), ""),
        "Seed": (assets.node(froth, ue.MaterialExpressionParticleRandom, "Seed"), ""),
    }, ue.CustomMaterialOutputType.CMOT_FLOAT1)
    opacity = assets.node(froth, ue.MaterialExpressionMultiply, "Opacity")
    assets.connect(mask, opacity, "A")
    assets.connect(assets.scalar(froth, "Opacity", 0.55, "Foam", 1), opacity, "B")
    assets.output(froth, assets.vector(froth, "Colour", assets.linear_color("EEF2F0"), "Foam", 0), ue.MaterialProperty.MP_BASE_COLOR)
    assets.output(froth, opacity, ue.MaterialProperty.MP_OPACITY)
    assets.output(froth, assets.scalar(froth, "Roughness", 0.35, "Foam", 2), ue.MaterialProperty.MP_ROUGHNESS)
    assets.output(froth, assets.scalar(froth, "Specular", 0.5, "Foam", 3), ue.MaterialProperty.MP_SPECULAR)
    return assets.finish_material(froth)


class _Splash:
    """Edits to FXS_WaterSplash through UOpenGolfNiagaraAuthoring. A setting that fails is collected, not raised, so one
    run reports them all; structural steps (emitters, compile) raise."""

    def __init__(self, system):
        self.tool = ue.OpenGolfNiagaraAuthoring
        self.system = system
        self.issues = []

    def must(self, result, what):
        if result:
            raise RuntimeError(f"FXS_WaterSplash {what}: {result}")

    def soft(self, result, what):
        if result:
            self.issues.append(f"{what}: {result}")
        return not result

    def set(self, emitter, script, module, name, value):
        tool, what = self.tool, f"{emitter} {module}.{name}"
        if isinstance(value, str):
            return self.soft(tool.set_expression(self.system, emitter, script, module, name, value), what)
        if isinstance(value, bool):
            return self.soft(tool.set_bool(self.system, emitter, script, module, name, value), what)
        if isinstance(value, int):
            return self.soft(tool.set_int(self.system, emitter, script, module, name, value), what)
        if isinstance(value, float):
            return self.soft(tool.set_float(self.system, emitter, script, module, name, value), what)
        if isinstance(value, ue.LinearColor):
            return self.soft(tool.set_color(self.system, emitter, script, module, name, value), what)
        if isinstance(value, ue.Vector2D):
            return self.soft(tool.set_vector2(self.system, emitter, script, module, name, value), what)
        return self.soft(tool.set_vector(self.system, emitter, script, module, name, value), what)

    def enum(self, emitter, script, module, name, value):
        return self.soft(self.tool.set_enum(self.system, emitter, script, module, name, value), f"{emitter} {module}.{name}")

    def module(self, emitter, script, path):
        asset = ue.load_asset(path)
        if not asset:
            self.issues.append(f"{path} is missing")
            return False
        return self.soft(self.tool.add_module(self.system, emitter, script, asset), f"{emitter} add {path}")

    def life(self, emitter, low, high):
        self.enum(emitter, "ParticleSpawnScript", "InitializeParticle", "Lifetime Mode", "Random")
        self.set(emitter, "ParticleSpawnScript", "InitializeParticle", "Lifetime Min", low)
        self.set(emitter, "ParticleSpawnScript", "InitializeParticle", "Lifetime Max", high)

    def speed(self, emitter, parameter, slowest):
        """Each drop's launch speed, between slowest and all of the parameter's."""
        self.set(emitter, "ParticleSpawnScript", "AddVelocity", "Velocity Speed", f"{parameter} * lerp({slowest}, 1.0, {DROP_RANDOM})")

    def mesh(self, emitter, mesh, material, facing):
        """Draws the emitter's particles as Mesh in Material in place of its sprites."""
        tool, system = self.tool, self.system
        self.must(tool.add_renderer(system, emitter, ue.load_class(None, "/Script/Niagara.NiagaraMeshRendererProperties")), f"{emitter} mesh renderer")
        self.must(tool.remove_renderer(system, emitter, 0), f"{emitter} remove sprites")
        self.soft(tool.set_renderer_properties(system, emitter, 0, '{"Meshes": [{"Mesh": {"refPath": "%s"}}], "bOverrideMaterials": true,'
                                               ' "OverrideMaterials": [{"ExplicitMat": {"refPath": "%s"}}], "FacingMode": "%s"}'
                                               % (mesh, material, facing)), f"{emitter} mesh renderer settings")
        return tool.get_renderer_properties(system, emitter, 0)

    def sprites(self, emitter, material, alignment):
        """Draws the emitter's sprites in Material, aligned as given (Unaligned faces the camera; VelocityAligned
        streaks them along their flight)."""
        tool, system = self.tool, self.system
        self.soft(tool.set_renderer_properties(system, emitter, 0, '{"Material": {"refPath": "%s"}, "Alignment": "%s"}' % (material, alignment)),
                  f"{emitter} sprite renderer settings")
        return tool.get_renderer_properties(system, emitter, 0)

    def burst(self, emitter, count, delay=0.0):
        self.set(emitter, "EmitterUpdateScript", "SpawnBurst_Instantaneous", "Spawn Count", count)
        self.set(emitter, "EmitterUpdateScript", "SpawnBurst_Instantaneous", "Spawn Time", delay)

    def cone(self, emitter, axis, angle, inner):
        self.set(emitter, "ParticleSpawnScript", "AddVelocity", "Cone Axis", axis)
        self.set(emitter, "ParticleSpawnScript", "AddVelocity", "Cone Angle", angle)
        self.set(emitter, "ParticleSpawnScript", "AddVelocity", "Inner Cone Angle", inner)

    def air(self, emitter, gravity, drag):
        self.set(emitter, "ParticleUpdateScript", "GravityForce", "Gravity", ue.Vector(0, 0, -gravity))
        self.set(emitter, "ParticleUpdateScript", "Drag", "Drag", drag)

    def kill_below_surface(self, emitter):
        if self.module(emitter, "ParticleUpdateScript", f"{MODULES}/Lifetime/KillParticles"):
            self.set(emitter, "ParticleUpdateScript", "KillParticles", "Kill Particles", BELOW_SURFACE)

    def sprite_size(self, emitter, low, high):
        self.enum(emitter, "ParticleSpawnScript", "InitializeParticle", "Sprite Size Mode", "Random Non-Uniform")
        self.set(emitter, "ParticleSpawnScript", "InitializeParticle", "Sprite Size Min", ue.Vector2D(low, low))
        self.set(emitter, "ParticleSpawnScript", "InitializeParticle", "Sprite Size Max", ue.Vector2D(high, high))

    def colour(self, emitter, alpha):
        self.set(emitter, "ParticleSpawnScript", "InitializeParticle", "Color", ue.LinearColor(1.0, 1.0, 1.0, alpha))

    def no_sprite_stretch(self, emitter):
        """Turns off the template's stretching of sprites by speed (meshes and flat patches are sized otherwise)."""
        self.soft(self.tool.set_module_enabled(self.system, emitter, "ParticleUpdateScript", "ScaleSpriteSizeBySpeed", False),
                  f"{emitter} sprite stretch off")


def material_ref(name):
    """The object path of one of this folder's materials, as a renderer takes it."""
    return f"{assets.asset_path(FOLDER, name)}.{name}"


def splash():
    """FXS_WaterSplash, rebuilt from the engine's burst templates (see the module docstring). Returns the system, the
    settings that did not take, and each emitter's resulting stack, for the build's report."""
    tool = ue.OpenGolfNiagaraAuthoring
    path = assets.asset_path(FOLDER, SPLASH)
    system = assets.check_owned(path)
    if system:
        # Emptied and rebuilt in place: deleting it and making it again in one session would break it (see Clear).
        edit = _Splash(system)
        edit.must(tool.clear(system), "clear")
    else:
        system = tool.create_system(SPLASH, f"{assets.MOUNT}/{FOLDER}", ue.load_asset(SPLASH_TEMPLATE_SYSTEM))
        if not system:
            raise RuntimeError(f"Could not create {path}")
        edit = _Splash(system)
        for emitter in ("LocationBasedRibbon", "DirectionalBurst"):
            edit.must(tool.remove_emitter(system, emitter), f"remove {emitter}")
    for name in USER_FLOATS:
        edit.must(tool.add_user_float(system, name, 0.0), name)
    for name, default in USER_VECTORS:
        edit.must(tool.add_user_vector(system, name, ue.Vector(*default)), name)

    template = ue.load_asset(SPLASH_TEMPLATE_EMITTER)
    drop_material = material_ref(DROPLET)
    spray_material = material_ref(SPRAY)
    renderers = {}
    for name, (count, speed, delay, slowest, axis, angle, inner, radius) in DROPS.items():
        edit.must(tool.add_emitter(system, template, name), f"add {name}")
        edit.burst(name, f"(int){count}", delay)
        # Long enough for any drop: each is gone where it falls back through the surface.
        edit.life(name, 2.5, 3.0)
        edit.enum(name, "ParticleSpawnScript", "InitializeParticle", "Mesh Scale Mode", "Random Uniform")
        edit.set(name, "ParticleSpawnScript", "InitializeParticle", "Mesh Uniform Scale Min", radius[0] / SPHERE_RADIUS_CM)
        edit.set(name, "ParticleSpawnScript", "InitializeParticle", "Mesh Uniform Scale Max", radius[1] / SPHERE_RADIUS_CM)
        edit.cone(name, axis, angle, inner)
        edit.speed(name, speed, slowest)
        edit.air(name, GRAVITY_CM_S2, DROP_DRAG_PER_S)
        # Drops, not paint: the engine sphere in the glassy water material, stretched a little along its flight.
        edit.no_sprite_stretch(name)
        if edit.module(name, "ParticleUpdateScript", f"{MODULES}/Size/ScaleMeshSizeBySpeed"):
            edit.set(name, "ParticleUpdateScript", "ScaleMeshSizeBySpeed", "Min Scale Factor", ue.Vector(1, 1, 1))
            edit.set(name, "ParticleUpdateScript", "ScaleMeshSizeBySpeed", "Max Scale Factor", ue.Vector(1.8, 1, 1))
            edit.set(name, "ParticleUpdateScript", "ScaleMeshSizeBySpeed", "Speed Threshold", 400.0)
        edit.kill_below_surface(name)
        renderers[name] = edit.mesh(name, SPHERE, drop_material, "Velocity")

    # Fine spray: many small, pale drops on the crown's cone, faster than its big ones and streaked along their flight,
    # so the crown reads as a sheet breaking into spray. Small drops feel the air more.
    edit.must(tool.add_emitter(system, template, "FineSpray"), "add FineSpray")
    edit.burst("FineSpray", "(int)User.FineSprayCount")
    edit.life("FineSpray", 2.5, 3.0)
    edit.sprite_size("FineSpray", *FINE_SPRAY_SIZE_CM)
    edit.colour("FineSpray", FINE_SPRAY_ALPHA)
    edit.cone("FineSpray", CROWN_AXIS, 40.0, 12.0)
    edit.speed("FineSpray", "User.FineSpraySpeed", 0.5)
    edit.air("FineSpray", GRAVITY_CM_S2, 1.2)
    edit.set("FineSpray", "ParticleUpdateScript", "ScaleColor", "ScaleA", False)
    edit.set("FineSpray", "ParticleUpdateScript", "ScaleSpriteSizeBySpeed", "Min Scale Factor", ue.Vector2D(1.0, 1.0))
    edit.set("FineSpray", "ParticleUpdateScript", "ScaleSpriteSizeBySpeed", "Max Scale Factor", ue.Vector2D(0.8, 4.0))
    edit.set("FineSpray", "ParticleUpdateScript", "ScaleSpriteSizeBySpeed", "Velocity Threshold", 600.0)
    edit.kill_below_surface("FineSpray")
    renderers["FineSpray"] = edit.sprites("FineSpray", spray_material, "VelocityAligned")

    # Mist: a fast plunge's few faint, broad puffs, slowing quickly in the air and carried off by the wind (an
    # acceleration that, against their drag, brings them to the wind's speed), fading as they go.
    edit.must(tool.add_emitter(system, template, "Mist"), "add Mist")
    edit.burst("Mist", "(int)User.MistCount", 0.02)
    edit.life("Mist", 0.9, 1.6)
    edit.sprite_size("Mist", *MIST_SIZE_CM)
    edit.colour("Mist", MIST_ALPHA)
    edit.cone("Mist", CROWN_AXIS, 50.0, 0.0)
    edit.speed("Mist", "User.CrownSpeed", 0.2)
    edit.air("Mist", 120.0, MIST_DRAG_PER_S)
    edit.no_sprite_stretch("Mist")
    if edit.module("Mist", "ParticleUpdateScript", f"{MODULES}/Forces/AccelerationForce"):
        edit.set("Mist", "ParticleUpdateScript", "AccelerationForce", "Acceleration",
                 f"float3(User.Wind.x, User.Wind.y, 0.0) * {100.0 * MIST_DRAG_PER_S}")
    renderers["Mist"] = edit.sprites("Mist", spray_material, "Unaligned")

    # Froth: one flat patch on the water where the ball went in, drifting with the surface and popping as it ages.
    edit.must(tool.add_emitter(system, template, "Foam"), "add Foam")
    edit.burst("Foam", "(User.FoamScale > 0.0) ? 1 : 0")
    edit.life("Foam", *FOAM_LIFE_S)
    edit.enum("Foam", "ParticleSpawnScript", "InitializeParticle", "Mesh Scale Mode", "Uniform")
    edit.set("Foam", "ParticleSpawnScript", "InitializeParticle", "Mesh Uniform Scale", "User.FoamScale")
    # Just over the surface, so the water does not cut through it.
    edit.set("Foam", "ParticleSpawnScript", "InitializeParticle", "UsePositionOffset", True)
    edit.set("Foam", "ParticleSpawnScript", "InitializeParticle", "Position Offset", ue.Vector(0, 0, 0.6))
    edit.cone("Foam", "normalize(float3(User.Wind.x, User.Wind.y, 0.0001))", 0.0, 0.0)
    edit.set("Foam", "ParticleSpawnScript", "AddVelocity", "Velocity Speed", f"length(float2(User.Wind.x, User.Wind.y)) * {FOAM_DRIFT}")
    edit.air("Foam", 0.0, 0.0)
    edit.no_sprite_stretch("Foam")
    renderers["Foam"] = edit.mesh("Foam", PLANE, material_ref(FOAM), "Default")

    edit.must(tool.compile(system), "compile")
    edit.must(tool.check_graphs(system), "graph links")
    report = "\n".join(f"== {name}\n{tool.describe(system, name)}\nRENDERER {renderers[name]}" for name in renderers)
    assets.save(system)
    return system, edit.issues, report


def retire():
    """Deletes the custom water's and rings' generated assets once nothing uses them (the maps must be rebuilt first,
    and the splash rebuilt without its old rings)."""
    for name in RETIRED:
        assets.delete_if_unreferenced(FOLDER, name)


def build():
    """Everything the water needs, in order: the pond surface, the drop, spray and froth materials, then the splash."""
    return pond_material(), droplet(), spray(), foam(), splash()
