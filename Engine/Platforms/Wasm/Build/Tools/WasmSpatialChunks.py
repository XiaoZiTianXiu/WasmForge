#!/usr/bin/env python3
# Copyright Epic Games, Inc. All Rights Reserved.
"""
Wasm World Partition spatial chunking helper.

Scans World Partition external actor / cell naming patterns (_Generated_, MainGrid_L0_X*_Y*)
or a JSON/CSV manifest of (path, size_bytes, x, y), groups spatial cells along a 2D Morton
(Z-order) curve into bounded spatial region chunks (default 64 MiB, starting at chunk 10),
emits deterministic UE5 DefaultPakFileRules.ini rules targeting Platforms=Wasm plus a JSON
region summary report, and validates that non-spatial assets stay in base chunk 0 while
localization stays in chunks 95-99.
"""

from __future__ import annotations

import argparse
import csv
import dataclasses
import hashlib
import json
import os
import re
import sys
import tempfile
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple


DEFAULT_TARGET_MB = 64
DEFAULT_BASE_CHUNK_ID = 10
DEFAULT_LOC_CHUNK_START = 95
DEFAULT_LOC_CHUNK_END = 99

# Matches UE5 World Partition cell coordinates, e.g.:
#   MainGrid_L0_X3_Y-2, MainGrid_L1_X_n4_Y12_DL0, LandscapeGrid_L0_X-1_Y0
CELL_COORD_RE = re.compile(
    r"(?:(?P<grid>[A-Za-z0-9]+)_)?L(?P<level>\d+)_X(?P<x>(?:_n|-)?\d+)_Y(?P<y>(?:_n|-)?\d+)",
    re.IGNORECASE,
)

# Matches localization directories and culture tags, e.g. Content/Localization/Game/zh-Hans/Game.locres
LOC_DIR_RE = re.compile(r"(?:^|/)Localization/[^/]+/(?P<locale>[^/]+)/", re.IGNORECASE)
LOC_EXT_RE = re.compile(r"\.(?:locres|locmeta)$", re.IGNORECASE)


@dataclasses.dataclass(frozen=True)
class AssetRecord:
    path: str
    size_bytes: int
    x: Optional[int] = None
    y: Optional[int] = None
    grid: Optional[str] = None
    level: Optional[int] = None


@dataclasses.dataclass
class SpatialCell:
    grid: str
    level: int
    x: int
    y: int
    cell_key: str
    files: List[AssetRecord] = dataclasses.field(default_factory=list)
    total_bytes: int = 0


@dataclasses.dataclass
class SpatialChunk:
    chunk_id: int
    grid: str
    level: int
    cells: List[SpatialCell] = dataclasses.field(default_factory=list)
    total_bytes: int = 0

    @property
    def pak_name(self) -> str:
        return f"pakchunk{self.chunk_id}"

    @property
    def file_count(self) -> int:
        return sum(len(cell.files) for cell in self.cells)

    @property
    def bounds(self) -> Dict[str, int]:
        xs = [c.x for c in self.cells]
        ys = [c.y for c in self.cells]
        return {"min_x": min(xs), "max_x": max(xs), "min_y": min(ys), "max_y": max(ys)}


@dataclasses.dataclass
class LocalizationChunk:
    chunk_id: int
    locales: List[str] = dataclasses.field(default_factory=list)
    files: List[AssetRecord] = dataclasses.field(default_factory=list)
    total_bytes: int = 0

    @property
    def pak_name(self) -> str:
        return f"pakchunk{self.chunk_id}"


@dataclasses.dataclass
class ChunkingPlan:
    target_chunk_bytes: int
    base_chunk_id: int
    loc_chunk_start: int
    loc_chunk_end: int
    base_files: List[AssetRecord]
    spatial_chunks: List[SpatialChunk]
    localization_chunks: List[LocalizationChunk]
    warnings: List[str]


def normalize_rel_path(raw_path: str) -> str:
    cleaned = raw_path.strip().replace("\\", "/")
    while cleaned.startswith("./"):
        cleaned = cleaned[2:]
    cleaned = cleaned.lstrip("/")
    if not cleaned or ".." in cleaned.split("/"):
        raise ValueError(f"Invalid asset path: {raw_path!r}")
    return cleaned


