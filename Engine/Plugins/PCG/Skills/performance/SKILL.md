---
name: pcg-performance
description: Use pcg.LogProfilingData to analyze PCG execution costs by source and grid, reduce repeated work and minimize CPU/GPU transfers.
---

# PCG performance and optimization

For handheld or mobile targets, also follow [low-end device guidance](../runtime-generation/low-end-devices/SKILL.md).

Begin with the intended output, target platform, execution environment and representative generation-source movement. Preserve output semantics while identifying expensive work. Use [runtime generation validation](../runtime-generation-validation/SKILL.md) when excessive work comes from coverage, grid or radius settings.

## Profile first

Development Editor profiling is quick to collect and useful for iteration, but is not representative of game performance. CPU costs can be substantially higher than in a standalone build. GPU timings may be closer, but the difference varies across nodes and kernels; do not assume editor timings represent target runtime performance.

For the most representative measurements, run a standalone **Test** configuration build on the target hardware with `pcg.LogProfilingData` enabled. If Test is unavailable, use standalone **Development**, which is still preferable to Development Editor. Use editor measurements for fast comparisons, then confirm important conclusions in the standalone build. Record the build configuration and execution environment with the results.

Use pcg.LogProfilingData as the primary starting point. Record its current value, set pcg.LogProfilingData 1 before the execution being measured, collect the LogPCG tables after generation, then restore the prior value. It is available in profiling-enabled editor/non-shipping builds; verify availability in the current build.

The tables identify the execution source, graph and grid, then report node calls, CPU preparation/execution/post-execution time, GPU time and output CPU/GPU data memory. Compare tables across Unbounded and bounded grid executions to see where work runs and how often it repeats. Preserve source/grid identity when aggregating cells; loop iterations and stacks can be combined into node totals.

Separate first execution (loading, compilation and cold caches) from repeated generation. Compare equivalent source movement, active cells, quality settings and output density. A zero GPU time can mean unavailable timing: the logger displays zero for unset values. Output-data memory is not peak process or renderer memory, and summed CPU/GPU node times are not necessarily wall-clock latency because work may overlap.

## Reduce repeated work

Do as much work on Unbounded as the graph's semantics allow. Move cell-independent queries, parameter reads and primitive-table construction upstream of bounded Change Grid Size nodes. Confirm the profile shows those operations once at Unbounded rather than repeated across every local cell.

Keep cell-dependent terrain extraction, bounded sampling and per-cell generation at the grid where their inputs and bounds are valid. Do not lift a bounds-dependent query to Unbounded merely to reduce its call count if that changes the result or creates an oversized intermediate. Check the cost and memory tradeoff after restructuring.

## Keep GPU work together

Minimize CPU-to-GPU uploads and GPU-to-CPU readbacks. Group compatible GPU nodes/operations so data can stay resident; look for CPU nodes inserted between GPU stages, repeated uploads of shared inputs and inspection-induced readbacks. Validate actual execution boundaries rather than assuming every adjacent GPU node fuses.

Remove unnecessary transferred attributes, unused texture slices and intermediate data only after checking downstream consumers. Avoid persistent CPU readbacks added solely for validation. Take numeric inspection captures separately from the performance baseline when they add transfer or capture costs.

## Reduce per-frame runtime cost

When the user asks to reduce runtime game-thread cost or profiling shows frame pressure from PCG, consider `pcg.FrameTime`. It controls the runtime graph executor's per-frame budget in milliseconds and defaults to **5 ms**. Check the effective value and applicable ini/device-profile overrides first. If still at the default, suggest **1 ms** as a starting point; preserve intentional project settings unless measurements justify revisiting them. Do not introduce a budget question during routine setup or validation.

Reducing this budget spreads work over more frames rather than removing it. Check that the increased generation latency still keeps ahead of movement. It is a cooperative executor budget, not a hard cap on all PCG game-thread work or GPU cost.

Editor-world generation uses `pcg.EditorFrameTime` (**15 ms** by default); PIE/game worlds use `pcg.FrameTime`. Inspect runtime configuration without entering PIE solely to read it, and do not treat editor-world timing as evidence of the runtime budget.

## Verify improvements

Rank changes by measured repeated cost, transfer cost or memory footprint. Change one meaningful factor, repeat the representative workload, and compare cost alongside surviving counts, coverage and visible output. Report the measurement context, before/after evidence and remaining bottleneck. Use a more detailed CPU/GPU trace when these tables cannot explain scheduling stalls, transfer waits or renderer cost.
