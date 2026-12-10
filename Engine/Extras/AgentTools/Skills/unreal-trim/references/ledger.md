# Ledger rows, the checkpoint write-up, decision cards

## 1. Ledger row (one per measured build; `Saved/Trim/ledger.jsonl`, rendered to `ledger.md`)

```json
{
  "row": 7,
  "utc": "2026-11-12T14:05:00Z",
  "machine": "<host>",
  "engine_commit": "<sha or CL>", "project_commit": "<sha>",
  "platform": "Wasm", "config": "Shipping",
  "commands": { "build": "...", "cook": "...", "stage": "..." },
  "change": "engine plugins off by default + 9 plugins (one lever)",
  "yardstick": { "name": "web before play", "bytes": 30212345, "session_bytes": 41234567 },
  "totals": { "wire": 30212345, "store_bps": null, "install": 81234567 },
  "by_file_kind": { "containers": 0, "binary": 0, "pak": 0, "loose": 0 },
  "by_container_kind": { "exports": 0, "bulk": 0, "optional": 0, "shader_code": 0, "headers": 0, "padding": 0 },
  "by_class": { "texture": 0, "sound": 0, "staticmesh": 0, "skeletal": 0, "anim": 0, "material": 0, "niagara": 0, "ui": 0, "blueprint": 0, "data": 0, "level": 0, "other": 0 },
  "code": { "code_bytes": 0, "data_bytes": 0, "functions": 0, "wire": 0 },
  "delta_vs_prev_kept": -12190000,
  "checks": { "jsonexport": "pass", "consistency": "pass", "boot": "pass", "coverage": "pass", "logscan": "0 new", "look": "n/a", "perf": "n/a" },
  "threshold": 50000,
  "decision": "kept",
  "note": "row 6's stage plus the plugin list; no look change expected (no shader or content change)"
}
```

Rules: every row names its machine, both commits, configuration and platform; an estimate is never a row; a reverted row stays
in the ledger with its reason.

## 2. The write-up for the user (checkpoint and final)

1. **Goal and yardstick:** the user's target, how it is measured, the baseline row.
2. **Result:** baseline and current totals on the yardstick (and the other yardsticks), with the share of each file kind.
3. **Where the bytes are now:** the top 20 items (files, classes, packages, modules) with bytes and share.
4. **Rows:** a table of every row (kept and reverted): change, saving, checks, decision, why.
5. **Trade-offs taken:** each with the user's decision, the evidence (sheet, capture, numbers) and how to undo it.
6. **What is left:** the next levers ranked, each with its expected saving, cost, risk and the check it needs.
7. **Decisions for the user:** one card each (below).
8. **Method and limits:** what was measured and how, what was estimated, what the runs covered and did not cover.

## 3. Decision card (one per question to the user)

```
Card: <short id>
What: <the lever, in one sentence>
Saves: <bytes on the yardstick, measured or estimate>
Costs: <the visible, audible, gameplay or speed change, measured: e.g. "lawn close-ups lose 17 % of fine detail at 1440p">
Evidence: <sheet path, capture, numbers>
Options: A <...>  B <...>  C <keep as is>
Recommendation: <one option, one reason>
```