def parse_signed_coord(token: str) -> int:
    lowered = token.lower()
    if lowered.startswith("_n"):
        return -int(lowered[2:])
    return int(lowered)


def is_localization_path(path: str) -> bool:
    return bool(LOC_DIR_RE.search(path) or LOC_EXT_RE.search(path) or "/Localization/" in path or path.startswith("Localization/"))


def extract_locale(path: str) -> str:
    match = LOC_DIR_RE.search(path)
    if match:
        return match.group("locale").lower()
    return Path(path).stem.lower()


def parse_spatial_metadata(record: AssetRecord) -> Optional[Tuple[str, int, int, int, str]]:
    if is_localization_path(record.path):
        return None

    match = CELL_COORD_RE.search(record.path)
    if match:
        grid = record.grid or match.group("grid") or "MainGrid"
        level = record.level if record.level is not None else int(match.group("level"))
        x = record.x if record.x is not None else parse_signed_coord(match.group("x"))
        y = record.y if record.y is not None else parse_signed_coord(match.group("y"))
        return (grid, level, x, y, f"{grid}_L{level}_X{x}_Y{y}")

    if record.x is not None and record.y is not None:
        grid = record.grid or "MainGrid"
        level = record.level if record.level is not None else 0
        return (grid, level, int(record.x), int(record.y), f"{grid}_L{level}_X{record.x}_Y{record.y}")

    parts = record.path.split("/")
    if "_Generated_" in parts or "__ExternalActors__" in parts or "__ExternalObjects__" in parts:
        stem = Path(record.path).stem
        digest = hashlib.sha256(stem.encode("utf-8")).digest()
        hx = int.from_bytes(digest[0:2], "big") % 64
        hy = int.from_bytes(digest[2:4], "big") % 64
        grid = record.grid or "GeneratedGrid"
        level = record.level if record.level is not None else 0
        return (grid, level, hx, hy, f"{grid}_L{level}_{stem}")

    return None


def morton_2d(x: int, y: int) -> int:
    if x < 0 or y < 0:
        raise ValueError("morton_2d requires non-negative coordinates")
    result = 0
    for bit in range(32):
        result |= ((x >> bit) & 1) << (2 * bit)
        result |= ((y >> bit) & 1) << (2 * bit + 1)
    return result


def assign_locale_chunk(locale: str, loc_start: int, loc_end: int) -> int:
    span = loc_end - loc_start + 1
    if span <= 0:
        raise ValueError(f"Invalid localization chunk range [{loc_start}, {loc_end}]")
    digest = hashlib.sha256(locale.lower().encode("utf-8")).digest()
    offset = int.from_bytes(digest[:4], "big") % span
    return loc_start + offset


def load_records_from_directory(root: Path) -> List[AssetRecord]:
    if not root.is_dir():
        raise FileNotFoundError(f"Input directory does not exist: {root}")
    records: List[AssetRecord] = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames.sort()
        filenames.sort()
        for fname in filenames:
            full = Path(dirpath) / fname
            rel = normalize_rel_path(full.relative_to(root).as_posix())
            records.append(AssetRecord(path=rel, size_bytes=full.stat().st_size))
    return records


def load_records_from_json(json_path: Path) -> List[AssetRecord]:
    raw = json.loads(json_path.read_text(encoding="utf-8"))
    items = raw["files"] if isinstance(raw, dict) and "files" in raw else raw
    if not isinstance(items, list):
        raise ValueError("JSON manifest must be a list or an object with a 'files' list")
    records: List[AssetRecord] = []
    for item in items:
        if not isinstance(item, dict) or "path" not in item or "size_bytes" not in item:
            raise ValueError(f"Invalid JSON manifest entry: {item!r}")
        size_bytes = int(item["size_bytes"])
        if size_bytes < 0:
            raise ValueError(f"Negative size_bytes for {item['path']!r}")
        x_val = int(item["x"]) if item.get("x") is not None and item.get("x") != "" else None
        y_val = int(item["y"]) if item.get("y") is not None and item.get("y") != "" else None
        level_val = int(item["level"]) if item.get("level") is not None and item.get("level") != "" else None
        grid_val = str(item["grid"]) if item.get("grid") else None
        records.append(
            AssetRecord(
                path=normalize_rel_path(str(item["path"])),
                size_bytes=size_bytes,
                x=x_val,
                y=y_val,
                grid=grid_val,
                level=level_val,
            )
        )
    return records


