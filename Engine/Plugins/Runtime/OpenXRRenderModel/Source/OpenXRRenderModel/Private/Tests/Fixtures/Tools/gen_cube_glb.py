# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Generate a minimal binary glTF (GLB) cube fixture for OpenXRRenderModel tests.

Produces ``cube.glb`` next to this script's parent directory (i.e. the
``Fixtures`` directory). The cube is centered at the origin with extent 1.0
metre on each axis (so 2 metres on each side). After
``BuildTransientStaticMesh`` parses the buffer (via the engine's GLTFCore
reader) and applies the OpenXR-UE convention (``{-z, x, y} * 100``), the
UE-side bounding-box extent should be (100, 100, 100) centimetres.

The GLB has only positions and indices: no normals, no UVs, no materials.
``BuildTransientStaticMesh`` leaves vertex-instance normals/tangents/UVs at
default values when the source primitive lacks them; the bounds-only test
still passes.

Run::

    python gen_cube_glb.py
"""

from __future__ import annotations

import json
import struct
from pathlib import Path


def _pad4(buf: bytes, pad_byte: int = 0x00) -> bytes:
	"""Right-pad ``buf`` to a 4-byte boundary using ``pad_byte``."""
	remainder = len(buf) % 4
	if remainder == 0:
		return buf
	return buf + bytes([pad_byte] * (4 - remainder))


def build_cube_glb() -> bytes:
	"""Build a binary glTF blob describing a 2-metre cube centered at origin.

	Returns:
		The complete GLB byte string ready to write to disk.
	"""
	# 8 corner positions, in metres. Order matches the index triangles below.
	# Using floats so they pack as IEEE-754 binary32.
	positions: list[tuple[float, float, float]] = [
		(-1.0, -1.0, -1.0),  # 0: -X -Y -Z
		( 1.0, -1.0, -1.0),  # 1: +X -Y -Z
		( 1.0,  1.0, -1.0),  # 2: +X +Y -Z
		(-1.0,  1.0, -1.0),  # 3: -X +Y -Z
		(-1.0, -1.0,  1.0),  # 4: -X -Y +Z
		( 1.0, -1.0,  1.0),  # 5: +X -Y +Z
		( 1.0,  1.0,  1.0),  # 6: +X +Y +Z
		(-1.0,  1.0,  1.0),  # 7: -X +Y +Z
	]

	# 12 triangles (2 per face × 6 faces). Counter-clockwise winding when viewed
	# from outside the cube (glTF convention: CCW front-face).
	indices: list[int] = [
		# -Z face (z = -1), viewed from -Z looking toward +Z
		0, 2, 1,  0, 3, 2,
		# +Z face (z = +1), viewed from +Z looking toward -Z
		4, 5, 6,  4, 6, 7,
		# -Y face (y = -1)
		0, 1, 5,  0, 5, 4,
		# +Y face (y = +1)
		3, 7, 6,  3, 6, 2,
		# -X face (x = -1)
		0, 4, 7,  0, 7, 3,
		# +X face (x = +1)
		1, 2, 6,  1, 6, 5,
	]

	# --- Binary buffer layout -----------------------------------------------
	# [positions: 8 × vec3<f32> = 96 bytes][padding to 4][indices: 36 × u16 = 72 bytes]
	# Positions already align to 4 (96 % 4 == 0). Indices are u16 so their start
	# offset must be a multiple of 2; 96 already satisfies that. Total binary
	# payload length is 96 + 72 = 168 bytes; we pad to 4-byte alignment for the
	# enclosing GLB BIN chunk.
	positions_bytes = b"".join(struct.pack("<3f", *p) for p in positions)
	indices_bytes = struct.pack(f"<{len(indices)}H", *indices)

	bin_payload = positions_bytes + indices_bytes
	bin_payload_padded = _pad4(bin_payload, pad_byte=0x00)

	pos_byte_offset = 0
	pos_byte_length = len(positions_bytes)
	idx_byte_offset = pos_byte_length
	idx_byte_length = len(indices_bytes)

	# --- JSON chunk ---------------------------------------------------------
	gltf_json = {
		"asset": {
			"version": "2.0",
			"generator": "Epic Games OpenXRRenderModel test fixture generator",
		},
		"scene": 0,
		"scenes": [{"nodes": [0]}],
		"nodes": [{"mesh": 0}],
		"meshes": [
			{
				"primitives": [
					{
						"attributes": {"POSITION": 0},
						"indices": 1,
						"mode": 4,  # TRIANGLES
					}
				]
			}
		],
		"accessors": [
			{
				# 0: POSITION
				"bufferView": 0,
				"byteOffset": 0,
				"componentType": 5126,  # FLOAT
				"count": len(positions),
				"type": "VEC3",
				"min": [-1.0, -1.0, -1.0],
				"max": [ 1.0,  1.0,  1.0],
			},
			{
				# 1: INDICES
				"bufferView": 1,
				"byteOffset": 0,
				"componentType": 5123,  # UNSIGNED_SHORT
				"count": len(indices),
				"type": "SCALAR",
			},
		],
		"bufferViews": [
			{
				"buffer": 0,
				"byteOffset": pos_byte_offset,
				"byteLength": pos_byte_length,
				"target": 34962,  # ARRAY_BUFFER
			},
			{
				"buffer": 0,
				"byteOffset": idx_byte_offset,
				"byteLength": idx_byte_length,
				"target": 34963,  # ELEMENT_ARRAY_BUFFER
			},
		],
		"buffers": [{"byteLength": len(bin_payload)}],
	}

	json_bytes = json.dumps(gltf_json, separators=(",", ":")).encode("utf-8")
	# JSON chunk content must be padded to 4-byte boundary with ASCII spaces (0x20).
	json_chunk_data = _pad4(json_bytes, pad_byte=0x20)
	# BIN chunk content is padded with zeroes.
	bin_chunk_data = bin_payload_padded

	# --- Assemble GLB -------------------------------------------------------
	# GLB header: 12 bytes (magic, version, total length)
	# Each chunk header: 8 bytes (chunkLength, chunkType)
	total_length = (
		12
		+ 8 + len(json_chunk_data)
		+ 8 + len(bin_chunk_data)
	)

	GLB_MAGIC = 0x46546C67  # 'glTF' little-endian
	GLB_VERSION = 2
	CHUNK_TYPE_JSON = 0x4E4F534A  # 'JSON'
	CHUNK_TYPE_BIN  = 0x004E4942  # 'BIN\0'

	header = struct.pack("<III", GLB_MAGIC, GLB_VERSION, total_length)
	json_chunk = struct.pack("<II", len(json_chunk_data), CHUNK_TYPE_JSON) + json_chunk_data
	bin_chunk  = struct.pack("<II", len(bin_chunk_data),  CHUNK_TYPE_BIN)  + bin_chunk_data

	return header + json_chunk + bin_chunk


def main() -> None:
	"""Write ``cube.glb`` next to the Fixtures directory."""
	fixtures_dir = Path(__file__).resolve().parent.parent
	out_path = fixtures_dir / "cube.glb"
	blob = build_cube_glb()
	out_path.write_bytes(blob)
	print(f"Wrote {out_path} ({len(blob)} bytes)")


if __name__ == "__main__":
	main()
