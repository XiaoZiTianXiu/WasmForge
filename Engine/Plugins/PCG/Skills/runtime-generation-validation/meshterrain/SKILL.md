---
name: pcg-meshterrain-grass-validation
description: Validate an existing PCG runtime grass setup on MeshTerrain.
---

# MeshTerrain grass validation

Read the shared [runtime generation validation](../SKILL.md) and [debug and inspection](../../debug-inspection/SKILL.md) guidance first. This is an initial evidence-based validation workflow, not a proven authoring recipe. Preserve the existing graph design; validation does not authorize persistent asset changes. PCG runtime generation is not supported in UEFN.

## Inspect the live setup

Prefer Python in the user's open editor. The engine's `PythonScriptPlugin/Content/Python/remote_execution.py` supports discovery and execution; match project and engine root before connecting. Read live Python docstrings and `ToolsetRegistry.get_all_toolset_json_schemas()` rather than guessing methods or tool arguments. Keep inspection bounded and return to editor ticks between asynchronous requests. Do not sleep on the editor thread.

Identify the world, grass component, graph instance and overrides, MeshPartition actor/definition, section query, sampler, filtering kernel, and spawner. Distinguish coexisting Landscape, MeshTerrain, biome, and material-channel generation systems by actual graph wiring. The presence of Landscape actors does not establish which surface grass uses.

Check PCG's `activated` property, generation trigger, partitioning, hierarchical generation, graph default grid, and editor generation source. `ActorComponent.is_active()` alone does not establish whether PCG is enabled. Use `PCGEditorSubsystem.get_execution_sources(component)` to identify actual local/runtime sources; the parent generated flag is insufficient.

## Generation range and visibility

Apply shared range checks before terrain-specific diagnosis. Resolve the scattering grid from its branch and confirm effective cell width and offset using execution sources and local bounds. Read the matching radius field, component overrides, per-quality values, and any verified scheduler scaling. For example, Grid32 uses `radius3200`, even when a grid multiplier changes its physical width. Ignore stored component radii when `override_generation_radii` is false.

Trace culling through the actual mesh selector. Primitive-table `EndCullDistance` may override the template through `primitiveOverrideAttributes -> InstanceEndCullDistance`. Inspect every row and confirm resulting procedural component settings when accessible. Compare generation radius with maximum intended visible distance plus time for generation. A 64 m generation radius with 100 m culling is a coverage risk on either MeshTerrain or Landscape. Cell overlap makes the boundary uneven; do not describe the difference as an exact empty annulus. Cleanup radius retains old cells and cannot supply missing generation lead distance.

Preserve valid custom distances. A proposed correction may retain 100 m culling and use approximately 110 m generation as an initial allowance, then verify travel speed and generation latency. Do not silently apply it or impose the shared new-setup defaults on an existing graph.

## Surface sections, bounds and channels

Apply [the setup grid-selection procedure](../../runtime-generation-setup/meshterrain/SKILL.md#choose-the-execution-grid-from-meshterrain). Compare MT sections with effective PCG query/sampling bounds, including multipliers and grid transitions. Report size/alignment mismatches and their rationale; a measured, intentional finer grid is not inherently defective.

Inspect query variant selection, `emit_multiple_sections`, and returned actor identities. Check coverage at boundaries and stacked surfaces. Distinguish original section bounds from skirt-expanded render bounds: narrow edge/corner overlaps can add neighbours without proving duplicate grass. Selecting only the largest overlap must not discard genuine multi-section coverage.

Measure section transforms and surface heights where available; report unavailable geometry as an alignment verification gap. Zero MeshPartition actor bounds do not prove empty terrain. Use brush bounds for the covering PCG volume; generated grass can enlarge actor bounds.

Trace each sampler channel name through the MeshPartition definition's channel map and its actual producer/modifiers. Check active build-variant channel resources, UV layout and sampled values where accessible. A channel declaration proves its name exists, not that its data is populated or current. Do not substitute Landscape Grass Output inputs or texture nodes for MeshTerrain channels.

Read sampler density, surface texel size/override, position precision, normal and channel-UV outputs. Keep channel texture resolution, surface sampling resolution and points per square metre distinct. Follow projection, offsets and downstream transforms when diagnosing floating grass or gaps. Validate positions against the intended surface; collision can differ from rendered geometry.

## Density, filtering and meshes

Read the actual HLSL through its source-text accessor, including overrides/additional sources if used. Record sampled attributes, thresholds, acceptance curves, point removal and mesh-index assignment. A hard `Grass < 0.8` rejection empties all lower-weight areas; this may be intentional. Do not change terrain paint or increase density to conceal filtering.

Use the sampler's actual density semantics. Do not copy a Landscape candidate-count recipe onto a MeshTerrain sampler. As a reference only, 1 candidate/m² over a flat 32 m square is about 1024 candidates before filtering; actual surface area, section clipping and sampler behavior can differ. Separate candidate count, survivors and visible mesh coverage.

For Primitive Data selection, verify soft mesh references, row ordering, integer `MeshIndex` range, declared attributes and cull mappings. Other selector types can be valid. Verify effective instance parameters, not only graph defaults.

## Verify and report

Inspect representative runtime cells and generated procedural components. Zero CPU instance count is not proof of empty GPU output. Use bounded `GetNodeDataView` samples when needed, accounting for its capture/regeneration side effects and restoring temporary settings. Pending or unavailable capture is not an empty result. Check finite positions, surface height, weights, survivors and boundary continuity where evidence permits.

For scheduling validation, record the camera, briefly move its generation source across a cell boundary, compare source coordinates and completion, then restore the camera. Do not overwrite a subsequent user camera move. This verifies editor scheduling, not numeric height accuracy, visual quality or cooked gameplay. Use PIE only for a specific unresolved gameplay question or an explicit request.

Report confirmed configuration defects separately from design choices and unverified checks. Include actor/graph/node/property, observed values, consequence, proposed correction and verification. Name the tested environment and avoid claiming full validation from successful scheduling alone.
