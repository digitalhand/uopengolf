# SPDX-License-Identifier: MIT
"""Import an export manifest into /OpenGolfSavanna, or into the course plugin the manifest names.

    py "<project>/Plugins/OpenGolfSavanna/Scripts/ImportSavannaAssets.py" <export.json> [--materials-only | --textures-only] [--meshes=A,B]

The manifest comes from a Blender export script (for example blender/ExportJacaranda.py). It names
a content folder, the FBX meshes and, per material, its kind (card, solid or grass), texture layers and
an optional vertex-colour blend. Content goes in one folder per feature (Docs/ContentNaming.md): a material with a
`category` (for example Grass/Medium) uses <category>/Meshes, <category>/Materials and <category>/Textures, and other
manifests name one `folder` holding the same three. Asset names follow asset_naming.py: textures
T_<Asset>_<Part>_<Suffix>, instances MI_<Asset>_<Part>, and mesh parts SM_<Asset>_Canopy and SM_<Asset>_Collision,
whatever the manifest calls them. --materials-only keeps the
imported textures and meshes and rebuilds only the materials. --textures-only re-imports only the
textures in place, keeping tuned material instances and meshes. --meshes=A,B imports only those meshes and
reuses the existing material instances, for example the jacaranda's collision helpers without the tree.

A `tree` mesh gets Nanite shape preservation "Preserve Area", so its leaves keep their coverage in the
distance instead of thinning to shimmering specks. A card material with `alpha_coverage` (its clip value) gets an
opacity mask whose mips keep the share of texels above that value; sparse leaf cards otherwise average below the clip
and vanish from about 35 m.

A mesh entry with `nanite: false` and a `collision` mode is a hidden ball-contact helper: "complex"
collides on its triangles (a tree's wood) and "convex" keeps the FBX's single UCX_ hull (a canopy
volume that overlap queries can see inside).

A manifest with "mount", "content_dir" and "owner" (import_destination.py) imports into that plugin instead, for
art only one course uses, so its course pack carries it. Its material instances use this plugin's shared parents,
which the base game already has; they are loaded, never rebuilt. A material's "settings" (for example a Tint)
override the instance defaults below.
"""
from pathlib import Path
import importlib
import json
import sys

import unreal as ue

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import import_destination as destination
import savanna_assets as s
import asset_naming as names  # On the path once savanna_assets is imported.
import turf_palette as palette

s, destination = [importlib.reload(m) for m in (s, destination)]
a = s.a
# Tree canopies keep their leaf normals much further out than ground cover does.
CARD_SETTINGS = {"NormalStrength": 1.0, "NormalFadeStartCm": 3000.0, "NormalFadeEndCm": 8000.0, "AOStrength": 0.0,
                 "RoughnessMin": 0.6}
SOLID_SETTINGS = {"RoughnessMin": 0.5, "AOStrength": 0.0}
# The rough's look is calibrated with the turf palette against the owner's samples.
GRASS_SETTINGS = {"grass_medium_01": palette.ROUGH_GRASS}


def folders(entry, folder):
    """Content folders for a material's meshes, instance and textures."""
    if "category" in entry:
        return {kind: f"{entry['category']}/{kind}" for kind in ("Meshes", "Materials", "Textures")}
    return {kind: f"{folder}/{kind}" for kind in ("Meshes", "Materials", "Textures")}


def instance_name(material):
    return names.material_instance(material)


def layer_textures(layer, folder, suffix, reuse, coverage=None):
    """A layer's textures by material parameter; coverage is the material's alpha_coverage, for its opacity mask."""
    textures = {}
    normal = s.import_texture(layer["normal"], folder, "normal", reuse=reuse) if "normal" in layer else None
    textures["Albedo" + suffix] = s.import_texture(layer["albedo"], folder, "albedo", reuse=reuse)
    if "albedo_dry" in layer:
        textures["AlbedoDry"] = s.import_texture(layer["albedo_dry"], folder, "albedo_dry", reuse=reuse)
    if normal:
        textures["Normal" + suffix] = normal
    if "roughness" in layer:
        textures["Roughness" + suffix] = s.import_texture(layer["roughness"], folder, "roughness", normal, reuse=reuse)
    if not suffix:
        for role, parameter in (("ao", "AmbientOcclusion"), ("opacity", "Opacity")):
            if role in layer:
                textures[parameter] = s.import_texture(layer[role], folder, role, reuse=reuse,
                                                       coverage=coverage if role == "opacity" else None)
    return textures


def shared_parents(kinds):
    """This plugin's card and solid parents, as they are, for another plugin's instances."""
    if not kinds <= {"card", "solid", "textures"}:
        raise RuntimeError(f"Only card and solid materials import outside {s.MOUNT}, not {sorted(kinds)}")
    return {"card": s.required(f"{s.MOUNT}/Shared/Materials/M_SavannaCard"), "solid": s.required(f"{s.MOUNT}/Shared/Materials/M_SavannaSolid")}


