"""Behavioural fingerprint of an UnrealConsole boot, for checking that startup reorders change nothing.

Runs a fixed list of checks (type lookups, engine asset loads, imports, asset creation, saving, AR rescans,
asset operations, levels) and records each one's status and a deterministic value. Two boots that behave the
same produce identical results files, so run_startup_regression.py can diff a candidate boot against a
baseline. A failing check is data, not an abort: the baseline itself may contain failures, and what matters is
that a reorder does not change them.

Writes into /Game/Regression, so run it against a throwaway -projectdir=, never a real project. The driver
creates one per run. Configured through the environment because -Script= passes no reliable arguments:
    UC_REGRESSION_OUT  results JSON path (rewritten after every check so a crash shows where it stopped)
    UC_REGRESSION_SRC  scratch directory for generated source files to import
    UC_REGRESSION_CRASHED  comma-separated checks an earlier boot died in; recorded as "crash", not rerun
"""

import json
import math
import os
import struct
import sys
import traceback
import wave
import zlib

import unreal

OUT_PATH = os.environ.get("UC_REGRESSION_OUT", "")
SRC_DIR = os.environ.get("UC_REGRESSION_SRC", "")
CRASHED = set(filter(None, os.environ.get("UC_REGRESSION_CRASHED", "").split(",")))

ROOT = "/Game/Regression"
IMPORT_DIR = ROOT + "/Imported"
CREATED_DIR = ROOT + "/Created"
OPS_DIR = ROOT + "/Ops"
MAP_PATH = ROOT + "/Maps/RegressionMap"

RESULTS = {"complete": False, "current": None, "checks": []}
STATE = {}


def write_results():
    if not OUT_PATH:
        return
    tmp = OUT_PATH + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(RESULTS, f, indent=1, sort_keys=True)
    os.replace(tmp, OUT_PATH)


def stable(value):
    """Reduce a value to something JSON-safe that is identical across equivalent runs."""
    if isinstance(value, float):
        return round(value, 3)
    if isinstance(value, (str, int, bool)) or value is None:
        return value
    if isinstance(value, dict):
        return {str(k): stable(v) for k, v in value.items()}
    if isinstance(value, (list, tuple, set)):
        return [stable(v) for v in value]
    if isinstance(value, unreal.Vector):
        return [round(value.x, 3), round(value.y, 3), round(value.z, 3)]
    if isinstance(value, unreal.Object):
        return value.get_path_name()
    return str(value)


def check(name, requires=()):
    """Decorator: run the check now and record it. A check whose prerequisite failed is recorded as skipped,
    so one early failure doesn't cascade into a page of unrelated diffs."""
    def run(fn):
        missing = [r for r in requires if not STATE.get(r)]
        entry = {"name": name}
        if name in CRASHED:
            entry["status"] = "crash"
            entry["value"] = None
        elif missing:
            entry["status"] = "skipped"
            entry["value"] = "requires " + ", ".join(missing)
        else:
            RESULTS["current"] = name
            write_results()
            unreal.log(f"startup_regression: BEGIN {name}")
            try:
                entry["value"] = stable(fn())
                entry["status"] = "pass"
                STATE[name] = True
            except Exception as exc:
                entry["status"] = "fail"
                entry["value"] = f"{type(exc).__name__}: {exc}"
                entry["traceback"] = traceback.format_exc().splitlines()[-6:]
            unreal.log(f"startup_regression: END {name} {entry['status']}")
        RESULTS["checks"].append(entry)
        RESULTS["current"] = None
        write_results()
        return fn
    return run


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def load(path):
    asset = unreal.load_asset(path)
    require(asset is not None, f"load_asset({path}) returned None")
    return asset


def asset_tools():
    return unreal.AssetToolsHelpers.get_asset_tools()


def editor_subsystem(cls):
    subsystem = unreal.get_editor_subsystem(cls)
    require(subsystem is not None, f"no {cls.__name__}")
    return subsystem


