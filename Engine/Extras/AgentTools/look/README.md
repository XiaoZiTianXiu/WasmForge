# The look core (`Engine/Extras/AgentTools/look`)

One image comparison for every look check: web against native (both renderer tiers), the size-cut look gate, the
command-line capture and the look toolset all call `compare.py`.

```bat
:: A/A floors from N runs of one build (the run-to-run spread a test must stay inside)
python Engine\Extras\AgentTools\look\compare.py floors --runs <run1> <run2> <run3> --out <floors.json>
:: a test run against a reference run, judged by the floors
python Engine\Extras\AgentTools\look\compare.py --ref <native run> --test <web run> --floors <floors.json> --out <dir> --sheet
:: the self-test: synthetic views, an A/A pass and a deliberate regression (a gamma change, like r.TonemapperGamma) that fails
python Engine\Extras\AgentTools\look\compare.py selftest
```

A run folder holds one image per view (`<view>.png`). The harness writes them: on the web, webrun.py's `--shots` or a fixture's
`shot=` input steps (anchored on READY); natively, `HighResShot` from a fixture's `-ExecCmds`. Metrics per view and per 3x3
region: CIEDE2000 mean and p95, luma SSIM, luma shift, mean |dRGB| (the "within 1/255" yardstick), share over 16,
and the bright-quarter luminance ratio (auto exposure).

Status (2026-10-31): the compare core and its self-test, and UE59WebTest's `look` fixture on the web. Not yet built:
- the engine-side camera driver (`Look.Run <views.json>`: fixed views with settle frames and frozen time, a large game's look tool's logic,
  engine-only);
- the arm runner (D3D12 SM6, D3D12 at web cvars, D3D12 ES3_1, native Dawn SM5 and ES3_1, Chrome SM5 and ES3_1).

The native arms need a local GPU; the Chrome arms run on cloud Linux hosts with an NVIDIA L4. Needs numpy and Pillow; scipy is used when it
is present.
