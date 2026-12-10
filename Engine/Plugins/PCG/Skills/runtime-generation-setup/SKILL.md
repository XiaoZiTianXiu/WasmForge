---
name: pcg-runtime-generation-setup
description: Inspect a level, identify what PCG should apply to, and choose a setup for the requested output.
---

# Runtime generation setup

PCG runtime generation is currently not supported in UEFN. If the target is UEFN, explain this limitation and do not apply this setup workflow.

For handheld or mobile targets, also follow [low-end device guidance](../runtime-generation/low-end-devices/SKILL.md).

Start with the currently loaded level. If the user names a different level, load that level first. Identify what the user wants PCG to apply to before choosing a recipe. Start with explicitly named or selected actors; otherwise inspect likely targets near the current editor viewport. Viewport proximity is a clue, not confirmation of intent.

A level may contain Landscape, MeshTerrain, ordinary static meshes, a mixture of these, or no terrain. Do not classify the whole level from the first surface found. If the intended target or region is unclear, ask what the user wants to generate and which surfaces or actors it should apply to. For mixed targets, establish whether the request covers one surface type or several before selecting the relevant recipes.

Inspect the chosen targets' transforms, world-space bounds, existing PCG actors and graphs, relevant material inputs and available mesh assets. Reuse a partial setup when resuming work.

If the requested output needs assets and the user has not already chosen them, ask whether they have existing assets they want to use or would like some generated as a starting point. Tailor the question to the requested output and offer generation only where supported. Mention suitable selected or existing assets when useful, but do not assume their presence means the user wants them. Combine this with any target clarification rather than asking a series of separate questions.

- For grass on Landscape, use [Landscape grass setup](landscape/SKILL.md).
- For grass on MeshTerrain, use [MeshTerrain grass setup](meshterrain/SKILL.md).
- Scattering grass on arbitrary static meshes is a future recipe. Do not substitute Landscape or MeshTerrain assumptions for it.

These recipes do not cover every level or PCG use case. When none fits the intended target, explain the gap and establish an appropriate approach rather than forcing a terrain recipe.

State the selected approach and any missing inputs. If there is already a working setup and the request is validation or tuning, start with [runtime generation validation](../runtime-generation-validation/SKILL.md) instead.

Create graph assets in a PCG subfolder beside the target level unless the project or user specifies another location. Reuse the chosen assets; generated helper meshes belong in a Meshes subfolder beside the level.

Create the PCG component without a graph. Set its generation trigger to GenerateAtRuntime and read it back before graph assignment. Configure partitioning, component coverage and the intended generation sources before activating the graph. Avoid convenience spawning tools that assign a live graph before these properties can be set.

Disable bThrottleCPUWhenNotForeground in EditorPerformanceSettings while doing the work so the editor keeps updating when alt-tabbed away; restore its previous value afterward. Compilation, generation and readback need editor ticks: return control between queries and wait for completion before interpreting empty results.

After building the graph, follow [runtime generation validation](../runtime-generation-validation/SKILL.md) to dial in the setup and validate actual runtime generation. A forced editor execution alone does not demonstrate runtime scheduling.