def load_records_from_csv(csv_path: Path) -> List[AssetRecord]:
    records: List[AssetRecord] = []
    with csv_path.open("r", encoding="utf-8", newline="") as handle:
        reader = csv.DictReader(handle)
        if not reader.fieldnames or "path" not in reader.fieldnames or "size_bytes" not in reader.fieldnames:
            raise ValueError("CSV manifest must contain 'path' and 'size_bytes' columns")
        for row in reader:
            raw_path = (row.get("path") or "").strip()
            if not raw_path:
                continue
            size_bytes = int(row["size_bytes"])
            if size_bytes < 0:
                raise ValueError(f"Negative size_bytes for {raw_path!r}")
            raw_x = (row.get("x") or "").strip()
            raw_y = (row.get("y") or "").strip()
            raw_level = (row.get("level") or "").strip()
            raw_grid = (row.get("grid") or "").strip() or None
            records.append(
                AssetRecord(
                    path=normalize_rel_path(raw_path),
                    size_bytes=size_bytes,
                    x=int(raw_x) if raw_x != "" else None,
                    y=int(raw_y) if raw_y != "" else None,
                    grid=raw_grid,
                    level=int(raw_level) if raw_level != "" else None,
                )
            )
    return records


def load_records(input_path: Path) -> List[AssetRecord]:
    if input_path.is_dir():
        return load_records_from_directory(input_path)
    suffix = input_path.suffix.lower()
    if suffix == ".json":
        return load_records_from_json(input_path)
    if suffix == ".csv":
        return load_records_from_csv(input_path)
    raise ValueError(f"Unsupported input path (expected directory, .json, or .csv): {input_path}")


