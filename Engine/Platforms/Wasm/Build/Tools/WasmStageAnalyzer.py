#!/usr/bin/env python3
"""
WasmForge Web Stage Analyzer & Near-Lossless Lightweighting Preset Generator.

Analyzes a staged Unreal Engine 5.9 / WasmForge web build (<Stage>/Wasm), reports exact
raw vs Brotli wire-transfer sizes (including critical First-Paint boot payload), flags
zero-loss and near-lossless size reductions, and can emit ready-to-use project config
presets (lossless or balanced near-lossless).

Zero external dependencies (Python 3.9+ stdlib only).
"""

from __future__ import annotations

import argparse
import json
import re
import sys
import tempfile
from dataclasses import asdict, dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Tuple

MIB = 1024 * 1024
CHUNK_RE = re.compile(r"pakchunk(\d+)", re.IGNORECASE)
IGNORED_FILES = {".DS_Store", "Thumbs.db"}


@dataclass
class CategoryStats:
    file_count: int = 0
    raw_bytes: int = 0
    wire_bytes: int = 0
    missing_brotli_bytes: int = 0
    largest_files: List[Tuple[str, int, int]] = field(default_factory=list)


@dataclass
class Recommendation:
    tier: str  # "zero-loss" or "near-lossless"
    code: str
    title: str
    detail: str
    estimated_saving_mb: float


@dataclass
class StageReport:
    stage_dir: str
    total_files: int
    total_raw_bytes: int
    total_wire_bytes: int
    first_paint_wire_bytes: int
    est_load_sec_20mbps: float
    est_load_sec_100mbps: float
    detected_tiers: List[str]
    categories: Dict[str, dict]
    recommendations: List[dict]


def _classify_file(rel_posix: str) -> str:
    lower = rel_posix.lower()
    name = Path(rel_posix).name.lower()

    if name.endswith((".wasm", ".js", ".mjs")) and (
        "/binaries/wasm/" in lower or name.endswith(".wasm") or "-wasm-" in name
    ):
        return "wasm_binary"

    if name.endswith((".pak", ".utoc", ".ucas")):
        if "global." in name:
            return "boot_containers"
        m = CHUNK_RE.search(name)
        if m:
            chunk_id = int(m.group(1))
            return "boot_containers" if chunk_id == 0 else "streamed_chunks"
        if "shader" in name or "ushaderbytecode" in lower:
            return "tier_shaders"
        return "boot_containers"

    if "wasm-tiers.json" in name or "shader" in name or name.endswith(".ushaderbytecode"):
        return "tier_shaders"

    return "page_and_other"


