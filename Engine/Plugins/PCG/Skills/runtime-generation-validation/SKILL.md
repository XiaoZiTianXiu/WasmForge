---
name: pcg-runtime-generation-validation
description: Validate an existing runtime PCG setup, whether created manually or through these skills; identify issues and recommend configuration fixes.
---

# Runtime generation validation

PCG runtime generation is currently not supported in UEFN. If the target is UEFN, explain this limitation rather than treating unsupported runtime generation as a configuration issue to fix.

For handheld or mobile targets, also follow [low-end device guidance](../runtime-generation/low-end-devices/SKILL.md).

Use this workflow on an existing setup, including one created outside these skills. Begin with read-only inspection. Apply corrections only when requested; preserve the graph's intended design. When temporary capture, regeneration or profiling is needed, explain the scope and restore temporary settings afterward.

Identify the level, terrain, graph instance, execution environment and intended result. Read graph and component settings, including parameter and generation-radius overrides, activation, GenerateAtRuntime trigger, partitioning and generation sources. Start validation in the editor with its viewport generation source. Reserve PIE for a later, specific gameplay question or an explicit request; an initial editor validation does not require it. State which environment supplied the evidence.

Use the matching terrain checks:

- [Landscape grass validation](landscape/SKILL.md)
- [MeshTerrain grass validation](meshterrain/SKILL.md)

Component bounds, execution cell size, generation radius and cleanup radius are different controls. Confirm the effective values for each grid and execution source; do not infer them solely from graph defaults. A node's Unbounded query option is distinct from executing on the Unbounded grid.

## Grass visibility and generation range

For new grass setups without a requested distance, start with 128 m draw distance and a 10 m generation-latency allowance: cull at 12800 cm and generate to 13800 cm. Faster travel or slower generation may need more lead distance. Keep valid existing custom distances rather than imposing these defaults.

Set the radius field corresponding to the bounded scattering-grid enum, including when the grid is scaled. Grid128 uses radius12800; Grid64 uses radius6400. Read back effective radii, including component and quality overrides. Cleanup radius controls retention and is not a replacement for generation lead distance.

Trace the actual mesh culling path. With Primitive Data selection, each primitive-table row can carry EndCullDistance mapped to InstanceEndCullDistance through primitiveOverrideAttributes. A zero template descriptor does not prove unlimited culling when an attribute overrides it.

Prioritize missing or unlimited culling, missing override mappings, radius written to an inactive grid, and visible range extending beyond generation range. A very large generation-to-cull gap may waste work. Check relevant camera and generation-source combinations; configuration alone cannot establish whether generation finishes in time.

## Evidence and findings

Use [inspection and debugging](../debug-inspection/SKILL.md) for actual execution and data evidence. Observe movement of a generation source and distinguish configured intent from observed results. Do not treat an empty parent output or zero CPU instance count as proof that GPU runtime cells generated nothing.

For each finding, give the asset/node/property, observed value or behavior, consequence, proposed correction and verification step. Separate defects from performance recommendations and unresolved evidence. An empty findings list is valid. For cost analysis, use [performance and optimization](../performance/SKILL.md).
