---
name: pcg
description: Guide PCG runtime generation setup, validation, performance and debugging, and handle requests to edit generated output. Other offline/editor-only authoring workflows are not yet covered.
---

# PCG

PCG runtime generation is currently not supported in UEFN. For UEFN requests, explain this limitation and do not apply the runtime generation setup or validation recipes.

These skills currently cover runtime generation scenarios and requests to edit generated output. Other offline/editor-only PCG authoring skills will be added later. This scope is not a recommendation to use runtime generation: preserve the user's intended generation mode, and do not convert an offline setup to runtime to fit these recipes. If the intended mode is unclear and affects the task, clarify it before choosing a setup recipe.

For other offline/editor-only requests, explain the current coverage gap. Profiling and inspection techniques may still apply, but runtime scheduling, generation sources and runtime setup recipes should not be imposed on those workflows. Verifying runtime generation in the editor is distinct from authoring an offline-only setup.

Identify the target level, graph and execution source, then select the relevant area. One graph can have multiple components, runtime cells and parameter overrides.

- [Runtime generation setup](runtime-generation-setup/SKILL.md): inspect the level, identify the intended targets and choose a recipe for a new setup.
- [Runtime generation validation](runtime-generation-validation/SKILL.md): validate an existing runtime PCG setup, whether created manually or through these skills; identify issues and recommend configuration fixes.
- [Performance and optimization](performance/SKILL.md): profile execution costs and identify repeated work and CPU/GPU transfers.
- [Debug and inspection](debug-inspection/SKILL.md): inspect execution data and diagnose unexpected results with targeted queries or log dumps.
- [Manual edits](manual-edit/SKILL.md): recognize generated output and make changes to it that survive regeneration. Read this before moving, deleting or editing any PCG-generated actor or instance.

Use the available editor tools and their live schemas. Keep changes within the requested scope and preserve unrelated assets and graph design. A request to validate a setup does not authorize persistent edits.

Prefer verification in the current editor world and viewport. Runtime generation can be exercised there using editor generation sources; entering Play In Editor (PIE) is not required for initial setup or validation and can be expensive in large projects. Treat PIE as a later step for a specific question that editor checks cannot answer, or when the user requests it. Do not launch PIE just to complete a generic verification checklist. Report the environment actually tested.

For all modifications, follow the project's source-control workflow. Check out edited assets and add new saved assets, including external actor packages, to the task changelist. Preserve unrelated pending changes and leave the result unsubmitted.

These Markdown files are the maintained instructions. With PCGToolset enabled, the editor exposes them through ListSkills and GetSkills; linked skills can be loaded individually. Read only the sections needed for the task.