def analyze_stage(stage_dir: Path) -> StageReport:
    stage_dir = stage_dir.resolve()
    if not stage_dir.is_dir():
        raise FileNotFoundError(f"Stage directory does not exist: {stage_dir}")

    # Collect all non-.br files alongside optional .br sibling sizes.
    all_files: Dict[str, Path] = {}
    br_sizes: Dict[str, int] = {}
    for p in sorted(stage_dir.rglob("*")):
        if not p.is_file() or p.name in IGNORED_FILES:
            continue
        rel = p.relative_to(stage_dir).as_posix()
        if rel.endswith(".br"):
            br_sizes[rel[:-3]] = p.stat().st_size
        elif rel.endswith(".gz"):
            # Track .gz only if no .br exists
            base = rel[:-3]
            if base not in br_sizes:
                br_sizes[base] = p.stat().st_size
        else:
            all_files[rel] = p

    cats: Dict[str, CategoryStats] = {
        "wasm_binary": CategoryStats(),
        "boot_containers": CategoryStats(),
        "streamed_chunks": CategoryStats(),
        "tier_shaders": CategoryStats(),
        "page_and_other": CategoryStats(),
    }

    dev_wasm_detected = False
    wasm_raw_total = 0
    boot_wire_total = 0
    chunk_count = 0

    for rel, path in all_files.items():
        raw_size = path.stat().st_size
        wire_size = br_sizes.get(rel, raw_size)
        has_compressed = rel in br_sizes
        cat_name = _classify_file(rel)
        cat = cats[cat_name]
        cat.file_count += 1
        cat.raw_bytes += raw_size
        cat.wire_bytes += wire_size
        if not has_compressed and raw_size >= 512 * 1024:
            cat.missing_brotli_bytes += raw_size
        cat.largest_files.append((rel, raw_size, wire_size))

        if cat_name == "wasm_binary" and rel.lower().endswith(".wasm"):
            wasm_raw_total += raw_size
            if "-development" in rel.lower() or "unrealgame.wasm" in rel.lower():
                dev_wasm_detected = True
        if cat_name == "streamed_chunks" and rel.lower().endswith((".ucas", ".pak")):
            chunk_count += 1
        if cat_name in ("wasm_binary", "boot_containers", "tier_shaders", "page_and_other"):
            boot_wire_total += wire_size

    for cat in cats.values():
        cat.largest_files.sort(key=lambda item: item[2], reverse=True)
        cat.largest_files = cat.largest_files[:5]

    # Inspect wasm-tiers.json if present to detect multi-tier shader bloat.
    detected_tiers: List[str] = []
    tiers_json = stage_dir / "wasm-tiers.json"
    if tiers_json.is_file():
        try:
            parsed = json.loads(tiers_json.read_text(encoding="utf-8"))
            if isinstance(parsed, dict):
                if isinstance(parsed.get("tiers"), list):
                    detected_tiers = [str(t) for t in parsed["tiers"]]
                elif isinstance(parsed.get("tiers"), dict):
                    detected_tiers = sorted(str(k) for k in parsed["tiers"].keys())
            elif isinstance(parsed, list):
                detected_tiers = [str(t) for t in parsed]
        except Exception:
            pass

    recs: List[Recommendation] = []

    # 1. Missing Brotli sidecars (zero-loss)
    missing_br_wasm = cats["wasm_binary"].missing_brotli_bytes
    if missing_br_wasm > 0:
        recs.append(
            Recommendation(
                tier="zero-loss",
                code="MISSING_BROTLI_WASM",
                title="Pre-compress .wasm/.js with Brotli quality 11",
                detail=(
                    f"{missing_br_wasm / MIB:.1f} MiB of Wasm/JS binaries have no .br sidecar. "
                    "Set BrotliQualityRelease=11 in Platforms/Wasm/Config/WasmEngine.ini and serve .br on your CDN."
                ),
                estimated_saving_mb=round((missing_br_wasm * 0.68) / MIB, 1),
            )
        )

    # 2. Development / unoptimized .wasm binary (zero-loss)
    if dev_wasm_detected or wasm_raw_total > 45 * MIB:
        recs.append(
            Recommendation(
                tier="zero-loss",
                code="WASM_BINARY_SIZE",
                title="Build Shipping with ThinLTO, SizeOpt, and stripped DWARF",
                detail=(
                    f"Raw .wasm payload is {wasm_raw_total / MIB:.1f} MiB"
                    + (" (Development build detected)." if dev_wasm_detected else ".")
                    + " Package with -clientconfig=Shipping -WasmLTO=thin -WasmSizeOpt -WasmStripLinkDebugInfo "
                    "and disable unused engine plugins in your .uproject."
                ),
                estimated_saving_mb=round((cats["wasm_binary"].wire_bytes * 0.35) / MIB, 1),
            )
        )

    # 3. Monolithic pakchunk0 without spatial chunking (zero-loss for first-paint!)
    boot_container_wire = cats["boot_containers"].wire_bytes
    if boot_container_wire > 120 * MIB and chunk_count == 0:
        recs.append(
            Recommendation(
                tier="zero-loss",
                code="MONOLITHIC_BOOT_PAK",
                title="Split World Partition assets into on-demand spatial chunks",
                detail=(
                    f"Boot containers total {boot_container_wire / MIB:.1f} MiB with 0 streamed chunks. "
                    "Run Engine/Platforms/Wasm/Build/Tools/WasmSpatialChunks.py to move non-spawn cells into "
                    "pakchunk1+ so browsers download only the spawn neighborhood before first frame."
                ),
                estimated_saving_mb=round((boot_container_wire * 0.60) / MIB, 1),
            )
        )

    # 4. Multi-tier shader overhead (zero-loss if desktop-only showcase)
    if len(detected_tiers) >= 2:
        recs.append(
            Recommendation(
                tier="zero-loss",
                code="MULTI_TIER_SHADERS",
                title="Cook only the WebGPU shader tier(s) your deployment targets",
                detail=(
                    f"Detected {len(detected_tiers)} cooked tiers ({', '.join(detected_tiers)}). "
                    "For desktop-only showcases or digital twins, disable extra mobile deferred shaders "
                    "(bTargetMobileDeferredTier=False) to avoid shipping duplicate shader libraries."
                ),
                estimated_saving_mb=round((max(cats["tier_shaders"].wire_bytes, boot_container_wire * 0.08)) / MIB, 1),
            )
        )

    # 5. Oodle Leviathan + Perceptual Texture LODGroup capping (near-lossless)
    total_container_wire = cats["boot_containers"].wire_bytes + cats["streamed_chunks"].wire_bytes
    if total_container_wire > 40 * MIB:
        recs.append(
            Recommendation(
                tier="zero-loss",
                code="OODLE_LEVIATHAN",
                title="Upgrade IoStore compression from Kraken to Oodle Leviathan Optimal2",
                detail=(
                    "Set PackageCompressionMethod=Leviathan and PackageCompressionCommandlineOptions=-compressionlevel=Optimal2 "
                    "in Config/DefaultGame.ini for 10-18% smaller bit-exact lossless .ucas containers."
                ),
                estimated_saving_mb=round((total_container_wire * 0.14) / MIB, 1),
            )
        )
        recs.append(
            Recommendation(
                tier="near-lossless",
                code="PERCEPTUAL_TEXTURE_LOD_CAP",
                title="Apply perceptual MaxLODSize caps in WasmDeviceProfiles.ini",
                detail=(
                    "Keep Hero/Character/UI/Skybox textures at 2048, cap World Albedo/Normal at 1024-2048, "
                    "and cap Roughness/Metallic/AO masks (WorldSpecular) at 512-1024. Cuts texture payload 40-60% "
                    "with <1% perceptual difference at 1080p-1440p. Run `--emit-preset balanced` to generate ready-to-use INI."
                ),
                estimated_saving_mb=round((total_container_wire * 0.45) / MIB, 1),
            )
        )

    total_raw = sum(c.raw_bytes for c in cats.values())
    total_wire = sum(c.wire_bytes for c in cats.values())
    # Wire speed estimates (20 Mbps = 2.5 MB/s, 100 Mbps = 12.5 MB/s)
    est_20 = round(boot_wire_total / (20_000_000 / 8), 1)
    est_100 = round(boot_wire_total / (100_000_000 / 8), 1)

    return StageReport(
        stage_dir=str(stage_dir),
        total_files=len(all_files),
        total_raw_bytes=total_raw,
        total_wire_bytes=total_wire,
        first_paint_wire_bytes=boot_wire_total,
        est_load_sec_20mbps=est_20,
        est_load_sec_100mbps=est_100,
        detected_tiers=detected_tiers,
        categories={k: asdict(v) for k, v in cats.items()},
        recommendations=[asdict(r) for r in recs],
    )


