# SPDX-License-Identifier: MIT
"""The course kit's water content, for the hybrid water (Docs/Architecture.md#water): Unreal's Water plugin draws the
surface, the shore and the view from under it; these are the course kit's own parts.

- MI_GolfPond: the plugin's lake surface (Water_Material_Lake), tinted as a golf course's pond, murky green-brown: the
  plugin's absorption is the distance each colour travels before it fades, so red goes first and green last.
- M_WaterDroplet: lit, glassy drops of water, which the splash flies on the engine sphere.
- M_WaterRipple: a ring on the surface, refracting and catching the sky where its crest bends the water.
- FXS_WaterSplash: the splash every ball that meets water throws up (UOpenGolfWaterEffects): a plunge's crown of drops
  and the jet that rises as the hole closes, a skip's spray ahead, and the rings spreading from the entry. Its shape
  comes from OpenGolfSplash::ShapeFor through user parameters; Niagara only flies and draws it.
- lake_body places a surveyed lake in the open level as a water body.

Python cannot set Niagara module inputs, so the splash is built through UOpenGolfNiagaraAuthoring (C++). It
keeps to edits that save cleanly: plain and expression inputs, modules, enums and renderers. Rebuilding
empties the splash and builds it again in place, and reapplies the materials' defaults, like the other course kit
builders. retire() deletes the
generated assets of the custom water this replaced, once nothing uses them.
"""
import unreal as ue

import asset_naming as names
import course_assets as assets

FOLDER = "Water"
POND = "MI_GolfPond"
DROPLET = "M_WaterDroplet"
RIPPLE = "M_WaterRipple"
SPLASH = "FXS_WaterSplash"
# The custom water's generated assets, which the plugin's surface, shore and underwater view replace.
RETIRED = ("M_Water", "M_Underwater", "M_WaterCaustics", "MPC_Water")

LAKE_MATERIAL = "/Water/Materials/WaterSurface/Water_Material_Lake"
POND_ABSORPTION = (60.0, 180.0, 90.0, 8.0)
POND_SCATTERING = (0.30, 0.70, 0.50, 0.5)
POND_ALBEDO = (0.55, 0.65, 0.55, 0.5)

SPLASH_TEMPLATE_SYSTEM = "/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst"
SPLASH_TEMPLATE_EMITTER = "/Niagara/DefaultAssets/Templates/Emitters/DirectionalBurst"
MODULES = "/Niagara/Modules/Update"
SPHERE = "/Engine/BasicShapes/Sphere.Sphere"
SPHERE_RADIUS_CM = 50.0
PLANE = "/Engine/BasicShapes/Plane.Plane"
# The rings' plane is 100 cm across at scale 1; RING_SCALE times User.RingScale is how wide the outer ring ends.
RING_SCALE = 2.0
RING_LIFE_S = 1.8
# A steady per-drop random from its id (the classic shader hash), as an expression can hold no random of its own.
DROP_RANDOM = "frac(sin(float(Particles.UniqueID) * 12.9898) * 43758.5453)"
# Each drop emitter: its count and speed parameters (set per splash), when the drops leave (s), the share of the speed
# the slowest drop leaves with, its cone (axis as HLSL, outer and inner angle from it, deg) and drop radii (cm). The
# kinematics are OpenGolfSplash's: a crown 55-80 deg up, leaning a little the way the ball travels; a jet straight up;
# a skip's spray 15-40 deg up, fanned about the path.
DROPS = {
    "Crown": ("User.CrownCount", "User.CrownSpeed", 0.0, 0.6, "normalize(float3(0.0, 0.0, 1.0) + 0.15 * User.Direction)", 35.0, 10.0, (0.4, 1.3)),
    "Jet": ("User.JetCount", "User.JetSpeed", 0.12, 0.65, "float3(0.0, 0.0, 1.0)", 3.0, 0.0, (0.6, 1.6)),
    "Spray": ("User.SprayCount", "User.SpraySpeed", 0.0, 0.4, "normalize(User.Direction * 0.887 + float3(0.0, 0.0, 0.462))", 35.0, 0.0, (0.3, 0.9)),
}
USER_FLOATS = ("User.CrownCount", "User.CrownSpeed", "User.JetCount", "User.JetSpeed", "User.SprayCount", "User.SpraySpeed", "User.RingScale")