def build_spatial_chunk_plan(
    records: Sequence[AssetRecord],
    target_chunk_bytes: int = DEFAULT_TARGET_MB * 1024 * 1024,
    base_chunk_id: int = DEFAULT_BASE_CHUNK_ID,
    loc_chunk_start: int = DEFAULT_LOC_CHUNK_START,
    loc_chunk_end: int = DEFAULT_LOC_CHUNK_END,
) -> ChunkingPlan:
    if target_chunk_bytes <= 0:
        raise ValueError("target_chunk_bytes must be positive")
    if base_chunk_id <= 0:
        raise ValueError("base_chunk_id must be >= 1 (chunk 0 is reserved for base non-spatial assets)")
    if loc_chunk_start <= 0 or loc_chunk_end < loc_chunk_start:
        raise ValueError(f"Invalid localization chunk range [{loc_chunk_start}, {loc_chunk_end}]")
    if loc_chunk_start <= base_chunk_id <= loc_chunk_end:
        raise ValueError(
            f"base_chunk_id ({base_chunk_id}) overlaps localization chunk range [{loc_chunk_start}, {loc_chunk_end}]"
        )

    seen_paths = set()
    sorted_records = sorted(records, key=lambda r: r.path)
    for rec in sorted_records:
        if rec.path in seen_paths:
            raise ValueError(f"Duplicate asset path in manifest: {rec.path}")
        seen_paths.add(rec.path)

    base_files: List[AssetRecord] = []
    loc_buckets: Dict[int, LocalizationChunk] = {}
    cells_by_key: Dict[Tuple[str, int, str], SpatialCell] = {}
    warnings: List[str] = []

    for rec in sorted_records:
        if is_localization_path(rec.path):
            locale = extract_locale(rec.path)
            chunk_id = assign_locale_chunk(locale, loc_chunk_start, loc_chunk_end)
            bucket = loc_buckets.get(chunk_id)
            if bucket is None:
                bucket = LocalizationChunk(chunk_id=chunk_id)
                loc_buckets[chunk_id] = bucket
            if locale not in bucket.locales:
                bucket.locales.append(locale)
            bucket.files.append(rec)
            bucket.total_bytes += rec.size_bytes
            continue

        spatial = parse_spatial_metadata(rec)
        if spatial is None:
            base_files.append(rec)
            continue

        grid, level, x, y, cell_key = spatial
        map_key = (grid, level, cell_key)
        cell = cells_by_key.get(map_key)
        if cell is None:
            cell = SpatialCell(grid=grid, level=level, x=x, y=y, cell_key=cell_key)
            cells_by_key[map_key] = cell
        cell.files.append(rec)
        cell.total_bytes += rec.size_bytes

    groups: Dict[Tuple[str, int], List[SpatialCell]] = {}
    for cell in cells_by_key.values():
        cell.files.sort(key=lambda r: r.path)
        groups.setdefault((cell.grid, cell.level), []).append(cell)

    next_chunk_id = base_chunk_id

    def allocate_chunk_id() -> int:
        nonlocal next_chunk_id
        while loc_chunk_start <= next_chunk_id <= loc_chunk_end:
            next_chunk_id = loc_chunk_end + 1
        allocated = next_chunk_id
        next_chunk_id += 1
        return allocated

    spatial_chunks: List[SpatialChunk] = []
    for (grid, level) in sorted(groups.keys()):
        group_cells = groups[(grid, level)]
        min_x = min(c.x for c in group_cells)
        min_y = min(c.y for c in group_cells)
        group_cells.sort(key=lambda c: (morton_2d(c.x - min_x, c.y - min_y), c.x, c.y, c.cell_key))

        current: Optional[SpatialChunk] = None
        for cell in group_cells:
            if cell.total_bytes > target_chunk_bytes:
                warnings.append(
                    f"Single cell {cell.cell_key} ({cell.total_bytes} bytes) exceeds target chunk size "
                    f"({target_chunk_bytes} bytes); placed in its own dedicated chunk."
                )
            if current is None or (current.cells and current.total_bytes + cell.total_bytes > target_chunk_bytes):
                current = SpatialChunk(chunk_id=allocate_chunk_id(), grid=grid, level=level)
                spatial_chunks.append(current)
            current.cells.append(cell)
            current.total_bytes += cell.total_bytes

    localization_chunks = [loc_buckets[cid] for cid in sorted(loc_buckets.keys())]
    for lc in localization_chunks:
        lc.locales.sort()
        lc.files.sort(key=lambda r: r.path)

    plan = ChunkingPlan(
        target_chunk_bytes=target_chunk_bytes,
        base_chunk_id=base_chunk_id,
        loc_chunk_start=loc_chunk_start,
        loc_chunk_end=loc_chunk_end,
        base_files=base_files,
        spatial_chunks=spatial_chunks,
        localization_chunks=localization_chunks,
        warnings=warnings,
    )
    validate_plan(plan)
    return plan


