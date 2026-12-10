# OpenXRRenderModel test fixtures

Binary glTF (GLB) fixtures consumed by the `OpenXRRenderModel.GltfToMesh.*`
automation tests in `../OpenXRRenderModelGltfToMeshTests.cpp`. The files are
deliberately tiny so they can live in source control and run in any test
environment without requiring Blender, Maya, or a network fetch.

## Files

| File | Size | Description |
| --- | --- | --- |
| `cube.glb` | 804 B | Minimal valid binary glTF describing a 2-metre cube centred at the origin. |
| `cube-truncated.glb` | 64 B | First 64 bytes of `cube.glb` — a malformed GLB used to verify the loader rejects bad input without crashing. |
| `Tools/gen_cube_glb.py` | — | Reproducible generator for `cube.glb` (hand-rolled GLB, no third-party Python deps). |

## Cube geometry (as authored)

The cube is the simplest possible mesh that exercises the loader end-to-end:

- **Positions:** 8 corner vertices at `(±1.0, ±1.0, ±1.0)` in **metres**.
- **Indices:** 36 (12 triangles, 2 per face × 6 faces), `uint16`, counter-clockwise winding when viewed from outside the cube (the glTF front-face convention).
- **Attributes:** `POSITION` only. No normals, no UVs, no tangents, no vertex colours, no materials. `BuildTransientStaticMesh` simply leaves vertex-instance normals/tangents/UVs at default values when the source primitive omits them; the `BuildFromMeshDescriptions(bFastBuild=true)` path still produces valid render data because the test only checks bounds extents.
- **Scene graph:** one scene, one node, one mesh, one primitive (mode `TRIANGLES`).
- **Bounds in glTF space:** `min = (-1, -1, -1)`, `max = (1, 1, 1)` — extent 1m on each axis.

## Expected UE-side bounds

`OpenXRRenderModel::BuildTransientStaticMesh` parses the buffer with the engine's
GLTFCore reader (`GLTF::FFileReader::ReadFromBuffer`) and converts the
right-handed Y-up glTF frame to UE's left-handed Z-up frame inline using the
OpenXR-UE convention (`{-z, x, y}`, which matches `OpenXRCore::ToFVector` for
runtime poses), then multiplies positions by 100 to convert metres →
centimetres. The resulting `UStaticMesh::GetBoundingBox().GetExtent()` should
therefore be **(100, 100, 100) cm** on each UE axis, within a 10 cm tolerance
that absorbs floating-point error.

## Regenerating

```bash
cd Engine/Plugins/Runtime/OpenXRRenderModel/Source/OpenXRRenderModel/Private/Tests/Fixtures/Tools
python gen_cube_glb.py
head -c 64 ../cube.glb > ../cube-truncated.glb
```

The generator has **no external dependencies** (stdlib only: `json`, `struct`,
`pathlib`). It writes raw GLB bytes: 12-byte header (`magic='glTF'`,
`version=2`, total length), a JSON chunk padded with `0x20`, and a BIN chunk
padded with `0x00`.
