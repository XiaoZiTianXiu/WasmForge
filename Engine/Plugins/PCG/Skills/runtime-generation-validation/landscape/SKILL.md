---
name: pcg-landscape-grass-validation
description: Validate Landscape runtime grass coverage, PCG grid scale and offset, density, texture inputs and mesh selection.
---

# Landscape grass validation

Apply these recommendations to the graph's actual design. Texture-based grass recipes benefit from Landscape-aligned cells; this is not a universal PCG validity rule. Keep the shared [runtime generation validation](../SKILL.md) checks for scheduling, radii and culling.

## Coverage and grid alignment

Measure the Landscape surface bounds, component XY dimensions and component boundaries in world space, including scale, rotation and translation. Distinguish Landscape components from sections, streaming proxies and World Partition cells.

The PCG component or owner volume must cover the intended surface horizontally and vertically. Check minimum and maximum surface heights against its Z bounds. For a volume, read its brush component bounds; generated geometry can enlarge whole-actor bounds and conceal insufficient coverage.

For Landscape texture grass, target roughly 128 m execution cells while keeping each cell within one Landscape component:

| Landscape component width | Recommended cell width | Subdivision |
|---|---|---|
| At or below 192 m | Full component width | 1 x 1 |
| Above 192 m | Half component width | 2 x 2 |

This rule halves once above the threshold. A 126 m component uses 126 m cells; a 252 m component also uses 126 m cells. Small components stay 1:1; do not span several components merely to approach 128 m.

Choose a nominal grid and requested multiplier for that width: 6300 cm can use Grid64 * (6300 / 6400), and 12600 cm can use Grid128 * (12600 / 12800). PCG rounds the smallest used grid to whole centimetres and maintains exact nesting ratios. Read the effective grid sizes; adding a smaller grid can change the effective scale.

Use the component's GridCellOffset control to align cell boundaries with the Landscape component origin and, for 2 x 2 subdivision, midlines. Read back the effective offset and actual generated cell bounds. Matching scale alone is insufficient; moving the covering volume alone does not establish grid alignment. Do not move authored Landscape actors to compensate. Rotated terrain or unequal X/Y dimensions requires an explicit layout choice.

For the texture recipe, use Unbounded as the graph's default grid so Landscape queries and independent mesh-parameter/table work run once. Place Change Grid Size on the Landscape branch before Generate Landscape Textures. A bounded default that repeats invariant work per cell is a performance concern, not automatically incorrect output. The Landscape query node's separate Unbounded setting is not the execution-grid setting.

## Candidate density

For new setups, use the requested candidate density, or 10 candidates per square metre before grass-map filtering. Compute areaM2 from effective cell width and height in metres, then set Num Elements to min(1000000, ceil(targetDensity * areaM2)). A 63 m square cell needs 39690 candidates; a 126 m cell needs 158760 at the default density.

Recalculate after grid-size or density changes. Use cell area, not the covering volume or proxy area. The cap is a workflow guardrail, not a performance guarantee. If capped, report the achieved candidate density. For an existing setup, preserve its prior density across grid changes unless a new target is requested.

Filtering reduces surviving density. A linear acceptance mask of 0.2 retains approximately 20 percent of candidates. Do not increase density merely to fill deliberately low-weight regions. Judge continuous coverage in areas with effective grass-map weight near 1; CPU paint weights are only a proxy when the material maps them directly to that Grass Output. If no full-weight area is available, report that visual coverage check as unverified.

## Textures, kernel and spawning

Trace painted layers through the Landscape material's Grass Output inputs. By default, SelectedGrassTypes matches those input names, not painted-layer or Landscape Grass Type asset names. For an existing node, check bTagDataWithLandscapeGrassTypeAssetNames: when enabled, it uses legacy asset-name matching, which can be ambiguous when multiple inputs share one asset. Check the effective selection, including input overrides, against the material before diagnosing missing or invalid textures. Verify texture output order, HLSL slice indices and typed input pins. Read actual Custom HLSL source; graph connections alone omit kernel behavior.

For the Generate Landscape Textures recipe, Get Layer Weights and Sample Virtual Textures on Get Landscape Data are unnecessary unless another consumer needs them. Retain intentionally required sampling and query behavior.

Compare the kernel's acceptance curve with actual weights. The historical expression random + 0.1 > weight^3 rejects every candidate below about 0.46416; it can empty low-weight areas despite successful GPU execution. Distinguish authored filtering from an unsuitable copied response. Do not modify paint to make a sample kernel work.

For Primitive Data spawning, check MeshPath is a soft-object mesh reference on each table row and MeshIndex is a valid integer row index on every surviving point. Verify graph parameters/getters, row order, output attribute declarations, selector mappings, cull overrides and mesh scale. Existing Weighted selection can be valid; do not replace it solely to match the setup recipe.

Use [inspection and debugging](../../debug-inspection/SKILL.md) to verify representative cells, finite positions, terrain height and visible output. Successful shader compilation or a screenshot alone does not establish numeric height accuracy, surviving count or runtime cost.
