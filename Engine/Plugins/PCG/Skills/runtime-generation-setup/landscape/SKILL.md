---
name: pcg-landscape-grass-setup
description: Build a Landscape runtime grass graph using height/grass textures, GPU point generation and primitive-table mesh spawning.
---

# Landscape grass setup

Inspect the existing Landscape, transforms, bounds, material Grass Outputs and supplied grass meshes. Build a graph for this level rather than duplicating a historical example asset. Follow [runtime generation setup](../SKILL.md) for asset placement and configuring the component before graph assignment.

## Terrain and mask branch

Use the user's selected grass map when supplied. Otherwise inspect the Landscape material's Grass Output inputs to choose a suitable grass mask, reporting the choice. Set SelectedGrassTypes to the chosen Grass Output input names, not painted-layer names or Landscape Grass Type asset names. Keep bTagDataWithLandscapeGrassTypeAssetNames disabled for new setups. Do not choose dirt/water merely because it is the first output.

If no suitable mask can be identified, report that and build a height-only, unmasked variant. Do not author or modify Landscape materials, layers or paint as part of this recipe. Sparse or zero weights in one sampled area do not prove the mask is absent everywhere.

Build the terrain branch:

```text
Get Landscape Data.Out -> Change Grid Size.In
Change Grid Size.Out -> Generate Landscape Textures.Landscape
Generate Landscape Textures.Height -> Spawn Grass.LSHeight
Generate Landscape Textures.GrassMaps -> Spawn Grass.GrassMaps
Spawn Grass.Out -> Static Mesh Spawner.In
```

Use Unbounded as the graph default and the selected bounded scattering grid on Change Grid Size. Get Landscape Data queries overlapping LandscapeProxy actors, accepts multiple actors and parses components. For this texture path, disable Get Layer Weights and Sample Virtual Textures unless another consumer needs them. The node's Unbounded query flag is separate from the execution grid; choose query scope deliberately.

Generate height and the selected grass texture outputs. Use a Texture2DSingleBase input for LSHeight and Texture2DArray for GrassMaps when outputting a texture array. Verify the live node schema, output labels and selected slice order. For unmasked generation, omit GrassMaps and all mask-dependent sampling/rejection; do not leave a required input disconnected.

## Mesh choices and primitive table

Resolve mesh choice through [runtime generation setup](../SKILL.md). Expose N chosen meshes as graph parameters Mesh1 through MeshN, type SoftObjectPath, with those assets as defaults. Preserve supplied order. For one mesh, use one parameter and row. If the user chooses generated starting assets, the optional grass-clump helper below creates two variations.

Connect each Get Graph Parameter output to Attribute Rename.In, renaming @Last to MeshPath. Feed Attribute Rename.Out into Merge Attributes.In, then add EndCullDistance to all rows and connect to the GPU Static Mesh Spawner's PrimitiveTable input:

```text
Mesh1 ... MeshN parameter getters -> Attribute Rename (@Last to MeshPath)
Attribute Rename.Out -> Merge Attributes.In
Merge Attributes.Out -> Add Attribute (EndCullDistance).In
Add Attribute.Out -> Static Mesh Spawner.PrimitiveTable
```

Read actual getter output labels (often the parameter name, not Out). Bind getters to the current graph parameter and retain the asset reference rather than extracting properties. Verify the merged row order: Mesh1 is row 0. The independent parameter/table branch should remain at Unbounded.

Enable GPU execution on the spawner and select Primitive Data. Set meshAttribute to MeshPath and primitiveIndexAttribute to MeshIndex. Declare MeshIndex as an Int attribute on the Custom HLSL output and write an in-range row index for each surviving point. MeshPath is an asset reference on the table; MeshIndex is an integer on points.

Common spawner properties belong in templateDescriptor. Add primitiveOverrideAttributes mapping inputSource EndCullDistance to propertyTarget InstanceEndCullDistance. Use the requested draw distance, default 12800 cm, as the table attribute. Preserve intended material, WPO, collision and instance-packer settings; avoid copying irrelevant descriptor defaults wholesale.

Use current tool schemas for instanced-struct configuration. If using reflected Python, copy the struct, edit/import into that detached copy, then assign through set_editor_property. Mutating live struct storage before reassigning it can bypass change notifications and pin rebuilds.

