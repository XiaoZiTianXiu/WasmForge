---
name: 'CompositeCore'
purpose: 'Primitive holdout compositing pipeline and the generic scene-view-extension render-pass framework built from it'
status: 'production'
---

## Purpose

CompositeCore provides a built-in primitive holdout pipeline through a lightweight scene-view extension. It renders registered primitives separately, slightly dilates the result, and composites it back while bypassing post-processing such as TSR and filmic tone mapping. This is useful for display-space content such as media that should not acquire temporal smearing or the Unreal Filmic Tone Curve.

The same scene-view-extension infrastructure also executes generic render work. `FRenderWork` describes frame-scoped preprocessing and post-processing pass graphs.

`Composite` builds its general-purpose compositing pipelines and authoring functionality on this framework without adding its broader dependency set to the core module.

## Usage Notes

- Register holdout primitives through either `UHoldoutCompositeComponent` or `UCompositeCoreSubsystem`.
- `FRenderWork` is the lower-level integration surface; most general-purpose compositing consumers should use the higher-level `Composite` module.
- The Alpha Output and Support Primitive Alpha Holdout renderer settings must both be enabled. Enabling primitive alpha holdout requires a full engine relaunch.

## Testing

- This module has no in-tree automation tests. The pipeline has automated coverage in an internal virtual-production QA sandbox project.

## Dependencies

- Keep new dependencies minimal so engine modules enabled by default can depend on CompositeCore without pulling in the full compositing toolset. Functionality requiring broader dependencies belongs in `Composite` unless it is essential to the core framework.

## Deviations

- `CompositeCore.Build.cs` sets `bTreatAsEngineModule = true`. Reason: the scene-view-extension implementation requires access to Renderer `Internal/` functionality.

## See also

- `../../../Composite/Source/Composite/README.md` — higher-level compositing pipelines and authoring functionality
