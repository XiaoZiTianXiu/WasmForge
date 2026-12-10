---
name: 'UAF'
purpose: 'Runtime execution engine for the Unreal Animation Framework (UAF)'
status: 'experimental'
status_remark: 'In active development with several partial refactors'
---

## Status

This module shipped previously as the "AnimNext" plugin. The new name UAF should be used for all future classes and structures.  Do not create any class or function with the name AnimNext.

There are two competing runtimes: Traits and AnimNodes.  The Trait system is being deprecated and should not be extended.

## Usage Notes
- This module is for core foundation concepts.  Specific High Level Concepts are implemnted in individual UAF named plugins.  For instance, choosers are in UAFChooser and AnimNodes are in UAFAnimNode. 

- UAF is designed to run on worker threads.   Data is copied into shared variables and module variables from the game thread. All execution within a UAF system should assumed to be on a worker thread.  Do not introduce any additional game thread dependencies

## Dependencies

- `HierarchyTableRuntime`/`HierarchyTableAnimationRuntime` back the Abstract Skeleton label/attribute system;
- Must not add a real link dependency on `UAFUncookedOnly` — that would pull compiler/editor code into cooked builds.

## Adding new code

- Do not add new traits.  Add new nodes to `../../UAFAnimNode`.  Inspect the plugins two levels up (in `../../`) to see if the concept is a better fit in one of those locations. 


## See also

- `../UAFUncookedOnly` — compiler/schema/asset-authoring layer for these assets; also the module that dynamically loads editor UI.
- `../UAFEditor` — interactive graph editor, asset browser, and Rewind Debugger integration.
- `../../UAFAnimNode` — AnimNode system that should be extended for new node concepts
- `../../UAFChooser` — Integration of choosers into UAF
- `../../UAFStateTree` —Integration of state tree and related editors into UAF