def generate_preset_files(profile: str) -> Dict[str, str]:
    valid_profiles = ("lossless", "balanced", "domestic-safe", "domestic-perf", "xinchuang-loongson", "xinchuang-arm64", "xinchuang-harmony")
    if profile not in valid_profiles:
        raise ValueError(f"Unsupported profile: {profile!r} (expected one of {valid_profiles})")

    domestic_extra_engine = ""
    if profile == "domestic-safe":
        domestic_extra_engine = """
; WasmForge Domestic GPU Conservative Safe & Zero-Black-Frame Profile
; Target hardware: Jingjia Micro (JM9/JM11), Glenfly (Arise), Zhaoxin, Huawei Maleoon, Loongson (Windows / UOS / Kylin).
; - Keep Mobile Deferred (ES3_1_DEFERRED) enabled as the golden PBR tier (zero subgroups / tier2 / 16-storage-buffer requirements).
; - Keep r.WebGPU.ZeroBlackFrame=1 so loading-cover prewarm stays fast & async while live draws NEVER skip (0 transient black blocks).
; - Enable RenderBundles, disable per-pass timestamp barriers & occlusion query pass splits, and keep 16-bit targets at 64-bit half-float.
bTargetMobileDeferredTier=True

[ConsoleVariables]
r.WebGPU.ZeroBlackFrame=1
r.WebGPU.RenderBundles=1
r.WebGPU.Unorm16AsFloat32=0
r.WebGPU.GPUFrameTime=0
r.AllowOcclusionQueries=0
r.SSR.Quality=0

[WebGPU.SM5]
r.Lumen.Reflections.Allow=0
r.SSR.Quality=0
r.AntiAliasingMethod=2
"""
    elif profile == "domestic-perf":
        domestic_extra_engine = """
; WasmForge Domestic Discrete GPU Performance Unlock & Zero-Black-Frame Profile
; Target hardware: Moore Threads (MTT S80/S70/S4000/S3000/X300), Innosilicon (Fenghua), Biren, MetaX, Lisuan (Windows / UOS / Kylin).
; - Unlocks 768 MB texture streaming pool (lifting UE's 192 MB phone-tab cap on Mobile Deferred), RenderBundles on all tiers,
;   and 100% crisp resolution while keeping ZeroBlackFrame=1 and avoiding driver-sensitive SSR/timestamp stalls.
bTargetMobileDeferredTier=True

[ConsoleVariables]
r.WebGPU.ZeroBlackFrame=1
r.WebGPU.RenderBundles=1
r.WebGPU.Unorm16AsFloat32=0
r.WebGPU.GPUFrameTime=0
r.WebGPU.DomesticPrewarmBatchLimit=8
r.Streaming.PoolSize=768
r.ScreenPercentage=100
r.SSR.Quality=0

[WebGPU.SM5]
r.Lumen.Reflections.Allow=0
r.SSR.Quality=0
r.AntiAliasingMethod=2
"""
    elif profile == "xinchuang-loongson":
        domestic_extra_engine = """
; WasmForge Xinchuang Loongson (LoongArch64 3A5000/3A6000/3C6000 + 7A2000/9A1000/LG100/JM9) Profile
; - Keeps Mobile Deferred + Forward fallback, avoids 16 KiB page pthread bloat (-WebWorkerThreads=2).
; - Anti-TDR prewarm batch cap + Compatibility Mode safe settings (no occlusion query stalls / volumetric fog).
bTargetMobileDeferredTier=True

[ConsoleVariables]
r.WebGPU.ZeroBlackFrame=1
r.WebGPU.RenderBundles=1
r.WebGPU.Unorm16AsFloat32=0
r.WebGPU.GPUFrameTime=0
r.WebGPU.DomesticPrewarmBatchLimit=6
r.AllowOcclusionQueries=0
r.Shadow.MaxCSMResolution=1024
r.VolumetricFog=0
r.MotionBlurQuality=0
r.SSR.Quality=0
r.Streaming.PoolSize=384
"""
    elif profile == "xinchuang-arm64":
        domestic_extra_engine = """
; WasmForge Xinchuang ARM64 (Kunpeng 920 / Phytium D2000 / S5000C / Kirin) Profile
; - Supports dual BC+ASTC texture sets (-WasmAddTextureSet bc=texture-compression-bc;astc=texture-compression-astc).
; - Caps idle worker threads on 64/128-core servers via WasmPlatformMisc / wasm-profile.js.
bTargetMobileDeferredTier=True

[ConsoleVariables]
r.WebGPU.ZeroBlackFrame=1
r.WebGPU.RenderBundles=1
r.WebGPU.Unorm16AsFloat32=0
r.WebGPU.GPUFrameTime=0
r.WebGPU.DomesticPrewarmBatchLimit=8
r.AllowOcclusionQueries=0
r.Mobile.MSAA=1
r.SSR.Quality=0
r.Streaming.PoolSize=512
"""
    elif profile == "xinchuang-harmony":
        domestic_extra_engine = """
; WasmForge HarmonyOS PC / ArkWeb (5.x M114 / 6.0 M132 + Huawei Maleoon TBDR) Profile
; - Optimized for ArkWeb M132 (unorm8x4 vertex fallback), ASTC textures, and dual-arch wasm32 auto-routing (-WasmDualArch).
; - TBDR-friendly settings: MSAA=1, zero occlusion query stalls, zero-black-frame sync live draws.
bTargetMobileDeferredTier=True

[ConsoleVariables]
r.WebGPU.ZeroBlackFrame=1
r.WebGPU.RenderBundles=1
r.WebGPU.Unorm16AsFloat32=0
r.WebGPU.GPUFrameTime=0
r.WebGPU.DomesticPrewarmBatchLimit=6
r.AllowOcclusionQueries=0
r.Mobile.MSAA=1
r.Shadow.MaxCSMResolution=1024
r.SSR.Quality=0
r.Streaming.PoolSize=384
"""

    wasm_engine = """; WasmForge Lightweighting Preset ({profile})
; Place at <Project>/Platforms/Wasm/Config/WasmEngine.ini

[/Script/WasmTargetPlatform.WasmTargetSettings]
; Keep IoStore containers compressed with Oodle (native Wasm decoder) and high-ratio Brotli for .wasm/.js
bCompressContainers=True
BrotliQualityRelease=11
; Omit unused ICU tables & extra cultures unless your game dynamically switches locales at runtime
bStageOnlyNativeCultureWithoutICU=True
; Desktop showcase projects that do not target mobile deferred can set this to False to trim shader libraries
; bTargetMobileDeferredTier=False
{domestic_extra_engine}
[/Script/Engine.RendererSettings]
; Keep Nanite disabled on standard web cooks so only compact fallback meshes are staged (opt in explicitly if needed)
r.Nanite.ProjectEnabled=False

[Audio]
; RAD Audio (RADA) halves wave payload vs Bink with transparent quality
FallbackFormat=RADA
PlatformFormat=RADA
PlatformStreamingFormat=RADA
""".format(profile=profile, domestic_extra_engine=domestic_extra_engine)

    default_game = """; WasmForge Lossless IoStore Compression Preset ({profile})
; Merge into <Project>/Config/DefaultGame.ini

[/Script/UnrealEd.ProjectPackagingSettings]
bCompressed=True
PackageCompressionFormat=Oodle
PackageCompressionMethod=Leviathan
PackageCompressionCommandlineOptions=-compressionlevel=Optimal2
bShareMaterialShaderCode=True
bSharedMaterialNativeLibraries=True
bCookMapsOnly=True
""".format(profile=profile)

    if profile == "lossless":
        device_profiles = """; WasmForge Lossless Device Profile ({profile})
; Place at <Project>/Platforms/Wasm/Config/WasmDeviceProfiles.ini
; Keeps 100% original texture resolutions; all savings come from Shipping+ThinLTO+SizeOpt+Brotli-11+Oodle Leviathan+RADA.

[Wasm_Desktop DeviceProfile]
DeviceType=Wasm
BaseProfileName=Wasm_Desktop
+CVars=r.Streaming.DropMips=0
""".format(profile=profile)
    else:
        device_profiles = """; WasmForge Balanced Near-Lossless Device Profile ({profile})
; Place at <Project>/Platforms/Wasm/Config/WasmDeviceProfiles.ini
; Perceptual LODGroup capping: preserves 2048px sharpness on Hero/Characters/UI/Sky while trimming
; sub-pixel 4K diffuse/roughness/AO waste (typically 45-65% smaller containers with <1% perceptual diff).

[Wasm_Desktop DeviceProfile]
DeviceType=Wasm
BaseProfileName=Wasm_Desktop
+TextureLODGroups=(Group=TEXTUREGROUP_World,MinLODSize=1,MaxLODSize=2048,LODBias=0,MinMagFilter=aniso,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_WorldNormalMap,MinLODSize=1,MaxLODSize=1024,LODBias=0,MinMagFilter=aniso,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_WorldSpecular,MinLODSize=1,MaxLODSize=1024,LODBias=0,MinMagFilter=aniso,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_Character,MinLODSize=1,MaxLODSize=2048,LODBias=0,MinMagFilter=aniso,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_CharacterNormalMap,MinLODSize=1,MaxLODSize=2048,LODBias=0,MinMagFilter=aniso,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_CharacterSpecular,MinLODSize=1,MaxLODSize=1024,LODBias=0,MinMagFilter=aniso,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_Weapon,MinLODSize=1,MaxLODSize=2048,LODBias=0,MinMagFilter=aniso,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_Vehicle,MinLODSize=1,MaxLODSize=2048,LODBias=0,MinMagFilter=aniso,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_Effects,MinLODSize=1,MaxLODSize=1024,LODBias=0,MinMagFilter=linear,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_Skybox,MinLODSize=1,MaxLODSize=2048,LODBias=0,MinMagFilter=linear,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_Lightmap,MinLODSize=1,MaxLODSize=1024,LODBias=0,MinMagFilter=linear,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_Shadowmap,MinLODSize=1,MaxLODSize=1024,LODBias=0,MinMagFilter=linear,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_Terrain_Heightmap,MinLODSize=1,MaxLODSize=2048,LODBias=0,MinMagFilter=linear,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_Terrain_Weightmap,MinLODSize=1,MaxLODSize=1024,LODBias=0,MinMagFilter=linear,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_UI,MinLODSize=1,MaxLODSize=2048,LODBias=0,MinMagFilter=linear,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)

[Wasm_Mobile DeviceProfile]
DeviceType=Wasm
BaseProfileName=Wasm_Mobile
+TextureLODGroups=(Group=TEXTUREGROUP_World,MinLODSize=1,MaxLODSize=1024,LODBias=1,MinMagFilter=linear,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_WorldNormalMap,MinLODSize=1,MaxLODSize=512,LODBias=1,MinMagFilter=linear,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_WorldSpecular,MinLODSize=1,MaxLODSize=512,LODBias=1,MinMagFilter=linear,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
+TextureLODGroups=(Group=TEXTUREGROUP_Character,MinLODSize=1,MaxLODSize=1024,LODBias=0,MinMagFilter=linear,MipFilter=point,MipGenSettings=TMGS_SimpleAverage)
""".format(profile=profile)

    return {
        "Platforms/Wasm/Config/WasmEngine.ini": wasm_engine,
        "Platforms/Wasm/Config/WasmDeviceProfiles.ini": device_profiles,
        "Config/WasmForgeLightweight.DefaultGame.snippet.ini": default_game,
    }


