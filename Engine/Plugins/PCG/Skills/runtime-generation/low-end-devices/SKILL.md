---
name: pcg-runtime-generation-low-end-devices
description: Configure PCG runtime generation for handheld and mobile devices with limited memory, sampler budgets and shader capabilities.
---

# Runtime generation on low-end devices

Use these recommendations when setting up or tuning runtime generation for handheld, mobile and other constrained devices. Apply them alongside [runtime generation validation](../../runtime-generation-validation/SKILL.md) and [performance analysis](../../performance/SKILL.md).

## Texture inputs and shader kernels

- On Custom HLSL texture input pins, disable **Allow Multiple Data** (`bAllowMultipleData = false`). The single-data path avoids reserving arrays of texture bindings and samplers, which can exceed low-end shader limits. Ensure the upstream pin supplies one data item; disabling this flag does not combine separate textures.
- On **Generate Landscape Textures**, enable **Output Texture Array** (`bOutputTextureArray = true`; defaults to false). This outputs a single Texture2DArray data item rather than separate texture data per slice. Use a compatible texture-array input and sample the intended slice in the consuming kernel. A texture array is one resource with multiple slices, not an array of separately bound textures.
- Avoid SM6-only features such as wave operations in Custom HLSL kernels targeting these devices. Use shader code supported by the target platform's shader model and RHI; desktop editor compilation alone does not establish compatibility.

## Static Mesh Spawner

For GPU spawning, enable **Setup Culling Cells** (`bSetupCullingCells = true`) in the advanced GPU settings on **Static Mesh Spawner**. Start with **Culling Cell Size** = **2048 cm**, the size default; the enable flag defaults to false. This experimental option lets the renderer reject spatial groups of instances early on the CPU and can substantially reduce draw calls and rendering memory costs. Measure with representative density and visibility; the cells themselves also require storage.

## Persistent runtime settings

Check effective values and applicable ini/device-profile overrides first. Omit settings already satisfied from recommendations; discuss the tradeoff before proposing changes to intentional project values.

For settings that need changing, recommend the project's low-end platform Engine.ini configuration, under `[ConsoleVariables]`. Use `Config/DefaultEngine.ini` if they should apply to every platform. If the project manages these through device profiles, set the corresponding `+CVars=` entries in the intended profile instead.

```ini
[ConsoleVariables]
pcg.RuntimeGeneration.NumGeneratingComponents=1
pcg.VirtualTexturePriming.Enable=0
```

- **NumGeneratingComponents** defaults to 4. Reducing it to 1 limits concurrent runtime generations and their overlapping working data, reducing peak memory spikes. This trades generation throughput and latency for memory; check that generation still keeps ahead of player movement.
- **VirtualTexturePriming.Enable** defaults to true. Disable it to avoid the per-frame priming work for components requesting virtual textures. This removes proactive VT page requests: when a graph samples virtual textures, verify residency and output quality during movement before keeping the setting.

Start verification in the editor. For final platform validation, check shader compilation and representative runtime movement on the target device, including peak memory, generation latency, draw calls and visible output.