# --- Source files to import, generated so the test needs nothing from the depot ---------------------------------

def write_png(path, size=64):
    rows = b""
    for y in range(size):
        rows += b"\x00" + bytes(c for x in range(size) for c in (x * 4, y * 4, 128, 255))
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def write_obj(path):
    corners = [(x, y, z) for x in (-50, 50) for y in (-50, 50) for z in (-50, 50)]
    faces = [(1, 3, 4, 2), (5, 6, 8, 7), (1, 2, 6, 5), (3, 7, 8, 4), (1, 5, 7, 3), (2, 4, 8, 6)]
    lines = [f"v {x} {y} {z}" for x, y, z in corners]
    lines += ["vt 0 0", "vt 1 0", "vt 1 1", "vt 0 1"]
    lines += [f"f {a}/1 {b}/2 {c}/3 {d}/4" for a, b, c, d in faces]
    with open(path, "w", encoding="ascii") as f:
        f.write("\n".join(lines) + "\n")


def write_wav(path, seconds=0.25, rate=22050):
    with wave.open(path, "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(rate)
        frames = b"".join(struct.pack("<h", int(12000 * math.sin(2 * math.pi * 440 * i / rate))) for i in range(int(seconds * rate)))
        f.writeframes(frames)


def import_file(filename):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", os.path.join(SRC_DIR, filename).replace("\\", "/"))
    task.set_editor_property("destination_path", IMPORT_DIR)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", False)
    asset_tools().import_asset_tasks([task])
    paths = sorted(str(p) for p in task.get_editor_property("imported_object_paths"))
    require(paths, f"importing {filename} produced nothing")
    return paths


# --- Environment ---------------------------------------------------------------------------------------------

@check("env.python")
def _():
    return {"python": sys.version_info[:2], "engine": unreal.SystemLibrary.get_engine_version().split("-")[0]}


@check("env.editor_subsystem_available")
def _():
    STATE["editor"] = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem) is not None
    require(STATE["editor"], "no editor engine")
    return STATE["editor"]


# --- Type system and the on-demand Python resolver -------------------------------------------------------------

@check("types.core_classes")
def _():
    return [getattr(unreal, n).static_class().get_name() for n in ("Material", "Texture2D", "StaticMesh", "Blueprint", "World", "SoundWave")]


@check("types.resolver_unloaded_modules")
def _():
    # Types from modules boot does not start: each lookup either resolves through the on-demand resolver or not
    names = ("NiagaraSystem", "InterchangeGenericAssetsPipeline", "EditorAssetLibrary", "MaterialEditingLibrary",
             "BlueprintEditorLibrary", "StaticMeshEditorSubsystem", "LevelEditorSubsystem", "GameFeatureData",
             "PCGGraph", "ControlRigBlueprint")
    return {n: getattr(unreal, n, None) is not None for n in names}


@check("types.default_objects")
def _():
    cdo = unreal.get_default_object(unreal.StaticMeshComponent)
    return {"mobility": str(cdo.get_editor_property("mobility")), "cast_shadow": cdo.get_editor_property("cast_shadow")}


# --- Asset registry -------------------------------------------------------------------------------------------

@check("ar.engine_counts")
def _():
    ar = unreal.AssetRegistryHelpers.get_asset_registry()
    counts = {}
    for cls in ("Material", "Texture2D", "StaticMesh", "World"):
        flt = unreal.ARFilter(package_paths=["/Engine/BasicShapes", "/Engine/EngineMaterials", "/Engine/Maps"],
                              class_paths=[unreal.TopLevelAssetPath("/Script/Engine", cls)], recursive_paths=True)
        counts[cls] = len(ar.get_assets(flt))
    return counts


# --- Engine content loads -------------------------------------------------------------------------------------

