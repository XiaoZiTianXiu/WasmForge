---
name: 'Composite'
purpose: 'Actor, layer, and pass framework for real-time compositing'
status: 'production'
---

## Purpose

The current system's product name is **Composure**, but its modules, C++ types, source, and some UI-facing actor and mesh names use **Composite**. Refer to the older `Composure` plugin as **legacy Composure** when distinguishing the two systems.

`ACompositeActor` is the canonical entry point. It assembles CG renders, media plates, and shadow or reflection elements through an ordered stack of `UCompositeLayerBase` and `UCompositePassBase` objects, then submits the resulting render work to `CompositeCore` each frame.

## Usage Notes

- Only one `ACompositeActor` can be active locally in a world at a time; activating one deactivates the others.
- The Alpha Output and Support Primitive Alpha Holdout renderer settings must both be enabled. Enabling primitive alpha holdout requires a full engine relaunch.
- Disable project-default Auto Exposure for predictable compositing. The editor prompts when this recommendation is not met.
- Add user-facing pipeline behavior by deriving from `UCompositeLayerBase` or `UCompositePassBase`. Low-level scene-view-extension and render-work framework changes belong in `CompositeCore`.

## Testing

- Automation tests live in `Private/Tests/` under `Composite.UnitTests.*`. Rendering-pass tests require a non-null RHI.

## Deviations

- `Composite.Build.cs` sets `bTreatAsEngineModule = true`. Reason: the rendering implementation requires access to Renderer `Internal/` functionality.

## See also

- `../CompositeEditor/README.md` — Composure authoring UI and editor integrations
- `../../../CompositeCore/Source/CompositeCore/README.md` — low-level scene-view-extension and render-work framework
- `../../../Composure/Source/Composure/README.md` — legacy Composure implementation, not the system for new work