# Three rings spread from the entry over the particle's life (T, 0 to 1), each inside the one before, fading as they go.
RIPPLE_RINGS_HLSL = r"""
float2 P = UV * 2.0 - 1.0;
float R = max(length(P), 1e-3);
float Lead = lerp(0.08, 0.95, sqrt(T));
float Width = 0.035 + 0.03 * T;
float Crest = 0.0;
float Slope = 0.0;
for (int I = 0; I < 3; ++I)
{
    float D = (R - Lead * (1.0 - 0.28 * I)) / Width;
    float Bump = exp(-D * D) * (1.0 - 0.3 * I);
    Crest += Bump;
    Slope += -2.0 * D * Bump;
}
float Fade = pow(saturate(1.0 - T), 1.5) * saturate((1.0 - R) * 14.0);
return float4(normalize(float3(P / R * Slope * Strength * Fade, 1.0)), saturate(Crest) * Fade);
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
    outline = body.outline
    outline.modify()
    outline.set_spline_points([ue.Vector(p.x, p.y, 0) for p in outline_cm], ue.SplineCoordinateSpace.WORLD, False)
    for index in range(count):
        outline.set_spline_point_type(index, ue.SplinePointType.LINEAR, False)
    outline.set_closed_loop(True, False)
    outline.update_spline()
    body.fit_level_to_banks()
    return body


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


def ripple():
    """M_WaterRipple: the rings spreading from a splash, on a flat mesh particle. Lit and glassy, so they show where
    their crests bend the water and catch the sky rather than as paint; they spread and fade over the particle's life."""
    ring = assets.material(FOLDER, RIPPLE)
    ring.set_editor_property("blend_mode", ue.BlendMode.BLEND_TRANSLUCENT)
    ring.set_editor_property("translucency_lighting_mode", ue.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    ring.set_editor_property("used_with_niagara_mesh_particles", True)
    rings = assets.custom(ring, "Rings", RIPPLE_RINGS_HLSL, {
        "UV": (assets.node(ring, ue.MaterialExpressionTextureCoordinate, "UV"), ""),
        "T": (assets.node(ring, ue.MaterialExpressionParticleRelativeTime, "Age"), ""),
        "Strength": (assets.scalar(ring, "Bend", 0.6, "Ripple", 2), ""),
    }, ue.CustomMaterialOutputType.CMOT_FLOAT4)
    normal = assets.node(ring, ue.MaterialExpressionComponentMask, "Normal", r=True, g=True, b=True, a=False)
    assets.connect(rings, normal, "")
    crest = assets.node(ring, ue.MaterialExpressionComponentMask, "Crest", r=False, g=False, b=False, a=True)
    assets.connect(rings, crest, "")
    opacity = assets.node(ring, ue.MaterialExpressionMultiply, "Opacity")
    assets.connect(crest, opacity, "A")
    assets.connect(assets.scalar(ring, "Opacity", 0.3, "Ripple", 1), opacity, "B")
    assets.output(ring, assets.vector(ring, "Colour", assets.linear_color("9FB2AE"), "Ripple", 0), ue.MaterialProperty.MP_BASE_COLOR)
    assets.output(ring, opacity, ue.MaterialProperty.MP_OPACITY)
    assets.output(ring, normal, ue.MaterialProperty.MP_NORMAL)
    assets.output(ring, assets.scalar(ring, "Roughness", 0.04, "Ripple", 3), ue.MaterialProperty.MP_ROUGHNESS)
    assets.output(ring, assets.scalar(ring, "Specular", 0.8, "Ripple", 4), ue.MaterialProperty.MP_SPECULAR)
    return assets.finish_material(ring)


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
    edit.must(tool.add_user_vector(system, "User.Direction", ue.Vector(1, 0, 0)), "User.Direction")

    template = ue.load_asset(SPLASH_TEMPLATE_EMITTER)
    drop_material = assets.asset_path(FOLDER, DROPLET)
    renderers = {}
    for name, (count, speed, delay, slowest, axis, angle, inner, radius) in DROPS.items():
        edit.must(tool.add_emitter(system, template, name), f"add {name}")
        edit.set(name, "EmitterUpdateScript", "SpawnBurst_Instantaneous", "Spawn Count", f"(int){count}")
        edit.set(name, "EmitterUpdateScript", "SpawnBurst_Instantaneous", "Spawn Time", delay)
        # Long enough for any drop: each is gone where it falls back through the surface.
        edit.life(name, 2.5, 3.0)
        edit.enum(name, "ParticleSpawnScript", "InitializeParticle", "Mesh Scale Mode", "Random Uniform")
        edit.set(name, "ParticleSpawnScript", "InitializeParticle", "Mesh Uniform Scale Min", radius[0] / SPHERE_RADIUS_CM)
        edit.set(name, "ParticleSpawnScript", "InitializeParticle", "Mesh Uniform Scale Max", radius[1] / SPHERE_RADIUS_CM)
        edit.set(name, "ParticleSpawnScript", "AddVelocity", "Cone Axis", axis)
        edit.set(name, "ParticleSpawnScript", "AddVelocity", "Cone Angle", angle)
        edit.set(name, "ParticleSpawnScript", "AddVelocity", "Inner Cone Angle", inner)
        edit.speed(name, speed, slowest)
        edit.set(name, "ParticleUpdateScript", "GravityForce", "Gravity", ue.Vector(0, 0, -981))
        edit.set(name, "ParticleUpdateScript", "Drag", "Drag", 0.6)
        # Drops, not paint: the engine sphere in the glassy water material, stretched a little along its flight.
        edit.soft(tool.set_module_enabled(system, name, "ParticleUpdateScript", "ScaleSpriteSizeBySpeed", False), f"{name} sprite stretch off")
        if edit.module(name, "ParticleUpdateScript", f"{MODULES}/Size/ScaleMeshSizeBySpeed"):
            edit.set(name, "ParticleUpdateScript", "ScaleMeshSizeBySpeed", "Min Scale Factor", ue.Vector(1, 1, 1))
            edit.set(name, "ParticleUpdateScript", "ScaleMeshSizeBySpeed", "Max Scale Factor", ue.Vector(1.8, 1, 1))
            edit.set(name, "ParticleUpdateScript", "ScaleMeshSizeBySpeed", "Speed Threshold", 400.0)
        if edit.module(name, "ParticleUpdateScript", f"{MODULES}/Lifetime/KillParticles"):
            edit.set(name, "ParticleUpdateScript", "KillParticles", "Kill Particles",
                     "Particles.Position.z < Engine.Owner.Position.z && Particles.Velocity.z < 0.0")
        renderers[name] = edit.mesh(name, SPHERE, f"{drop_material}.{DROPLET}", "Velocity")

    # The rings: one flat plane on the water, its material spreading three rings over its life.
    edit.must(tool.add_emitter(system, template, "Rings"), "add Rings")
    edit.set("Rings", "EmitterUpdateScript", "SpawnBurst_Instantaneous", "Spawn Count", 1)
    edit.life("Rings", RING_LIFE_S, RING_LIFE_S)
    edit.enum("Rings", "ParticleSpawnScript", "InitializeParticle", "Mesh Scale Mode", "Uniform")
    edit.set("Rings", "ParticleSpawnScript", "InitializeParticle", "Mesh Uniform Scale", f"User.RingScale * {RING_SCALE}")
    edit.set("Rings", "ParticleSpawnScript", "AddVelocity", "Velocity Speed", 0.0)
    # A centimetre over the surface, so the water does not cut through it.
    edit.set("Rings", "ParticleSpawnScript", "InitializeParticle", "UsePositionOffset", True)
    edit.set("Rings", "ParticleSpawnScript", "InitializeParticle", "Position Offset", ue.Vector(0, 0, 1))
    edit.set("Rings", "ParticleUpdateScript", "GravityForce", "Gravity", ue.Vector(0, 0, 0))
    edit.set("Rings", "ParticleUpdateScript", "Drag", "Drag", 0.0)
    edit.soft(tool.set_module_enabled(system, "Rings", "ParticleUpdateScript", "ScaleSpriteSizeBySpeed", False), "Rings stretch off")
    renderers["Rings"] = edit.mesh("Rings", PLANE, f"{assets.asset_path(FOLDER, RIPPLE)}.{RIPPLE}", "Default")
    edit.must(tool.compile(system), "compile")
    edit.must(tool.check_graphs(system), "graph links")
    report = "\n".join(f"== {name}\n{tool.describe(system, name)}\nRENDERER {renderers[name]}" for name in (*DROPS, "Rings"))
    assets.save(system)
    return system, edit.issues, report


def retire():
    """Deletes the custom water's generated assets once nothing uses them (the maps must be rebuilt first)."""
    for name in RETIRED:
        assets.delete_if_unreferenced(FOLDER, name)


def build():
    """Everything the water needs, in order: the pond surface, the drop and ring materials, then the splash."""
    return pond_material(), droplet(), ripple(), splash()