def validate_plan(plan: ChunkingPlan) -> List[str]:
    checks: List[str] = []
    assigned_paths: Dict[str, int] = {}

    for rec in plan.base_files:
        if is_localization_path(rec.path):
            raise ValueError(f"Localization asset leaked into base chunk 0: {rec.path}")
        if parse_spatial_metadata(rec) is not None:
            raise ValueError(f"Spatial asset leaked into base chunk 0: {rec.path}")
        if rec.path in assigned_paths:
            raise ValueError(f"Duplicate base asset assignment: {rec.path}")
        assigned_paths[rec.path] = 0
    checks.append("base_chunk_0_non_spatial_only")

    used_chunk_ids = {0}
    for chunk in plan.spatial_chunks:
        if chunk.chunk_id == 0:
            raise ValueError("Spatial chunk cannot use chunk ID 0")
        if chunk.chunk_id < plan.base_chunk_id:
            raise ValueError(f"Spatial chunk {chunk.chunk_id} is below base_chunk_id {plan.base_chunk_id}")
        if plan.loc_chunk_start <= chunk.chunk_id <= plan.loc_chunk_end:
            raise ValueError(
                f"Spatial chunk {chunk.chunk_id} collides with localization range "
                f"[{plan.loc_chunk_start}, {plan.loc_chunk_end}]"
            )
        if chunk.chunk_id in used_chunk_ids:
            raise ValueError(f"Duplicate spatial chunk ID: {chunk.chunk_id}")
        used_chunk_ids.add(chunk.chunk_id)
        if len(chunk.cells) > 1 and chunk.total_bytes > plan.target_chunk_bytes:
            raise ValueError(
                f"Multi-cell spatial chunk {chunk.chunk_id} ({chunk.total_bytes} B) exceeds target "
                f"({plan.target_chunk_bytes} B)"
            )
        for cell in chunk.cells:
            for rec in cell.files:
                if is_localization_path(rec.path):
                    raise ValueError(f"Localization asset placed in spatial chunk {chunk.chunk_id}: {rec.path}")
                if rec.path in assigned_paths:
                    raise ValueError(
                        f"Asset {rec.path} assigned to both chunk {assigned_paths[rec.path]} and {chunk.chunk_id}"
                    )
                assigned_paths[rec.path] = chunk.chunk_id
    checks.append("spatial_chunks_bounded_and_disjoint")

    for lc in plan.localization_chunks:
        if not (plan.loc_chunk_start <= lc.chunk_id <= plan.loc_chunk_end):
            raise ValueError(
                f"Localization chunk {lc.chunk_id} outside [{plan.loc_chunk_start}, {plan.loc_chunk_end}]"
            )
        if lc.chunk_id in used_chunk_ids:
            raise ValueError(f"Localization chunk {lc.chunk_id} collides with another chunk")
        used_chunk_ids.add(lc.chunk_id)
        for rec in lc.files:
            if not is_localization_path(rec.path):
                raise ValueError(f"Non-localization asset placed in localization chunk {lc.chunk_id}: {rec.path}")
            if rec.path in assigned_paths:
                raise ValueError(
                    f"Asset {rec.path} assigned to both chunk {assigned_paths[rec.path]} and {lc.chunk_id}"
                )
            assigned_paths[rec.path] = lc.chunk_id
    checks.append("localization_chunks_reserved_95_99")

    return checks


def render_pak_file_rules_ini(plan: ChunkingPlan) -> str:
    """Renders deterministic UE5 DefaultPakFileRules.ini sections matching UAT PakFileRules schema for Wasm."""
    lines: List[str] = [
        "; Auto-generated by WasmSpatialChunks.py (deterministic World Partition spatial chunk rules)",
        f"; TargetChunkBytes={plan.target_chunk_bytes} BaseChunkId={plan.base_chunk_id} "
        f"LocalizationChunks={plan.loc_chunk_start}-{plan.loc_chunk_end}",
        f"; Base pakchunk0 retains {len(plan.base_files)} non-spatial asset(s) "
        f"({sum(r.size_bytes for r in plan.base_files)} bytes).",
        "",
    ]

    for chunk in plan.spatial_chunks:
        b = chunk.bounds
        lines.append(
            f"; Region Grid={chunk.grid} Level={chunk.level} Cells={len(chunk.cells)} "
            f"Bounds=({b['min_x']}..{b['max_x']}, {b['min_y']}..{b['max_y']}) Bytes={chunk.total_bytes}"
        )
        lines.append(f"[WasmSpatialChunk_{chunk.chunk_id}]")
        lines.append("Platforms=Wasm")
        lines.append("bOverrideChunkManifest=true")
        lines.append("bUseExactFilePathMatch=true")
        lines.append(f"OverridePaks={chunk.pak_name}")
        chunk_files = sorted(rec.path for cell in chunk.cells for rec in cell.files)
        for rel_path in chunk_files:
            lines.append(f"+Files={rel_path}")
        lines.append("")

    for lc in plan.localization_chunks:
        lines.append(
            f"; Localization Locales={','.join(lc.locales)} Files={len(lc.files)} Bytes={lc.total_bytes}"
        )
        lines.append(f"[WasmLocalizationChunk_{lc.chunk_id}]")
        lines.append("Platforms=Wasm")
        lines.append("bOverrideChunkManifest=true")
        lines.append("bUseExactFilePathMatch=true")
        lines.append(f"OverridePaks={lc.pak_name}")
        for rec in lc.files:
            lines.append(f"+Files={rec.path}")
        lines.append("")

    return "\n".join(lines).rstrip() + "\n"


