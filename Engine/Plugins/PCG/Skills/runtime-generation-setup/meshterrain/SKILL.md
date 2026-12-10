---
name: pcg-meshterrain-grass-setup
description: Set up PCG runtime grass on MeshTerrain.
---

# MeshTerrain grass setup

Build from the target level's terrain and chosen meshes. Follow [runtime generation setup](../SKILL.md) for target selection, asset placement, source control, component configuration before graph assignment, and restoring temporary editor settings. PCG runtime generation is not supported in UEFN.

## Inspect and prepare

Prefer Python in the open editor. Discover the current PCG editor tool schemas through `ToolsetRegistry.get_all_toolset_json_schemas()` and use reflected docstrings for settings. Check that PCGMeshPartitionInterop and its section-query and GPU sampler nodes are available. Preserve an existing partial graph and its instance overrides.

Identify the intended MeshPartition actors and definitions, channel names and producers, preview/runtime build variants, supplied grass meshes, target density and draw distance. Do not infer the surface from coexisting Landscape actors. Creating this grass graph does not include rebuilding terrain, authoring channels or changing materials/modifiers unless requested.

Create a PCG component without a graph; set and read back GenerateAtRuntime, partitioning, coverage and generation sources before graph assignment. Use brush bounds for a covering volume and include the intended surface's height range. Unknown section bounds are a verification gap, not a reason to infer empty terrain from zero actor bounds.

## Choose the execution grid from MeshTerrain

1. Resolve the MeshPartition definition's per-platform runtime settings, including the default, to each target's render variants. Distinguish these from preview and collision variants.
2. Read each render variant's `split_sections_to_match_world_partition_runtime_grid`. Follow its transformer pipeline's World Partition actor-properties transformer to the referenced runtime grid's cell size, origin and 2D/3D setting in the current world. Confirm against compiled section bounds; preview sections can differ.
3. For regular split sections, start the PCG query/sampling grid at matching width and alignment: 12800 cm suggests Grid128, multiplier 1. Verify effective PCG bounds, origin and dimensionality. Finer grids can process the same section repeatedly; preserve intentionally tuned choices and record their performance rationale.
4. If splitting is disabled, streaming cell size does not establish section size. For unsplit/irregular sections or differing target variants, inspect representative bounds and query overlaps per environment before choosing. Report unresolved alignment and provisional choices.

Use original section bounds for alignment: skirts expand render bounds and can overlap neighbouring cells without warranting a larger PCG grid. PCG grids control execution, not MT section size. Do not change MT settings or rebuild terrain merely to configure grass.

## Terrain and mask branch

Use Unbounded as the graph default with hierarchical generation enabled. Set a bounded scattering grid before the section query using its execution dependency pin:

```text
Set Grid Size.Execution Dependency -> Get Mesh Terrain Section.Execution Dependency
Get Mesh Terrain Section.Out -> Mesh Terrain Sampler.In
Mesh Terrain Sampler.Out -> Select Grass Mesh.In
Select Grass Mesh.Out -> Static Mesh Spawner.In
```

Here Select Grass Mesh is a Custom HLSL Point Processor. No separate Transform Points node is needed for the recipe's random rotation. Preserve an existing transform node when it performs additional intentional work, and avoid applying random rotation twice.

Inspect selected_build_variants and exclude_selected_build_variants against the variants resolved above. An empty exclusion list excludes nothing; multiple variants can describe overlapping geometry. Verify preview and cooked selection separately.

The live query's emit_multiple_sections=false selects only the section with the largest overlap volume. Use that deliberately only when one section covers the intended surface. For coverage spanning sections, configure multiple-section output and verify downstream processing of all data items, omissions and duplicates. Do not combine overlapping representations indiscriminately or move terrain to make a query fit one cell.

Enable GPU execution on Mesh Terrain Sampler. Select a suitable baked channel from the MeshPartition definition's channel map and its paint/modifier producer. Set channel_name and, preferably, an explicit output_attribute_name such as GrassWeight. An empty output name uses the channel name. Channels produce float weights; they do not filter points. Missing channels on a section produce zero, so check actual section resources rather than just the definition's declaration.

If no suitable mask is available, report that and create an unmasked variant, as in the Landscape recipe: omit channel-dependent rejection. Do not silently treat missing channel data as a valid empty grass region.

Set points_per_square_meter to the requested density; for new setups without a target use the same initial 10 candidates/m² as the Landscape recipe. Preserve existing density when adapting a graph. The sampler uses section channel-UV metrics and clips points to generation bounds; do not calculate a Custom HLSL Num Elements from cell area. Surviving density depends on filtering.

Initially inherit surface texel size from the definition. Override only for an identified surface-detail requirement: smaller texels cost GPU memory and changing resolution reshuffles point placement. Surface-bake resolution, channel texture resolution and scatter density are distinct. Keep full_precision_positions off unless measured accuracy requires it; positions are relative to the generation-bounds center and 32-bit positions double surface-texture memory. Request explicit normal or channel-UV attributes only if another consumer needs them; the sampler already supplies surface-aligned rotations.