def _print_report(report: StageReport) -> None:
    print(f"WasmForge Stage Size Analysis: {report.stage_dir}")
    print(
        f"  Total Raw: {report.total_raw_bytes / MIB:.2f} MiB | "
        f"Total Wire (.br): {report.total_wire_bytes / MIB:.2f} MiB | "
        f"First-Paint Wire: {report.first_paint_wire_bytes / MIB:.2f} MiB"
    )
    print(
        f"  Estimated First-Paint Transfer: {report.est_load_sec_20mbps:.1f}s @ 20 Mbps | "
        f"{report.est_load_sec_100mbps:.1f}s @ 100 Mbps"
    )
    if report.detected_tiers:
        print(f"  Cooked WebGPU Tiers: {', '.join(report.detected_tiers)}")
    print("\nBreakdown by Category:")
    for name, cat in report.categories.items():
        print(
            f"  - {name:<16} files={cat['file_count']:<4} "
            f"raw={cat['raw_bytes'] / MIB:7.2f} MiB  wire={cat['wire_bytes'] / MIB:7.2f} MiB"
        )
    if report.recommendations:
        print("\nPrioritized Lightweighting Recommendations:")
        for rec in report.recommendations:
            print(
                f"  [{rec['tier'].upper()}] {rec['title']} "
                f"(~{rec['estimated_saving_mb']:.1f} MiB est. saving)\n"
                f"      {rec['detail']}"
            )