def render_summary_report(plan: ChunkingPlan) -> Dict[str, object]:
    checks = validate_plan(plan)
    return {
        "schema_version": 1,
        "target_chunk_bytes": plan.target_chunk_bytes,
        "base_chunk_id": plan.base_chunk_id,
        "localization_chunk_range": [plan.loc_chunk_start, plan.loc_chunk_end],
        "base_chunk_0": {
            "chunk_id": 0,
            "pak_name": "pakchunk0",
            "file_count": len(plan.base_files),
            "total_bytes": sum(r.size_bytes for r in plan.base_files),
        },
        "spatial_chunks": [
            {
                "chunk_id": chunk.chunk_id,
                "pak_name": chunk.pak_name,
                "grid": chunk.grid,
                "level": chunk.level,
                "bounds": chunk.bounds,
                "cell_count": len(chunk.cells),
                "file_count": chunk.file_count,
                "total_bytes": chunk.total_bytes,
                "cells": [
                    {
                        "cell_key": cell.cell_key,
                        "x": cell.x,
                        "y": cell.y,
                        "file_count": len(cell.files),
                        "total_bytes": cell.total_bytes,
                    }
                    for cell in chunk.cells
                ],
            }
            for chunk in plan.spatial_chunks
        ],
        "localization_chunks": [
            {
                "chunk_id": lc.chunk_id,
                "pak_name": lc.pak_name,
                "locales": list(lc.locales),
                "file_count": len(lc.files),
                "total_bytes": lc.total_bytes,
            }
            for lc in plan.localization_chunks
        ],
        "warnings": list(plan.warnings),
        "validation": {
            "passed": True,
            "checks": checks,
        },
    }


