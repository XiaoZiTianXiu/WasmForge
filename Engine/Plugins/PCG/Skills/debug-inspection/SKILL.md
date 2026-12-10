---
name: pcg-debug-inspection
description: Gather PCG configuration, execution-source and node-data evidence, including partitioned GPU generation.
---

# Debug and inspection

Use targeted GetNodeDataView queries first when the node and execution source are known and editor tools are available. Use output-data logging for a broad execution trace, or as the primary option in standalone/cooked environments where editor inspection is unavailable.

## Output-data logging

pcg.GraphExecution.LogOutputData 1 logs output metadata: data types, domains, attributes, tags and pins. Mode 2 adds deep descriptions with element-value tables. pcg.GraphExecution.LogOutputDataMaxElements limits rows per metadata domain (default 32); start with that bound rather than dumping a large dataset.

Record the prior CVar values, enable the selected mode before the execution to diagnose, collect the resulting log and restore those values afterward. This is execution logging, not a query of previously cached output. Set it before graph compilation/execution so GPU capture requirements are included. Verify the intended graph actually executes and correlate source, node and pin labels across runtime cells.

Mode 2 is useful for agents because it puts structured samples into the ordinary log, including GPU data through readback where supported. It covers every executed element, so many cells/nodes can produce substantial output despite a per-domain row limit. Treat truncated tables as samples, not full datasets. GPU capture/readback can perturb timing; keep these runs separate from performance baselines. Report readback failures or unavailable data rather than interpreting missing rows as empty generation.

Use logs to locate a failing stage, then narrow to the relevant node/source with GetNodeDataView when available. For a standalone reproduction with no editor inspection, the bounded mode-2 dump can be the main evidence source.

## Targeted inspection

Read graph wiring, node settings, component assignment and instance overrides. For Custom HLSL, use the current source-text accessors; graph structure does not include the full shader or every subobject setting. Consult live tool schemas rather than hardcoding argument encodings.

Identify the relevant execution source and node invocation. Partitioned/runtime graphs can execute in local cells or componentless sources, and subgraphs or loops can execute one node multiple times. Keep that context with the evidence.

Use GetNodeDataView on the relevant node/output pin. It can enable capture and request generation, so account for this temporary inspection work when reviewing or profiling an existing setup. Select the execution source and stack from the tool's returned choices. When capture, execution or readback is pending, return to editor ticks and query again; do not repeatedly regenerate or block the editor thread while waiting. If unavailable, report the reason.

CPU and GPU data use the same workflow where the tool supports them. Without rendering, GPU proxies and unread textures can be unavailable. A missing cache entry is not evidence of empty output. Do not force CPU execution or add persistent readbacks to disguise unavailable GPU evidence.

Check a bounded sample for finite positions, expected terrain height, spatial coverage and relevant attribute/mask values. Candidate count is not surviving count. Corroborate with the actual runtime source's generation and visible output; the parent component's generated flag or a CPU instance count alone is insufficient for GPU-managed runtime cells.

- Surface data, including Landscape or mesh surfaces, is not a point table. A zero-element view alone does not prove that no surface data flowed.
- A terminal Debug node has no output pin. Inspect upstream data and its debug visualization.
- An unconnected graph Output can leave the component output empty while another branch generates successfully.

Use the current editor world and viewport for initial verification, allowing asynchronous generation/capture to finish. Runtime generation driven by the editor viewport is valid evidence for that environment; PIE is a later check only when needed for a specific question or requested by the user. Distinguish structured data from visual observations and report the environment actually tested. Restore temporary inspection/profiling settings where changed.
