---
name: 'CompositeEditor'
purpose: 'Editor authoring UI and integrations for modern Composure'
status: 'production'
---

## Purpose

The current system's product name is **Composure**, but its modules, C++ types, source, and some UI-facing actor and mesh names use **Composite**. Refer to the older `Composure` plugin as **legacy Composure** when distinguishing the two systems.

CompositeEditor owns the Composure panel and its editor-only authoring integrations, including details customizations, actor factories, Sequencer, color grading, and Object Mixer support.

## Usage Notes

- Runtime actor, layer, and pass behavior belongs in `Composite`; this module is limited to editor presentation and authoring workflows.

## See also

- `../Composite/README.md` — runtime actor, layer, and pass framework
- `../../../Composure/Source/Composure/README.md` — legacy Composure implementation, not the system for new work