## Point generator

Use a Custom HLSL PointGenerator node. Set Num Elements from the effective cell area and target candidate density using [Landscape grass validation](../../runtime-generation-validation/landscape/SKILL.md). Declare only attributes required by downstream consumers.

The following kernel illustrates a single height texture and grass array, mask slice 0, and two mesh rows. Adapt slice/data indices to the actual generated inputs and row count. It uses linear grass-map acceptance and unit scale for meshes authored at runtime size:

```hlsl
float3 Min = GetComponentBoundsMin();
float3 Max = GetComponentBoundsMax();
uint Seed = ComputeSeed(ElementIndex, ComputeSeedFromPosition(Min));
float3 Position = float3(lerp(Min.x, Max.x, FRand(Seed)), lerp(Min.y, Max.y, FRand(Seed)), 0.0);
Position.z = LSHeight_SampleWorldPos(0, Position).x;
float GrassWeight = saturate(GrassMaps_SampleWorldPos(0, Position, 0).x);

if (FRand(Seed) >= GrassWeight)
{
    Out_RemovePoint(Out_DataIndex, ElementIndex);
    return;
}

Out_SetPosition(Out_DataIndex, ElementIndex, Position);
Out_SetScale(Out_DataIndex, ElementIndex, float3(1.0, 1.0, 1.0));
Out_SetRotation(Out_DataIndex, ElementIndex, QuatFromAxisAngle(float3(0.0, 0.0, 1.0), FRand(Seed) * 6.2831853));
Out_SetInt(Out_DataIndex, ElementIndex, 'MeshIndex', FRand(Seed) < 0.3 ? 1 : 0);
```

For generated default clumps, use the 70/30 mixture above. For supplied meshes, use requested proportions or equal probability over the actual rows; one row always uses index 0. For unmasked generation, remove the GrassWeight sample and rejection block. Verify the current HLSL helper signatures and compile the node before enabling the runtime setup.

Do not copy the historical cubic mask threshold or sapling scale: they can reject low painted weights or shrink authored grass clumps. Keep user-authored acceptance curves when intentional.

## Optional grass assets

When the user chooses generated starting assets, [create_grass_clumps.py](scripts/create_grass_clumps.py) can create SM_GrassClump_01, SM_GrassClump_02 and shared M_GrassClumps in a Meshes subfolder beside the level. Execute it inside the editor's Python environment, then explicitly call create_grass_clumps with the target level's content folder. It does not run automatically and refuses existing asset names. Inspect partial assets after an interrupted run instead of overwriting them.

The helper creates centimetre-scale tapered tube blades with a roughly 80 cm footprint, 18/22 blades, 396/484 triangles and buried roots. Vertex-colour R marks root-to-tip fraction. The opaque, two-sided material uses a root-to-tip green gradient and world-position noise for horizontal WPO, with Animation Scale defaulting to 15 cm and fixed roots. Mesh bounds include corresponding horizontal padding; increase padding if increasing wind amplitude. This is a prototype asset recipe, not a platform performance guarantee.

Resolve the helper relative to this Markdown file, using the source-file path returned by GetSkills when loading it through the editor. Use an available editor Python execution tool; if that capability is unavailable, request mesh assets or report the missing capability instead of claiming assets were created.

Validate mesh bounds, material compilation, unit-scale appearance and visible wind motion. Keep WPO enabled on the spawner descriptor. Use created mesh references as Mesh1/Mesh2 defaults. Do not add permanent preview actors just to inspect the assets.

## Configure and verify

Apply [Landscape grass validation](../../runtime-generation-validation/landscape/SKILL.md) for effective grid scale/offset, vertical coverage and candidate density, and [runtime generation validation](../../runtime-generation-validation/SKILL.md) for radii, culling and scheduling.

Start in the editor: observe runtime generation near the Landscape using the editor viewport as a generation source. Verify representative positions and visible grass follows height and mask, then save the graph, level and task-owned assets. PIE is not required for this initial verification. Report unavailable numeric evidence explicitly. At the requested density, assess continuous-looking coverage only where effective grass-map weight is near 1.