@check("load.static_mesh")
def _():
    mesh = load("/Engine/BasicShapes/Cube.Cube")
    return {"lods": mesh.get_num_lods(), "verts": mesh.get_num_vertices(0), "tris": mesh.get_num_triangles(0),
            "materials": len(mesh.get_editor_property("static_materials"))}


@check("load.material")
def _():
    material = load("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial")
    return {"class": material.get_class().get_name(), "domain": str(material.get_editor_property("material_domain"))}


@check("load.texture")
def _():
    texture = load("/Engine/EngineResources/DefaultTexture.DefaultTexture")
    return [texture.blueprint_get_size_x(), texture.blueprint_get_size_y()]


@check("load.sound")
def _():
    sound = load("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing")
    return {"class": sound.get_class().get_name(), "duration": sound.get_editor_property("duration")}


@check("load.blueprint")
def _():
    blueprint = load("/Engine/EngineSky/BP_Sky_Sphere.BP_Sky_Sphere")
    return {"class": blueprint.get_class().get_name(), "generated": blueprint.generated_class().get_name()}


@check("load.world_package")
def _():
    world = load("/Engine/Maps/Entry.Entry")
    return world.get_class().get_name()


@check("load.plugin_blueprint_unstarted_module")
def _():
    # The parent class lives in AnimationModifiers, which the host doesn't start at boot; loading the Blueprint has to
    # start it, or the generated class comes back null
    blueprint = load("/AnimationLocomotionLibrary/AnimModifiers/SyncMarkerAnimModifier.SyncMarkerAnimModifier")
    generated = blueprint.generated_class()
    require(generated is not None, "the Blueprint loaded without its generated class")
    return {"generated": generated.get_name(), "is_modifier": unreal.MathLibrary.class_is_child_of(generated, unreal.AnimationModifier)}


# --- Imports --------------------------------------------------------------------------------------------------

@check("import.generate_sources")
def _():
    require(SRC_DIR, "UC_REGRESSION_SRC is not set")
    os.makedirs(SRC_DIR, exist_ok=True)
    write_png(os.path.join(SRC_DIR, "T_Regression.png"))
    write_obj(os.path.join(SRC_DIR, "SM_Regression.obj"))
    write_wav(os.path.join(SRC_DIR, "S_Regression.wav"))
    return sorted(os.listdir(SRC_DIR))


@check("import.texture", requires=("import.generate_sources",))
def _():
    paths = import_file("T_Regression.png")
    texture = load(paths[0])
    STATE["texture"] = texture
    return {"paths": paths, "class": texture.get_class().get_name(),
            "size": [texture.blueprint_get_size_x(), texture.blueprint_get_size_y()],
            "srgb": texture.get_editor_property("srgb")}


@check("import.static_mesh", requires=("import.generate_sources",))
def _():
    paths = import_file("SM_Regression.obj")
    meshes = [p for p in paths if isinstance(unreal.load_asset(p), unreal.StaticMesh)]
    require(meshes, f"no StaticMesh among {paths}")
    mesh = load(meshes[0])
    STATE["mesh"] = mesh
    box = mesh.get_bounding_box()
    return {"paths": paths, "lods": mesh.get_num_lods(), "verts": mesh.get_num_vertices(0),
            "tris": mesh.get_num_triangles(0), "bounds": [box.min, box.max]}


@check("import.sound", requires=("import.generate_sources", "editor"))
def _():
    # USoundFactory dereferences GEditor, so without the editor engine this is a crash, not a failure
    paths = import_file("S_Regression.wav")
    sound = load(paths[0])
    return {"paths": paths, "class": sound.get_class().get_name(), "duration": sound.get_editor_property("duration"),
            "channels": sound.get_editor_property("num_channels")}


# --- Asset creation -------------------------------------------------------------------------------------------

