---
name: 'Composure'
purpose: 'Runtime element-and-pass pipeline for legacy Composure'
status: 'production'
status_remark: 'legacy; maintained for existing workflows'
---

## Purpose

Legacy Composure builds real-time composites from a hierarchy of `ACompositingElement` actors with ordered Input, Transform, and Output passes. Modern Composure uses the `Composite` modules and `ACompositeActor` instead.

## Status

This module remains available for existing legacy Composure workflows. New workflows and features belong in modern Composure; changes here should be limited to compatibility and critical bug fixes.

## Usage Notes

- Refer to this module and its plugin as **legacy Composure**. The newer system's product name is **Composure**, while its code and some UI-facing actor and mesh names use **Composite**.
- The bundled Blueprint and material content supports existing legacy workflows and should not be used as the foundation for new workflows.

## See also

- `../ComposureEditor/README.md` — legacy Sequencer integrations
- `../ComposureLayersEditor/README.md` — legacy element-authoring panel and editor UI
- `../../../Composite/Source/Composite/README.md` — modern Composure runtime framework for new work