def build_materials(manifest, folder, reuse, reuse_parents=False):
    kinds = {entry["kind"] for entry in manifest["materials"].values()}
    if reuse_parents or not destination.is_savanna(a.MOUNT):
        parents = shared_parents(kinds)
    else:
        s.white_mask(s.PROJECT / "Saved/AssetImport/OpenGolfSavanna/defaults")
        parents = {"card": s.card_material(), "solid": s.solid_material()}
    if "grass" in kinds:
        import savanna_grass
        parents["grass"] = importlib.reload(savanna_grass).grass_material()
    result = {}
    for name, entry in manifest["materials"].items():
        layers = entry["layers"]
        if entry["kind"] in ("card", "grass") and len(layers) != 1:
            raise RuntimeError(f"{name}: {entry['kind']} materials take one texture layer")
        textures = {}
        target = folders(entry, folder)
        for index, layer in enumerate(layers[:2]):
            textures.update(layer_textures(layer, target["Textures"], "" if index == 0 else "B", reuse,
                                           entry.get("alpha_coverage")))
        if entry["kind"] == "textures":
            continue  # textures for another material, such as the ground under the grass tiles
        if entry["kind"] == "grass":
            textures.setdefault("AlbedoDry", textures["Albedo"])
            settings = {key: a.linear_color(value) if isinstance(value, str) else value
                        for key, value in GRASS_SETTINGS.get(name, {}).items()}
            result[name] = s.instance(target["Materials"], instance_name(name), parents["grass"], textures, settings)
            continue
        settings = dict(CARD_SETTINGS if entry["kind"] == "card" else SOLID_SETTINGS)
        if entry.get("blend") == "vertex_red":
            settings["VertexBlend"] = 1.0
        if entry["kind"] == "card":
            settings["OpacityFromAlbedoAlpha"] = 1.0 if "opacity_alpha" in layers[0] else 0.0
        settings = destination.instance_settings(settings, entry.get("settings"))
        result[name] = s.instance(target["Materials"], instance_name(name), parents[entry["kind"]], textures, settings)
    return result


def import_textures(manifest, folder):
    """Re-import every texture in place; material instances and meshes keep their references and tuning."""
    textures = {}
    for entry in manifest["materials"].values():
        target = folders(entry, folder)
        for index, layer in enumerate(entry["layers"][:2]):
            textures.update({texture.get_path_name(): texture for texture in
                             layer_textures(layer, target["Textures"], "" if index == 0 else "B", False,
                                            entry.get("alpha_coverage")).values()})
    return textures


def existing_materials(manifest, folder):
    """The material instances an earlier import made, for importing meshes on their own."""
    result = {}
    for name, entry in manifest["materials"].items():
        if entry["kind"] == "textures":
            continue
        path = f"{a.MOUNT}/{folders(entry, folder)['Materials']}/{instance_name(name)}"
        material = ue.EditorAssetLibrary.load_asset(path)
        if not material:
            raise RuntimeError(f"Import the materials first: {path} is missing")
        result[name] = material
    return result