## Mesh choices and primitive table

Use the same mesh-table pattern as Landscape. Expose the chosen assets as SoftObjectPath parameters Mesh1 through MeshN, in supplied order. Each getter feeds Attribute Rename, renaming its output attribute to MeshPath; Merge Attributes combines the rows. Read actual getter pin labels and confirm row order rather than assuming every version uses Out.

```text
Mesh parameter getters -> Attribute Rename (@Last to MeshPath)
Attribute Rename.Out -> Merge Attributes.In
Merge Attributes.Out -> Add Attribute (EndCullDistance).In
Add Attribute.Out -> Static Mesh Spawner.PrimitiveTable
```

Keep this independent table branch at Unbounded. Enable GPU spawning and select Primitive Data. Set meshAttribute=MeshPath and primitiveIndexAttribute=MeshIndex. Map table EndCullDistance to descriptor InstanceEndCullDistance through primitiveOverrideAttributes. Use the requested cull distance, or 12800 cm for a new unspecified setup, on all applicable rows. Retain intended material, WPO, scale and collision settings rather than copying an entire historical descriptor.

Edit nested reflected settings through detached copies and set_editor_property, or edit_property where available, so notifications rebuild pins and compiled settings. Verify graph parameters and effective component overrides. For optional generated prototype meshes, reuse the helper and procedure in [Landscape grass setup](../landscape/SKILL.md) only when the user chooses generated assets; the mesh helper is not terrain-specific.

## Point processor

Configure typed point pins In and Out, Point Processor mode, automatic output initialization from In, inherited attributes and input-driven data/element counts. Preserve sampler positions, scales, rotations and removed-point state. Ensure MeshIndex is created as an integer attribute using the installed version's kernel attribute discovery/declaration mechanism; the inspected build infers it from Out_SetInt. Check compiled output rather than adding unrelated attributes.

Keep filtering, random rotation and mesh selection together in Custom HLSL for now. This example uses linear mask acceptance and two equally weighted mesh rows, matching the Landscape recipe's default policy for supplied meshes. Adapt attribute name, row count and probabilities. One row always writes zero. Retain an explicitly authored cutoff or distribution when adapting an existing graph.

```hlsl
uint Seed = ComputeSeed(In_GetSeed(In_DataIndex, ElementIndex), GetSeed());
float GrassWeight = saturate(In_GetFloat(In_DataIndex, ElementIndex, 'GrassWeight'));

if (FRand(Seed) >= GrassWeight)
{
    Out_RemovePoint(Out_DataIndex, ElementIndex);
    return;
}

float4 SurfaceRotation = In_GetRotation(In_DataIndex, ElementIndex);
float4 RandomYaw = Quat_FromAxisAngle(float3(0.0, 0.0, 1.0), FRand(Seed) * 6.2831853);
Out_SetRotation(Out_DataIndex, ElementIndex, Quat_Multiply(SurfaceRotation, RandomYaw));
Out_SetInt(Out_DataIndex, ElementIndex, 'MeshIndex', FRand(Seed) < 0.5 ? 0 : 1);
```

For unmasked generation remove the GrassWeight read and rejection block. The local-Z rotation composes onto the sampler rotation in the same order as relative Transform Points rotation; replacing it with world-Z rotation would discard slope alignment. Preserve the initialized position and scale instead of resampling height or forcing unit scale in this processor. Random distributions can match a separate transform node without producing identical per-point random angles.

Verify HLSL helper availability in the installed version and compile before activating a new graph. The current shader library uses Quat_FromAxisAngle and Quat_Multiply; the Landscape example's older spellings are deprecated aliases. Do not replace this kernel with an assumed future built-in selection node.

## Configure and verify

Use the shared runtime validation at [runtime generation validation](../../runtime-generation-validation/SKILL.md) for radii and culling. Set the radius corresponding to the scattering-grid enum, including scaled grids. With the shared unspecified 128 m cull distance, start generation at 138 m; Grid128 uses radius12800=13800. Preserve custom distances and add lead time appropriate to movement and generation latency. Cleanup distance does not replace generation lead distance.

Follow [MeshTerrain validation](../../runtime-generation-validation/meshterrain/SKILL.md), treating actual query results and context as authoritative for section coverage, not a presumed fixed grid. In the editor, check representative runtime sources, channel weights, retained points, in-range mesh indices, surface height and orientation, culling and movement-driven generation. Return control for editor ticks and restore temporary foreground-throttling, camera or capture settings. CPU instance counts alone cannot validate GPU output.

Save task-owned assets through the project's source-control workflow. Distinguish successful graph construction and compilation from numeric/visual validation and cooked verification. Report untested contexts explicitly; a working preview does not establish runtime variant coverage on every platform.
