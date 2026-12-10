---
name: pcg-manual-edit
description: Recognize PCG-generated actors and instances, explain why direct edits to them are lost on regeneration, and direct persistent changes to manual edits or graph changes instead.
---

# Manual edits

PCG output is regenerated, so changing generated actors or instances directly is not a persistent edit. A manual edit is a delta stored on the PCG component and applied to a node's points during every generation, so it survives regeneration. Manual edits are authored by the user in the editor viewport; the editor tools do not expose them to agents yet.

## Recognize generated output

- Actors spawned by PCG carry the actor tag "PCG Generated Actor".
- Instanced static meshes created by PCG are components tagged "PCG Generated Component" on the PCG actor or a target actor, not standalone actors.
- Before moving, deleting or editing the properties of anything in a level, check whether it is generated.

## Why direct edits are lost

A direct edit survives only while its node is not re-run. Regeneration with unchanged inputs can reuse the existing actors, so a hand edit can appear to hold, then revert later. Anything that re-runs the node reverts it silently: an upstream or graph change, a seed or parameter change, a cleanup followed by generation, partitioned or runtime regeneration. Moved actors snap back and deleted actors return. Nothing is logged.

Do not edit generated output directly unless the user explicitly wants a temporary change. When asked to move, delete or add generated content, explain that a direct edit will not last and offer these options instead.

## Persistent alternatives

- **Change the graph** when the request is a rule rather than a few specific results: adjust parameters or seeds, filter points out, add exclusion volumes or input data. This can be done with the editor tools, and it is the only way to make an actor not exist, since manual deletion keeps the point at zero scale.
- **Manual edit in the viewport** when the user wants a few specific results moved, removed or added. Manual edits are for a handful of individual fixes; if many points need editing, change the graph instead. Give the user these steps:
  1. In the PCG graph editor, select the node to edit and enable Mark for Viewport Editing. The marker is saved in the graph asset.
  2. Regenerate, then select the PCG component in the level. The Viewport Editing panel lists the marked nodes and the edit types.
  3. Select a point in the viewport and move it with the gizmo, press Delete to delete it, or Alt+click to insert a copy. Right-click for Remove Selected Override or Remove All Overrides.
  4. Save the level or external actor package that owns the component; the edits are stored there.
- **Place a separate actor** when the user wants to add one specific item and it does not need to be part of the generated set. An actor that is not spawned by PCG is not touched by regeneration, and agents can place it with the editor tools. It does not inherit the graph's rules, such as density, exclusions or cleanup.

## Choosing the node to edit

Any node upstream of the spawner can be edited, and every node downstream of the edited one still processes the edited point, so choose by intent. An early node moves the source point and affects every branch fed by it. A node just before the spawner sets the final position for that spawner only.

## Limits

- Spawn Actor output is not supported. Do not offer manual edits for actors spawned by PCG, and do not work around it by editing the node that feeds the Spawn Actor node: deletion keeps the point at zero scale, and Spawn Actor still spawns an actor for it. To change Spawn Actor output persistently, change the graph or place a separate actor.
- Deletion sets the point's scale to zero; the point still flows downstream. Static mesh instances at zero scale are invisible.
- Edits change point transforms only. There is no manual edit for attributes, actor properties or mesh selection.
- Edits are matched to points by position. If an upstream change moves the generated points, the edits on them stop applying without a warning.