def _run_self_test() -> int:
    with tempfile.TemporaryDirectory(prefix="wasmforge_stage_test_") as tmp:
        stage = Path(tmp) / "Wasm"
        (stage / "MyGame" / "Binaries" / "Wasm").mkdir(parents=True)
        (stage / "MyGame" / "Content" / "Paks").mkdir(parents=True)

        # Synthetic heavy Development build lacking .br on wasm and monolithic pakchunk0
        (stage / "MyGame" / "Binaries" / "Wasm" / "MyGame-Wasm-Development.wasm").write_bytes(b"\0" * (60 * MIB))
        (stage / "MyGame" / "Binaries" / "Wasm" / "MyGame-Wasm-Development.js").write_bytes(b"a" * (2 * MIB))
        (stage / "MyGame" / "Binaries" / "Wasm" / "MyGame-Wasm-Development.js.br").write_bytes(b"b" * (400 * 1024))
        (stage / "MyGame" / "Content" / "Paks" / "global.ucas").write_bytes(b"\0" * (10 * MIB))
        (stage / "MyGame" / "Content" / "Paks" / "pakchunk0-Wasm.ucas").write_bytes(b"\0" * (180 * MIB))
        (stage / "wasm-tiers.json").write_text(json.dumps({"tiers": ["forward", "deferred", "desktop"]}), encoding="utf-8")
        (stage / "index.html").write_text("<html></html>", encoding="utf-8")

        report = analyze_stage(stage)
        codes = {r["code"] for r in report.recommendations}
        assert report.total_raw_bytes == (60 + 2 + 10 + 180) * MIB + len("<html></html>") + (stage / "wasm-tiers.json").stat().st_size
        assert "MISSING_BROTLI_WASM" in codes, f"Expected MISSING_BROTLI_WASM in {codes}"
        assert "WASM_BINARY_SIZE" in codes, f"Expected WASM_BINARY_SIZE in {codes}"
        assert "MONOLITHIC_BOOT_PAK" in codes, f"Expected MONOLITHIC_BOOT_PAK in {codes}"
        assert "MULTI_TIER_SHADERS" in codes, f"Expected MULTI_TIER_SHADERS in {codes}"
        assert "OODLE_LEVIATHAN" in codes and "PERCEPTUAL_TEXTURE_LOD_CAP" in codes
        print("PASS: heavy Development monolithic stage triggers all 6 zero-loss & near-lossless checks")

        # Now test an optimized Shipping spatially-chunked stage
        opt = Path(tmp) / "WasmOpt"
        (opt / "MyGame" / "Binaries" / "Wasm").mkdir(parents=True)
        (opt / "MyGame" / "Content" / "Paks").mkdir(parents=True)
        (opt / "MyGame" / "Binaries" / "Wasm" / "MyGame-Wasm-Shipping.wasm").write_bytes(b"\0" * (32 * MIB))
        (opt / "MyGame" / "Binaries" / "Wasm" / "MyGame-Wasm-Shipping.wasm.br").write_bytes(b"\0" * (10 * MIB))
        (opt / "MyGame" / "Content" / "Paks" / "pakchunk0-Wasm.ucas").write_bytes(b"\0" * (30 * MIB))
        (opt / "MyGame" / "Content" / "Paks" / "pakchunk1-Wasm.ucas").write_bytes(b"\0" * (90 * MIB))
        (opt / "wasm-tiers.json").write_text(json.dumps({"tiers": ["desktop"]}), encoding="utf-8")

        opt_report = analyze_stage(opt)
        opt_codes = {r["code"] for r in opt_report.recommendations}
        assert opt_report.first_paint_wire_bytes < opt_report.total_wire_bytes
        assert opt_report.categories["streamed_chunks"]["wire_bytes"] == 90 * MIB
        assert "MISSING_BROTLI_WASM" not in opt_codes
        assert "WASM_BINARY_SIZE" not in opt_codes
        assert "MONOLITHIC_BOOT_PAK" not in opt_codes
        assert "MULTI_TIER_SHADERS" not in opt_codes
        print("PASS: optimized Shipping + Brotli + spatially-chunked stage separates first-paint vs streamed payload")

        # Test preset generation (all 7 profiles)
        for profile in ("lossless", "balanced", "domestic-safe", "domestic-perf", "xinchuang-loongson", "xinchuang-arm64", "xinchuang-harmony"):
            files = generate_preset_files(profile)
            assert "Platforms/Wasm/Config/WasmEngine.ini" in files
            assert "Platforms/Wasm/Config/WasmDeviceProfiles.ini" in files
            assert "PackageCompressionMethod=Leviathan" in files["Config/WasmForgeLightweight.DefaultGame.snippet.ini"]
            if profile != "lossless":
                assert "TEXTUREGROUP_WorldNormalMap" in files["Platforms/Wasm/Config/WasmDeviceProfiles.ini"]
            if profile in ("domestic-safe", "domestic-perf", "xinchuang-loongson", "xinchuang-arm64", "xinchuang-harmony"):
                assert "r.WebGPU.ZeroBlackFrame=1" in files["Platforms/Wasm/Config/WasmEngine.ini"]
                assert "r.WebGPU.RenderBundles=1" in files["Platforms/Wasm/Config/WasmEngine.ini"]
                assert "r.WebGPU.Unorm16AsFloat32=0" in files["Platforms/Wasm/Config/WasmEngine.ini"]
                assert "r.SSR.Quality=0" in files["Platforms/Wasm/Config/WasmEngine.ini"]
            if profile in ("domestic-safe", "xinchuang-loongson", "xinchuang-arm64", "xinchuang-harmony"):
                assert "r.AllowOcclusionQueries=0" in files["Platforms/Wasm/Config/WasmEngine.ini"]
            if profile == "domestic-perf":
                assert "r.Streaming.PoolSize=768" in files["Platforms/Wasm/Config/WasmEngine.ini"]
            if profile == "xinchuang-loongson":
                assert "r.VolumetricFog=0" in files["Platforms/Wasm/Config/WasmEngine.ini"]
            if profile in ("xinchuang-arm64", "xinchuang-harmony"):
                assert "r.Mobile.MSAA=1" in files["Platforms/Wasm/Config/WasmEngine.ini"]
        print("PASS: all 7 preset emitters generate valid UE 5.9 Wasm config blocks")

        # Test JSON serialization round-trip
        encoded = json.dumps(asdict(opt_report))
        decoded = json.loads(encoded)
        assert decoded["detected_tiers"] == ["desktop"]
        print("PASS: JSON report output serializes cleanly")

    print("4 WasmStageAnalyzer checks passed")
    return 0


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Analyze WasmForge staged build size and emit lightweighting presets.")
    parser.add_argument("stage_dir", nargs="?", help="Path to staged Wasm folder (e.g. Saved/StagedBuilds/Wasm)")
    parser.add_argument("--json", action="store_true", help="Print machine-readable JSON report")
    parser.add_argument("--emit-preset", choices=("lossless", "balanced", "domestic-safe", "domestic-perf", "xinchuang-loongson", "xinchuang-arm64", "xinchuang-harmony"), help="Emit WasmForge lightweighting / domestic-GPU / Xinchuang preset")
    parser.add_argument("--out-dir", help="Target project directory to write preset files into (omit to print to stdout)")
    parser.add_argument("--self-test", action="store_true", help="Run built-in deterministic self-tests")
    args = parser.parse_args(argv)

    if args.self_test:
        return _run_self_test()

    if args.emit_preset:
        files = generate_preset_files(args.emit_preset)
        if args.out_dir:
            root = Path(args.out_dir).resolve()
            for rel, content in files.items():
                dst = root / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                dst.write_text(content, encoding="utf-8", newline="\n")
                print(f"Wrote {dst}")
        else:
            for rel, content in files.items():
                print(f"===== {rel} =====")
                print(content)
        return 0

    if not args.stage_dir:
        parser.error("Provide a stage_dir to analyze, or use --emit-preset / --self-test.")

    report = analyze_stage(Path(args.stage_dir))
    if args.json:
        print(json.dumps(asdict(report), indent=2))
    else:
        _print_report(report)
    return 0


if __name__ == "__main__":
    sys.exit(main())