@check("create.material", requires=("editor",))
def _():
    # recompile_material refreshes open material instance editors through GEditor, so without the editor engine this crashes
    material = asset_tools().create_asset("M_Regression", CREATED_DIR, unreal.Material, unreal.MaterialFactoryNew())
    require(material is not None, "create_asset returned None")
    mel = unreal.MaterialEditingLibrary
    color = mel.create_material_expression(material, unreal.MaterialExpressionConstant3Vector, -400, 0)
    color.set_editor_property("constant", unreal.LinearColor(0.2, 0.4, 0.8, 1.0))
    mel.connect_material_property(color, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rough = mel.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -400, 200)
    rough.set_editor_property("parameter_name", "Roughness")
    rough.set_editor_property("default_value", 0.5)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    if STATE.get("texture"):
        sample = mel.create_material_expression(material, unreal.MaterialExpressionTextureSample, -400, 400)
        sample.set_editor_property("texture", STATE["texture"])
        mel.connect_material_property(sample, "RGB", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(material)
    STATE["material"] = material
    return {"expressions": mel.get_num_material_expressions(material),
            "scalar_params": sorted(str(n) for n in mel.get_scalar_parameter_names(material))}


@check("create.material_instance", requires=("create.material",))
def _():
    instance = asset_tools().create_asset("MI_Regression", CREATED_DIR, unreal.MaterialInstanceConstant,
                                          unreal.MaterialInstanceConstantFactoryNew())
    mel = unreal.MaterialEditingLibrary
    mel.set_material_instance_parent(instance, STATE["material"])
    mel.set_material_instance_scalar_parameter_value(instance, "Roughness", 0.25)
    return {"parent": instance.get_editor_property("parent").get_name(),
            "roughness": mel.get_material_instance_scalar_parameter_value(instance, "Roughness")}


@check("create.blueprint")
def _():
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", unreal.Actor)
    blueprint = asset_tools().create_asset("BP_Regression", CREATED_DIR, None, factory)
    require(blueprint is not None, "create_asset returned None")
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    generated = unreal.BlueprintEditorLibrary.generated_class(blueprint)
    require(generated is not None, "no generated class after compile")
    STATE["blueprint_class"] = generated
    return {"generated": generated.get_name(), "is_actor": unreal.MathLibrary.class_is_child_of(generated, unreal.Actor)}


@check("create.mesh_assign_material", requires=("import.static_mesh", "create.material"))
def _():
    mesh = STATE["mesh"]
    mesh.set_material(0, STATE["material"])
    return mesh.get_material(0).get_name()


# --- Saving and the asset registry's view of the saved files ---------------------------------------------------

# One check per asset: saving is where this host crashes most, and a crash should only cost that asset
SAVES = [("save.texture", IMPORT_DIR + "/T_Regression", "import.texture"),
         ("save.static_mesh", IMPORT_DIR + "/SM_Regression", "create.mesh_assign_material"),
         ("save.sound", IMPORT_DIR + "/S_Regression", "import.sound"),
         ("save.material", CREATED_DIR + "/M_Regression", "create.material"),
         ("save.material_instance", CREATED_DIR + "/MI_Regression", "create.material_instance"),
         ("save.blueprint", CREATED_DIR + "/BP_Regression", "create.blueprint")]

for save_name, save_path, save_requires in SAVES:
    @check(save_name, requires=(save_requires,))
    def _(path=save_path):
        require(unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False), f"save_asset({path}) failed")
        package = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()) + path[len("/Game/"):] + ".uasset"
        require(os.path.isfile(package) and os.path.getsize(package) > 0, f"{package} missing or empty after save")
        STATE["saved_any"] = True
        return path


@check("save.ar_rescan", requires=("saved_any",))
def _():
    ar = unreal.AssetRegistryHelpers.get_asset_registry()
    ar.scan_paths_synchronous([ROOT], True)
    assets = ar.get_assets_by_path(ROOT, recursive=True)
    return sorted(f"{a.package_name}:{a.asset_class_path.asset_name}" for a in assets)