def run_self_test() -> int:
    passed = 0

    def check_test(name: str, fn) -> None:
        nonlocal passed
        fn()
        passed += 1
        print(f"PASS: {name}")

    def test_directory_scan() -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = {
                "Game/Content/Maps/OpenWorld.umap": 4 * 1024 * 1024,
                "Game/Content/UI/HUD.uasset": 1 * 1024 * 1024,
                "Game/Content/Localization/Game/en/Game.locres": 256 * 1024,
                "Game/Content/Localization/Game/zh-Hans/Game.locres": 512 * 1024,
                "Game/Content/Maps/_Generated_/MainGrid_L0_X0_Y0.umap": 20 * 1024 * 1024,
                "Game/Content/Maps/_Generated_/MainGrid_L0_X0_Y0.uexp": 10 * 1024 * 1024,
                "Game/Content/Maps/_Generated_/MainGrid_L0_X1_Y0.umap": 25 * 1024 * 1024,
                "Game/Content/Maps/_Generated_/MainGrid_L0_X0_Y1.umap": 30 * 1024 * 1024,
                "Game/Content/Maps/_Generated_/MainGrid_L0_X-1_Y-1.umap": 35 * 1024 * 1024,
            }
            for rel, size in files.items():
                p = root / rel
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_bytes(b"\0" * (size // 1024))
            records = load_records(root)
            assert len(records) == len(files)
            scaled = [AssetRecord(path=r.path, size_bytes=r.size_bytes * 1024) for r in records]
            plan = build_spatial_chunk_plan(scaled, target_chunk_bytes=64 * 1024 * 1024, base_chunk_id=10)
            assert len(plan.base_files) == 2
            assert all(c.chunk_id >= 10 for c in plan.spatial_chunks)
            assert len(plan.spatial_chunks) >= 2
            assert all(len(c.cells) == 1 or c.total_bytes <= 64 * 1024 * 1024 for c in plan.spatial_chunks)
            x0y0_chunks = {
                c.chunk_id
                for c in plan.spatial_chunks
                for cell in c.cells
                for rec in cell.files
                if "MainGrid_L0_X0_Y0" in rec.path
            }
            assert len(x0y0_chunks) == 1
            assert all(95 <= lc.chunk_id <= 99 for lc in plan.localization_chunks)
            ini_text = render_pak_file_rules_ini(plan)
            assert "[WasmSpatialChunk_10]" in ini_text
            assert "Platforms=Wasm" in ini_text
            assert "OverridePaks=pakchunk10" in ini_text
            assert "Game/Content/Maps/OpenWorld.umap" not in ini_text
            report = render_summary_report(plan)
            assert report["validation"]["passed"] is True
            assert report["base_chunk_0"]["file_count"] == 2

    check_test("directory scan groups WP cells atomically, preserves base chunk 0 and loc 95-99", test_directory_scan)

    def test_json_csv_and_determinism() -> None:
        entries = [
            {"path": "Content/Core/Player.uasset", "size_bytes": 2_000_000},
            {"path": "Content/Localization/Game/ja/Game.locres", "size_bytes": 100_000},
            {"path": "Content/World/CellA.umap", "size_bytes": 30_000_000, "x": 0, "y": 0},
            {"path": "Content/World/CellB.umap", "size_bytes": 30_000_000, "x": 1, "y": 0},
            {"path": "Content/World/CellC.umap", "size_bytes": 30_000_000, "x": 0, "y": 1},
            {"path": "Content/World/CellD.umap", "size_bytes": 30_000_000, "x": 1, "y": 1},
            {"path": "Content/World/CellFar.umap", "size_bytes": 30_000_000, "x": 10, "y": 10},
        ]
        with tempfile.TemporaryDirectory() as tmp:
            jpath = Path(tmp) / "manifest.json"
            cpath = Path(tmp) / "manifest.csv"
            jpath.write_text(json.dumps({"files": entries}), encoding="utf-8")
            with cpath.open("w", encoding="utf-8", newline="") as handle:
                writer = csv.DictWriter(handle, fieldnames=["path", "size_bytes", "x", "y"])
                writer.writeheader()
                for item in reversed(entries):
                    writer.writerow(item)
            plan_json = build_spatial_chunk_plan(load_records(jpath), target_chunk_bytes=64 * 1024 * 1024)
            plan_csv = build_spatial_chunk_plan(load_records(cpath), target_chunk_bytes=64 * 1024 * 1024)
            assert render_pak_file_rules_ini(plan_json) == render_pak_file_rules_ini(plan_csv)
            assert render_summary_report(plan_json) == render_summary_report(plan_csv)
            assert len(plan_json.spatial_chunks) == 3
            assert [c.cell_key for c in plan_json.spatial_chunks[0].cells] == [
                "MainGrid_L0_X0_Y0",
                "MainGrid_L0_X1_Y0",
            ]
            assert [c.cell_key for c in plan_json.spatial_chunks[1].cells] == [
                "MainGrid_L0_X0_Y1",
                "MainGrid_L0_X1_Y1",
            ]

    check_test("JSON/CSV manifests with explicit coords produce byte-identical deterministic plans", test_json_csv_and_determinism)

    def test_reserved_range_skip_and_oversized_cell() -> None:
        records = [
            AssetRecord(path="Content/Maps/_Generated_/MainGrid_L0_X0_Y0.umap", size_bytes=70 * 1024 * 1024),
            AssetRecord(path="Content/Maps/_Generated_/MainGrid_L0_X1_Y0.umap", size_bytes=40 * 1024 * 1024),
            AssetRecord(path="Content/Maps/_Generated_/MainGrid_L0_X2_Y0.umap", size_bytes=40 * 1024 * 1024),
            AssetRecord(path="Content/Localization/Game/fr/Game.locres", size_bytes=50_000),
        ]
        plan = build_spatial_chunk_plan(
            records,
            target_chunk_bytes=64 * 1024 * 1024,
            base_chunk_id=94,
            loc_chunk_start=95,
            loc_chunk_end=99,
        )
        chunk_ids = [c.chunk_id for c in plan.spatial_chunks]
        assert chunk_ids == [94, 100, 101], f"Unexpected chunk IDs: {chunk_ids}"
        assert len(plan.warnings) == 1 and "exceeds target chunk size" in plan.warnings[0]
        assert all(95 <= lc.chunk_id <= 99 for lc in plan.localization_chunks)

    check_test("spatial chunks jump over localization range 95-99 and flag oversized single cells", test_reserved_range_skip_and_oversized_cell)

    def test_negative_coords_and_validation_errors() -> None:
        r1 = AssetRecord(path="Game/Content/Maps/_Generated_/MainGrid_L0_X_n3_Y-4.umap", size_bytes=1024)
        meta = parse_spatial_metadata(r1)
        assert meta == ("MainGrid", 0, -3, -4, "MainGrid_L0_X-3_Y-4")

        for bad_kwargs in [
            {"base_chunk_id": 0},
            {"base_chunk_id": 95},
            {"target_chunk_bytes": 0},
        ]:
            threw = False
            try:
                build_spatial_chunk_plan([r1], **bad_kwargs)
            except ValueError:
                threw = True
            assert threw, f"Expected ValueError for {bad_kwargs}"

    check_test("negative coordinate encodings and strict validation guards work", test_negative_coords_and_validation_errors)

    def test_cli_roundtrip() -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            manifest_path = tdir / "cells.json"
            ini_path = tdir / "DefaultPakFileRules.ini"
            report_path = tdir / "report.json"
            manifest_path.write_text(
                json.dumps(
                    [
                        {"path": "Content/Base/GameMode.uasset", "size_bytes": 512_000},
                        {"path": "Content/Maps/_Generated_/MainGrid_L0_X0_Y0.umap", "size_bytes": 10_000_000},
                        {"path": "Content/Maps/_Generated_/MainGrid_L0_X1_Y0.umap", "size_bytes": 12_000_000},
                        {"path": "Content/Localization/Game/en/Game.locres", "size_bytes": 64_000},
                    ]
                ),
                encoding="utf-8",
            )
            rc = main(
                [
                    "--input",
                    str(manifest_path),
                    "--output-ini",
                    str(ini_path),
                    "--output-json",
                    str(report_path),
                    "--target-mb",
                    "64",
                    "--base-chunk-id",
                    "10",
                ]
            )
            assert rc == 0
            ini_text = ini_path.read_text(encoding="utf-8")
            report = json.loads(report_path.read_text(encoding="utf-8"))
            assert "[WasmSpatialChunk_10]" in ini_text
            assert "Platforms=Wasm" in ini_text
            assert "OverridePaks=pakchunk10" in ini_text
            assert "[WasmLocalizationChunk_" in ini_text
            assert report["validation"]["passed"] is True
            assert report["base_chunk_0"]["file_count"] == 1
            assert len(report["spatial_chunks"]) == 1
            assert len(report["localization_chunks"]) == 1

    check_test("CLI roundtrip writes deterministic DefaultPakFileRules.ini and JSON summary report", test_cli_roundtrip)

    print(f"{passed} Wasm spatial chunking checks passed")
    return 0


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="Group World Partition spatial cells into bounded Wasm spatial region pakchunks."
    )
    parser.add_argument("--input", type=Path, help="Input directory, JSON manifest, or CSV manifest.")
    parser.add_argument("--output-ini", type=Path, help="Destination path for DefaultPakFileRules.ini.")
    parser.add_argument("--output-json", type=Path, help="Destination path for JSON region summary report.")
    parser.add_argument("--target-mb", type=int, default=DEFAULT_TARGET_MB, help="Target spatial chunk size in MiB (default 64).")
    parser.add_argument("--base-chunk-id", type=int, default=DEFAULT_BASE_CHUNK_ID, help="First spatial chunk ID (default 10).")
    parser.add_argument("--loc-chunk-start", type=int, default=DEFAULT_LOC_CHUNK_START, help="Start of reserved localization chunk range (default 95).")
    parser.add_argument("--loc-chunk-end", type=int, default=DEFAULT_LOC_CHUNK_END, help="End of reserved localization chunk range (default 99).")
    parser.add_argument("--self-test", action="store_true", help="Run built-in unit test suite and exit.")
    args = parser.parse_args(argv)

    if args.self_test:
        return run_self_test()

    if not args.input:
        parser.error("--input is required unless --self-test is specified")

    records = load_records(args.input)
    plan = build_spatial_chunk_plan(
        records,
        target_chunk_bytes=args.target_mb * 1024 * 1024,
        base_chunk_id=args.base_chunk_id,
        loc_chunk_start=args.loc_chunk_start,
        loc_chunk_end=args.loc_chunk_end,
    )
    ini_text = render_pak_file_rules_ini(plan)
    report = render_summary_report(plan)

    if args.output_ini:
        args.output_ini.parent.mkdir(parents=True, exist_ok=True)
        args.output_ini.write_text(ini_text, encoding="utf-8")
    else:
        sys.stdout.write(ini_text)

    if args.output_json:
        args.output_json.parent.mkdir(parents=True, exist_ok=True)
        args.output_json.write_text(json.dumps(report, indent=2, sort_keys=False) + "\n", encoding="utf-8")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