def configure_helper(mesh, item):
    """Collision settings for a hidden ball-contact helper; it is never drawn, so Nanite stays off."""
    subsystem = ue.get_editor_subsystem(ue.StaticMeshEditorSubsystem)
    nanite = mesh.get_editor_property("nanite_settings")
    if nanite.enabled:
        nanite.set_editor_property("enabled", False)
        subsystem.set_nanite_settings(mesh, nanite, True)
    body = mesh.get_editor_property("body_setup")
    if item["collision"] == "complex":
        for lod in range(mesh.get_num_lods()):
            for section in range(mesh.get_num_sections(lod)):
                if not subsystem.is_section_collision_enabled(mesh, lod, section):
                    subsystem.enable_section_collision(mesh, True, lod, section)
        body.set_editor_property("collision_trace_flag", ue.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
    elif item["collision"] == "convex":
        hulls = subsystem.get_convex_collision_count(mesh)
        if hulls != 1:
            raise RuntimeError(f"{item['name']}: expected one UCX_ hull, found {hulls}")
        body.set_editor_property("collision_trace_flag", ue.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX)
    else:
        raise RuntimeError(f"{item['name']}: unknown collision mode {item['collision']}")


def adopt_wood_proxy(manifest, folder, item):
    """Older wood proxies were duplicated from the tree in Unreal, so they lack the importer's owner tag.
    Adopt one only when its tree names it as the wood proxy."""
    path = f"{a.MOUNT}/{folders(manifest['materials'][item['materials'][0]], folder)['Meshes']}/{names.mesh(item['name'])}"
    library = ue.EditorAssetLibrary
    if item["kind"] != "tree_complex" or not library.does_asset_exist(path):
        return
    proxy = library.load_asset(path)
    if library.get_metadata_tag(proxy, "Generator") == a.OWNER:
        return
    for tree in (entry for entry in manifest["meshes"] if not entry.get("collision")):
        tree_path = path.rsplit("/", 1)[0] + "/" + names.mesh(tree["name"])
        if library.does_asset_exist(tree_path) and library.get_metadata_tag(library.load_asset(tree_path), "OpenGolf.WoodProxy") == path:
            library.set_metadata_tag(proxy, "Generator", a.OWNER)
            ue.log(f"SAVANNA_ADOPTED_WOOD_PROXY {path}")
            return


def import_meshes(manifest, folder, materials, only=None):
    meshes = []
    helpers = {item["kind"]: item for item in manifest["meshes"] if item.get("collision")}
    for item in manifest["meshes"]:
        if only and item["name"] not in only and names.mesh(item["name"]) not in only:
            continue
        vertex_colors = any(manifest["materials"][m].get("blend") == "vertex_red" for m in item["materials"])
        target = folders(manifest["materials"][item["materials"][0]], folder)
        adopt_wood_proxy(manifest, folder, item)
        mesh = a.import_asset(item["fbx"], target["Meshes"], names.mesh(item["name"]), mesh=True,
                              collision=item.get("collision") == "convex", vertex_colors=vertex_colors)
        slots = mesh.get_editor_property("static_materials")
        for index, slot in enumerate(slots):
            slot_name = str(slot.get_editor_property("material_slot_name"))
            key = destination.material_for_slot(slot_name, list(materials))
            if not key:
                raise RuntimeError(f"{item['name']}: no material for slot {slot_name}")
            mesh.set_material(index, materials[key])
        if item.get("collision"):
            configure_helper(mesh, item)
        else:
            nanite = mesh.get_editor_property("nanite_settings")
            # Simplified tree leaves otherwise shrink to sub-pixel specks: distant crowns look bare and shimmer.
            shape = ue.NaniteShapePreservation.PRESERVE_AREA if item.get("kind") == "tree" else None
            if not nanite.get_editor_property("enabled") or (
                    shape and nanite.get_editor_property("shape_preservation") != shape):
                nanite.set_editor_property("enabled", True)
                if shape:
                    nanite.set_editor_property("shape_preservation", shape)
                mesh.set_editor_property("nanite_settings", nanite)
        meshes.append(a.save(mesh))
        proxy = ue.EditorAssetLibrary.get_metadata_tag(mesh, "OpenGolf.WoodProxy")
        wood_item = helpers.get("tree_complex")
        if not proxy and wood_item and item.get("kind") == "tree":
            # A new tree: check its wood helper lines up and tag the tree with it, as a reimport would.
            proxy = f"{a.MOUNT}/{target['Meshes']}/{names.mesh(wood_item['name'])}"
        if proxy and not item.get("collision"):
            import tree_wood_collision
            wood = importlib.reload(tree_wood_collision)
            if not wood_item:
                raise RuntimeError(f"{item['name']} has a wood proxy, but the manifest has no collision mesh; "
                                   "re-export the tree")
            wood.proxy_mesh(mesh.get_path_name().split(".")[0], proxy, set(wood_item["slots"]))
            a.save(mesh)
        ue.log(f"SAVANNA_MESH {item['name']} slots={[str(x.get_editor_property('material_slot_name')) for x in slots]} "
               f"vertex_colors={vertex_colors}")
    return meshes


def main(argv, *, reuse_parents=False):
    """Species imports can reuse the shared parents without rebuilding other vegetation."""
    paths = [arg for arg in argv if not arg.startswith("--")]
    if len(paths) != 1:
        raise RuntimeError("Pass one export.json")
    manifest = json.loads(Path(paths[0]).read_text())
    reuse = "--materials-only" in argv
    only = next((set(arg.split("=", 1)[1].split(",")) for arg in argv if arg.startswith("--meshes=")), None)
    if only and not only <= {item["name"] for item in manifest["meshes"]}:
        raise RuntimeError(f"--meshes names a mesh the manifest does not have: {sorted(only)}")
    folder = manifest.get("folder", manifest.get("category"))
    mount, content_dir, owner = destination.destination(manifest, s.PROJECT)
    if "--textures-only" in argv:
        with s.course_helpers(mount, content_dir, owner):
            textures = import_textures(manifest, folder)
        ue.log(f"SAVANNA_IMPORT_COMPLETE folder={folder} textures={len(textures)} textures_only=True")
        return
    with s.course_helpers(mount, content_dir, owner):
        materials = existing_materials(manifest, folder) if only else build_materials(
            manifest, folder, reuse, reuse_parents)
        meshes = [] if reuse else import_meshes(manifest, folder, materials, only)
        # Rebuilt instances get their wind back (vegetation_wind_assignments.py).
        import ApplyVegetationWind
        importlib.reload(ApplyVegetationWind).apply_materials([mi.get_path_name() for mi in materials.values()])
    ue.log(f"SAVANNA_IMPORT_COMPLETE mount={mount} folder={folder} meshes={len(meshes)} materials={len(materials)} materials_only={reuse}")


if __name__ == "__main__":
    main(sys.argv[1:])