@check("save.reload_after_gc", requires=("save.material",))
def _():
    unreal.SystemLibrary.collect_garbage()
    material = load(CREATED_DIR + "/M_Regression.M_Regression")
    return unreal.MaterialEditingLibrary.get_num_material_expressions(material)


# --- Asset operations -----------------------------------------------------------------------------------------

@check("ops.duplicate_rename_delete", requires=("save.material",))
def _():
    eal = unreal.EditorAssetLibrary
    source = CREATED_DIR + "/M_Regression"
    copy = OPS_DIR + "/M_Copy"
    renamed = OPS_DIR + "/M_Renamed"
    require(eal.duplicate_asset(source, copy) is not None, "duplicate_asset failed")
    require(eal.rename_asset(copy, renamed), "rename_asset failed")
    after_rename = {"copy": eal.does_asset_exist(copy), "renamed": eal.does_asset_exist(renamed)}
    require(eal.delete_asset(renamed), "delete_asset failed")
    return {"after_rename": after_rename, "after_delete": eal.does_asset_exist(renamed)}


@check("ops.referencers", requires=("create.material_instance", "save.ar_rescan"))
def _():
    ar = unreal.AssetRegistryHelpers.get_asset_registry()
    options = unreal.AssetRegistryDependencyOptions()
    return sorted(str(p) for p in ar.get_referencers(CREATED_DIR + "/M_Regression", options))


# --- Levels (need the editor engine) ---------------------------------------------------------------------------

@check("level.new_and_populate", requires=("editor",))
def _():
    levels = editor_subsystem(unreal.LevelEditorSubsystem)
    require(levels.new_level(MAP_PATH), "new_level failed")
    actors = editor_subsystem(unreal.EditorActorSubsystem)
    spawned = []
    if STATE.get("mesh"):
        mesh_actor = actors.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 100))
        mesh_actor.static_mesh_component.set_static_mesh(STATE["mesh"])
        mesh_actor.set_actor_label("RegressionMesh")
        spawned.append(mesh_actor.get_actor_label())
    if STATE.get("blueprint_class"):
        bp_actor = actors.spawn_actor_from_class(STATE["blueprint_class"], unreal.Vector(200, 0, 0))
        bp_actor.set_actor_label("RegressionBlueprint")
        spawned.append(bp_actor.get_actor_label())
    light = actors.spawn_actor_from_class(unreal.PointLight, unreal.Vector(0, 0, 300))
    light.set_actor_label("RegressionLight")
    spawned.append(light.get_actor_label())
    require(levels.save_current_level(), "save_current_level failed")
    return spawned


@check("level.load_engine_map", requires=("editor",))
def _():
    require(editor_subsystem(unreal.LevelEditorSubsystem).load_level("/Engine/Maps/Entry"), "load_level failed")
    return len(editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors())


@check("level.reload_saved_map", requires=("level.new_and_populate",))
def _():
    require(editor_subsystem(unreal.LevelEditorSubsystem).load_level(MAP_PATH), "load_level failed")
    actors = editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()
    return sorted(a.get_actor_label() for a in actors if a.get_actor_label().startswith("Regression"))


@check("level.place_asset", requires=("level.reload_saved_map",))
def _():
    # The asset route goes through UPlacementSubsystem's factories, unlike spawning from a class; it returns None
    # rather than failing when the subsystem or its factories are missing
    actor = editor_subsystem(unreal.EditorActorSubsystem).spawn_actor_from_object(load("/Engine/BasicShapes/Cube"), unreal.Vector(0, 300, 0))
    require(actor is not None, "spawn_actor_from_object returned None")
    return {"class": actor.get_class().get_name(), "mesh": actor.static_mesh_component.static_mesh.get_path_name()}


RESULTS["complete"] = True
write_results()
failed = [c["name"] for c in RESULTS["checks"] if c["status"] == "fail"]
unreal.log(f"startup_regression: {len(RESULTS['checks'])} checks, {len(failed)} failed: {failed}")
