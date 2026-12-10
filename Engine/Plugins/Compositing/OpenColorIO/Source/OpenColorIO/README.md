---
name: 'OpenColorIO'
purpose: 'Provides CPU and GPU OpenColorIO color transforms for images, render targets, and viewport display'
status: 'production'
---

## Usage Notes

- Use `UOpenColorIOConfiguration::TransformColor` and `TransformImage` for CPU-side data and offline or tooling work. Use `FOpenColorIORendering` or a display extension for textures, render targets, and per-frame viewport rendering.
- Blueprint code should use `UOpenColorIODisplayExtensionWrapper` to activate OCIO for in-game viewports. It is a `UObject` owner for the scene-view extension, not necessarily an extension point for external implementations. C++ integrations needing custom activation or lifetime control can use `FOpenColorIODisplayExtension` directly.

## Testing

- DX12 HLSL generation is unit-tested in the native OpenColorIO library by the `test_dx` CTest case, built with the `test_gpu_exec` target.
- No dedicated UE tests ship with this module. UE integration is covered internally by automation in a sandbox virtual-production QA project.

## Dependencies

- Consumers that need real-time shader transforms must depend on this module. `OpenColorIOWrapper` is a lower-level shim around the native library and does not provide GPU color-transform execution.

## Adding new code

- Is the code required for runtime rendering? Add it to this module.
- Does it define serialized state or cooked OCIO data? Add it to this module.
- Does it only adapt the native library API without adding UE rendering support? Add it to `OpenColorIOWrapper`.

## Performance Expectations

- Runtime cost is primarily determined by the generated transform shader. If its cost is unacceptable, the legacy GPU processor project setting is a potentially lower-quality alternative.

## See also

- `../OpenColorIOEditor/README.md` — editor tooling and scripting support for OCIO assets and viewports
