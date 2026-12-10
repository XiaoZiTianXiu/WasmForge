# UbaVisualizer

For the native Wayland/OpenGL Linux implementation, UBT build command and WSLg
testing, see [README-Linux.md](README-Linux.md). Windows retains its D2D backend.

An independent native iteration of UbaVisualizer. The original `Visualizer` module,
target, trace protocol, and settings are not replaced. Windows still uses Direct2D
by default; this is not a web UI or a new rendering framework.

## Build and run

From the engine checkout root:

```powershell
Engine/Build/BatchFiles/Build.bat UbaVisualizer Win64 Development -NoVFS -NoUBA -WaitMutex
Engine/Binaries/Win64/UnrealBuildAccelerator/x64/UbaVisualizer.exe -listen
Engine/Binaries/Win64/UnrealBuildAccelerator/x64/UbaVisualizer.exe -file="D:/traces/build.uba"
```

`-NoVFS` avoids requiring a virtual filesystem/cache service on this workstation.
The existing `-named`, `-host`, `-port`, `-replay`, `-parent`, `-config`, `-gdi`,
`-d2d`, owner filtering, and executable-copy arguments remain available.
Settings and the temporary executable copy use a separate `UbaVisualizer` name.
No existing IDE/plugin integration is switched to the new executable automatically.

## Layout and controls

- Full-width, single-line session headers. The timeline's left gutter is 18 pixels
  in dense mode, expanding only enough for the visible lane-number digits;
  machine information is above the lanes rather than in a sidebar.
- CPU, memory, network, and drive graphs retain the **same time transform as process
  bars**. Late starts, early stops, and reconnect gaps retain their real positions.
  The single bottom ruler shares this transform; there is no duplicate top ruler.
  Enable **Cursor** for cross-session time correlation.
- Click anywhere on a helper header except its info/link buttons to collapse or
  reopen that session. **Layers** provides **Expand all helpers / Collapse all
  helpers** directly; the context menu also has both commands. Options contains
  **Auto-collapse disconnected sessions** and **New helpers start collapsed**.
  Bulk actions and automatic policies leave the coordinator alone. The new-helper
  default applies only to future arrivals; manual overrides survive policy toggles
  and are cleared on a new trace. Disconnected history is not deleted.
- Stable session order is the default; **Sort active sessions on top** is optional.
- The quiet **Layers** control opens all visible-layer toggles directly, without
  submenu navigation. On Windows, **Ctrl+L** opens the same menu. The toggles also
  remain under **Options > Overview layers** and in the right-click menu. There is
  no always-visible row of individual layer buttons.
- The compact summary prioritizes **finished / total**, **remaining**, and an
  explicit **error count**. Its count badge is green with zero errors and red when
  errors are recorded. These counts remain visible even with the Progress layer
  disabled; that layer controls the thin progress bar and optional percentage.
  Secondary metrics yield space first, and narrow windows wrap the key counts.
- Throttling and process killing appear in a compact amber/red badge on the top
  row, between build information and the view/options controls. They never add
  a row or resize the process canvas. Optional metrics yield space first; wording
  shortens on narrow windows, and nonzero errors retain priority. A kill becomes
  **Recent kill** after 800 ms and remains visible until four seconds after the
  event. Simultaneous throttling stays visible; completed traces do not claim
  ongoing scheduler activity. Alert expiry reuses the existing update cadence,
  with no added animation or timer.
- Wheel scrolls; Shift+wheel zooms time; Ctrl+wheel over the lanes changes lane
  height, over the status/rulers changes UI text size, and over active processes
  changes their maximum height. Existing drag/pan, type-to-filter, Backspace,
  timeline seek, Space pause, and numeric-keypad replay-speed controls remain.
- In Overview, type to filter boxes. Space separates case-insensitive terms:
  `world cpp` requires both terms anywhere in a process description/breadcrumbs
  or worker description/entries. Backspace edits; Esc clears. Space pauses playback
  when the filter is empty.
- While filtering in the normal overview, each session header shows its total
  matches, including collapsed helpers and matches outside the viewport. The
  coordinator count includes worker matches when Workers is enabled. The
  translucent filter panel labels its own count **visible**, keeps long queries
  within the window, and provides the compact checkbox and Esc hint together.
- **Compact view** below the filter is saved as `FilterCompactView` and defaults
  off. During a search it removes empty lanes, session headers, graphs and details,
  and includes matching processes from collapsed/disconnected sessions even when
  the process/finished-process layers are hidden. Worker matches remain available
  when the Workers layer is enabled. Timeline positions and process details remain
  available. Clearing the filter restores the overview and its collapse/layer
  settings; the compact-filter preference is retained for the next search.
- Replay keeps a trace-position/wall-time anchor: changing speed affects only
  future time, pause/resume preserves speed, and seeking preserves both the rate
  and paused state. Slowing down stops at 1x (Space pauses). Reading and drawing
  use the same clock. Manual replay holds the listener on the selected trace;
  **Return To Live** releases that hold, while **Jump To End** loads a saved file
  completely. Merely pausing a completed file cannot reopen its exhausted reader.
- Hover processes, the small **i** button beside a session name, graph samples, and
  worker records for details. In the fleet overview the rest of the header,
  including its collapse chevron, does not open a session tooltip. The legacy
  layout has the same dedicated info target at the right edge of each header.
  Double-click a process/worker to pin its report, then wheel to scroll and Esc to close.
  The outlined **i** button pins a session report. The separate external-link
  arrow beside it opens the first client-info hyperlink; it appears only when
  that helper supplies a link. The rest of the header never opens a link.
  Right-click **Pin details** also works on a header.
  Copy actions retain complete text, including portions outside the popup viewport.
- Process reports put the identity/timing fields (Binary through State) first.
  **Details** hides resource, Detours, Session and other statistics by default;
  its disclosure pins the card and remembers the expanded state for other
  process reports and future launches. Process output follows the details block.
  Error output is red and warning output is yellow, including compiler diagnostics
  that the build frontend recorded as informational output. Source links remain
  clickable.
  The Details disclosure and clickable session headers use a hand cursor.
  Error-list cards retain high-contrast text on their red error-block backgrounds;
  red/yellow text coloring is reserved for output on neutral process cards.
- Hover tooltips never flip upward over the hover point. Unpinned previews use
  only the space below the pointer, shortening or hiding when necessary.
  Pinning permits the larger scrollable card to expand/reposition within the
  window. Preparation placeholders and legacy layer hints obey the same rule.
- Large Windows error reports show completed diagnostic rows while the rest are
  parsed and laid out in bounded batches. The loading footer replaces the
  all-or-nothing preparation card as soon as rows are available. Loaded content
  can be scrolled immediately; text selection/copy becomes available when the
  complete report is ready, so partial output is never copied as a complete log.
- **Active Work view** is an explicit mode, not a visibility-checkbox preset.
  Select it in Options, or use **Ctrl+Tab** on Windows to switch views. The quiet
  **Overview** control returns to the previous overview with its layers unchanged.
  Embedded `-parent` mode starts in Active Work. Legacy minimal-preset settings
  are migrated once; `ActiveWorkView` and `AnimateActiveWork` persist separately.
- Active Work shows a compact count/error/memory summary, Horde status when
  supplied, necessary throttle/kill alerts, active bars and the bottom ruler.
  It does not display session headers, graphs or a sidebar. Process reports and
  replay/seek remain available. Bars use fractional heights, grow continuously as
  work drains, and fade labels in at a readable height. Departing rows shrink/fade
  over 220 ms while remaining rows slide into place. **Animate Active Work
  transitions** disables motion without changing the layout.

## Feature audit

| Existing data / interaction | Placement in Visualizer |
| --- | --- |
| Build progress, active count, errors, memory pressure / throttling | Prioritized count summary and inline top-row alerts; original status rows remain optional |
| Horde / shared memory / custom status messages and links | Status layer, preserving original trace-provided content |
| Session identity, hardware, CAS, zone, provider, notifications, links | Compact header plus full metadata on hover/copy |
| CPU / memory / send / receive / drive utilization and sample details | Optional aligned graph strip; exact sample hover values retained |
| Finished/active processes, idle intervals, returned/cancelled/racing work, errors, cache fetch/test and read/write phases | Original timeline data and color distinctions, with independent dark/light palettes |
| Process text, text hiding, zoom and filtering | Existing controls; tiny lanes omit text and lane numbers |
| Detours, session, storage, server, kernel statistics; process logs, breadcrumbs and assertions | Existing report builders and copy commands, now with bounded/pinnable report viewports |
| Process / helper counts, drive totals, transferred/fetched/stored file details | Optional Details layer; session report retains storage summaries |
| Host worker tracks / nested work / durations | Optional Workers layer and original worker hover/copy |
| Global active-process history | Optional Activity layer |
| Live channel discovery, concurrent trace buttons, owner filtering, shared memory and TCP sources | Existing source/reader paths; concurrent trace selectors below status rows |
| Saved traces, drag/drop, replay, pause, seek, save/copy | Existing Windows input and menu paths |
| Panel auto-expanding active bars | Explicit Active Work mode; continuous sizing and short GPU-rendered transitions |
| Light/dark theme, font sizing, settings persistence, GDI fallback | Existing options, separately persisted for Visualizer |

The trace wire format is unchanged. No synthetic cache-hit/dedup metrics were
invented for the header: richer values are shown only where the trace actually
supplies them. Some details still require recording with `-UbaDetailedTrace`.

## Rendering / CPU decisions

- Keep the existing event-driven repaint/timer model; no animation loop on an idle
  completed trace. Live updates retain the existing approximately 60 ms cadence.
- Active Work uses an additional Windows timer while a 220 ms row transition,
  180 ms text fade, or live auto-fit motion is pending: 16 ms for up to 256 rows,
  33 ms for denser workloads. Those ticks only
  interpolate existing rows, hit-test and invalidate; they do not parse the trace,
  sort processes, rebuild fonts or resize scrollbars. The timer stops when a paused,
  empty or finished panel settles, and on minimize, view switch, reset or opt-out.
  Windows reduced-motion settings are
  respected; GDI and unsupported platforms use the static layout.
- Cull off-screen/collapsed content. Binary-search each process lane to skip work
  before the visible time range; stop at its right edge.
- Cache per-series graph points and D2D path geometries. Unchanged frames reuse
  them instead of rebuilding paths or submitting every segment separately.
- Sample reduction keeps first/last/min/max in each pixel column, in time order,
  so short utilization spikes survive zoom-out. Reconnects remain separate paths.
  Raw data and hover statistics are not reduced.
- Reuse pixel-fitted, GDI-compatible DirectWrite layouts in bounded per-font
  caches (still rendered by D2D, not by the GDI backend). Fit ascent/descent to
  the available line box and use one more pixel of the existing process row for
  labels. Keep opaque process-text bitmap atlases with cached ClearType rendering;
  do not draw unreadably small labels in dense lanes. Respect the system's text
  gamma, contrast, subpixel geometry and ClearType level.
- Wide, zoomed-in labels bypass the 256-pixel atlas limit and reuse DirectWrite
  layouts with full bar/viewport clipping. Narrow labels retain the atlas fast
  path. Active Work uses two cached font sizes with brush opacity; the smaller tier
  fits bars around 10 pixels high at the default UI size. Height gates readability,
  then a time-based fade reaches full normal text opacity in 180 ms. Unreadably
  thin rows skip labels altogether. No per-frame text raster readback.
- Active Work maps trace ticks through double-precision time coordinates to float
  D2D positions only at drawing. Its labels and ruler use cached natural DirectWrite
  layouts, grayscale antialiasing and no pixel snapping; the overview retains its
  crisp pixel-fitted/atlas path. This reduces integer stepping, without promising
  perfectly uniform glyph coverage on every monitor or DPI.
- Read sections use a darker green; write sections use a brighter green against the
  completed green bar in both themes. They represent aggregate timing fractions, not separate
  timestamped events. Muted greens, slate blues, and subdued cache colors keep
  dense traces quiet. Graph series retain distinct colors; session metric text is
  neutral, with small matching series keys. Errors and scheduler alerts retain
  stronger contrast. The bottom ruler and separators use muted colors.
- Use flat fills, aliased overview geometry, simple separators, and no blur,
  shadow effects, per-process widgets, or per-session windows.
  Only Active Work enables fractional antialiased rectangles and fading opacity.
- Release the current text atlas as well as retired atlases on reset. Device-loss
  recovery invalidates process bitmap references before recreating D2D resources.

A GPU-instanced rectangle backend could be evaluated later if a profiler shows
rectangle submission dominates. It is not necessary to change APIs for this pass.

## Verification

Windows Development target compiled successfully. Local checks used a generated
v37 `.uba` file that both executables read through their normal file readers:
50 helpers plus a coordinator, 58,240 processes, staggered joins, early disconnects,
CPU/memory/network samples, process statistics, and long session summaries.

Indicative measurements on this workstation, 1500 x 1000 window, 2-pixel lanes,
warm caches, synchronous forced redraws, no debugger:

| Check | Process CPU per forced redraw | CPU over 2 s without input |
| --- | ---: | ---: |
| Original executable, completed trace / comparison config | 5.47 ms | 0 ms |
| Visualizer, completed trace / comparison config | 3.26 ms | 0 ms |
| Visualizer, completed trace / compact overview | 3.00 ms | 0 ms |
| Original executable, 4x replay / comparison config | 2.60 ms | 78 ms (replay still advancing) |
| Visualizer, 4x replay / compact overview | 1.56 ms | 78 ms (replay still advancing) |
| Visualizer, GDI fallback / compact overview | 9.90 ms | 0 ms |

These are smoke-test measurements, not a controlled universal speedup claim. The
original executable's build provenance is not established; layouts/culling differ,
and replay samples are not frame-synchronized. D2D wall time was approximately
13.33 ms/forced redraw (presentation pacing), not CPU execution time. Measure real
long builds, zoom/pan, high DPI, device loss, and embedded hosts before deployment.

`Tests/generate_trace.py` creates the fixture; `Tests/Smoke.ps1` opens only its own
test process, captures the actual native window, measures process CPU, and closes
that process. `-Exercise` additionally captures collapse/reopen and report views;
it temporarily moves and restores the mouse pointer. `-Replay` and `-GDI` exercise
the other paths. Screenshots require an interactive Windows desktop.

Example (PowerShell, from checkout root):

```powershell
$v2 = 'Engine/Source/Programs/UnrealBuildAccelerator/Visualizer'
$outDir = 'D:/devel/fn/Engine/Source/Programs/UnrealBuildAccelerator/Saved/Visualizer'
Engine/Binaries/ThirdParty/Python3/3.13/Win64/python.exe "$v2/Tests/generate_trace.py" "$outDir/fleet.uba"
& "$v2/Tests/Smoke.ps1" -Exe 'D:/devel/fn/Engine/Binaries/Win64/UnrealBuildAccelerator/x64/UbaVisualizer.exe' -Trace "$outDir/fleet.uba" -Config "$v2/Tests/overview.toml" -Output "$outDir/overview.png" -Frames 240
```

Windows D2D/GDI rendering, replay, manual collapse/reopen, automatic collapse and
manual override, process pinning, session hover, and scrolling reports were exercised.
The real build trace and the larger-label Details / minimal panel configurations
are additional smoke checks. Live named/TCP sources and actual IDE embedding are
retained but have not been end-to-end tested here. macOS sources/resources were
copied and adapted for the new target; macOS has not been compiled or UI-validated
and does not yet have the full Windows pinning/menu additions. Linux retains the
original platform stub at the time of that earlier audit; the native Linux
implementation and its current limitations are documented in [README-Linux.md](README-Linux.md).

### Readability follow-up

`Tests/labels.toml` and `generate_trace.py --helpers 50 --lanes 8 --tasks-per-lane 8 --io`
exercise 3,328 processes with explicit CreateFile/WriteFiles timing, including large
write fractions. Before/after runs at the same 14-pixel lane height both measured
1.63 ms process CPU per forced redraw over 240 frames, and 0 ms over the subsequent
two-second idle sample. This is a local smoke comparison, not a cross-machine
performance guarantee. Screenshots check the subtle I/O shades and sharper labels;
`Smoke.ps1 -Exercise` captures a plain header/chevron without a tooltip, the info
button with its report, and the pinned/scrolled report separately. High-DPI and
different monitor subpixel layouts still need on-device visual evaluation.

### Summary and layer-access follow-up

Generated fixtures with `--errors 3` and `--alert throttle`, `kill`, `recent-kill`,
and `both` exercise the actual trace-reader scheduler events. `Smoke.ps1 -Replay
-PauseAfterLoad` captures these states; `Tests/narrow.toml` checks a 600-pixel-wide
window. Healthy/error counts, separate simultaneous alerts, and recent-kill wording
were visually checked. These are simulated scheduler events, not a live build
under memory pressure.

The current inline layout is additionally covered by `PanelRegression.cpp` at
450, 600 and 1100 pixels in both Active Work and Overview, including killing,
throttling, both together, recent kills and completed cleanup. It checks stable
header height, top-row placement ahead of the controls, and nonzero error counts.
Native narrow-window captures verify the inline badge without a separate alert
row. No parent-host test is required for this shared header rendering change.

`Smoke.ps1 -CheckLayers` opens the native Layers control and verifies a flat menu
with all 14 expected toggle commands and no nested submenus. The completed healthy
fixture at 14-pixel lane height measured 1.50 ms process CPU per forced redraw over
240 frames, and 0 ms in its two-second idle sample. Existing collapse and report
interaction checks were also rerun. Windows Development builds successfully;
the adapted macOS menu path remains uncompiled here.

### Replay and quieter-layout follow-up

`Tests/ReplayRegression.cpp` links the actual Visualizer controller/reader objects
into a headless executable. It checks continuous rate changes, pause/resume at
accelerated speeds, backward/paused seeks, live-to-paused clock alignment, listener
hold state, EOF, and 2,400 incremental reader updates against a generated fixture.
No sleeps or live services are required. The Windows build must already exist:

```powershell
Engine/Binaries/ThirdParty/Python3/3.13/Win64/python.exe "$v2/Tests/generate_trace.py" "$outDir/replay-regression.uba" --helpers 50 --lanes 8 --tasks-per-lane 8
& "$v2/Tests/ReplayRegression.ps1" -Trace "$outDir/replay-regression.uba" -Compiler '<MSVC toolchain>/bin/Hostx64/x64/cl.exe'
```

The bottom-only ruler, muted labels/series keys, quieter I/O colors, native Layers
menu, collapse/report interactions, and narrow scheduler-alert layout were checked
in native-window captures. The completed dense overview measured 3.52 ms process
CPU per forced redraw and 0 ms CPU over its two-second idle sample; the label-heavy
view measured 1.69 ms per redraw. These are local smoke samples, not performance
guarantees. Automatic listener source switching is guarded in code; a live
multi-build listener session and the user's particular failing trace have not yet
been reproduced end-to-end.

### Process-label alignment and contrast

Process and worker labels use a softer gray-green in dark mode, with brighter
text only for selection. Other UI text and warning/error indicators are unchanged.
Both cached lanes and the adaptive panel center the full label's visible glyph
bounds inside the actual bar rectangle. Atlas slots now include the complete bar
height, eliminating the previous one-pixel mismatch between fill and label origins.
Viewport clipping crops the result without recalculating its vertical position.

D2D measures grid-fitted glyph-run bounds once per cached label layout using the
same ClearType/GDI-classic mode as rendering. Warm atlas blits do no text measuring
or shaping. The GDI fallback uses glyph black-box metrics. No shadows, extra
animation, or per-frame raster readback were added.

`Tests/LabelAlignmentRegression.cpp` renders the actual D2D direct and atlas paths
into a bitmap and compares their pixels. At 96 DPI, 1,620 cases cover regular and
semibold Segoe UI, Consolas and Arial, every bar height from 11 through 64, capitals, descenders,
brackets and filenames. Fully visible labels have top/bottom ink padding within
one physical pixel; horizontally clipped labels keep the full string's placement
to avoid shifting vertically during horizontal zoom/pan. Another 120 cases verify
clipped, warm atlas reuse without remeasurement or movement.

```powershell
& "$v2/Tests/ReplayRegression.ps1" -Trace "$outDir/replay-regression.uba" -Compiler '<MSVC toolchain>/bin/Hostx64/x64/cl.exe' -TestSource LabelAlignmentRegression.cpp -WithWindows
```

Windows Development builds; replay regression, D2D/GDI window captures and the
expanded active-work panel were checked. The 14-pixel label fixture measured
1.37 ms process CPU per forced redraw over 240 frames and 0 ms during its two-second
idle sample (local smoke measurements, not a universal performance guarantee).
The macOS cache signature/slot size was adapted but remains uncompiled here;
other DPI/monitor combinations still require on-device validation.

### Distinct Active Work and zoom-clipping follow-up

`Tests/PanelRegression.cpp` exercises 2,000 simultaneous processes (including equal
start times), unchanged overview layers, intermediate slide/height positions,
departure cleanup, time-based label opacity, reduced motion, opt-out, reset and
embedded startup. Dense rows perform no text layout/drawing. The label raster
test additionally covers six wide/panned labels, 1-4 digit lane gutters at multiple
UI and bar sizes, and actual D2D opacity changes. The replay regression still
passes its 2,400 incremental updates.

```powershell
& "$v2/Tests/ReplayRegression.ps1" -Trace "$outDir/replay-regression.uba" -Compiler '<MSVC toolchain>/bin/Hostx64/x64/cl.exe' -TestSource PanelRegression.cpp
Engine/Binaries/ThirdParty/Python3/3.13/Win64/python.exe "$v2/Tests/generate_trace.py" "$outDir/panel-drain.uba" --helpers 50 --lanes 32 --tasks-per-lane 1
& "$v2/Tests/Smoke.ps1" -Exe 'D:/devel/fn/Engine/Binaries/Win64/UnrealBuildAccelerator/x64/UbaVisualizer.exe' -Trace "$outDir/panel-drain.uba" -Config "$v2/Tests/panel.toml" -Output "$outDir/panel-drain.png" -Replay -ObservePanel
```

The native drain captures show dense bars, expanding labelled rows, completion,
and return to the saved overview. This 50-helper / 1,664-process fixture at 4x
replay measured 7.24 ms process CPU per second over the 11-second observation
(including one native capture per second), and 0 ms over a subsequent two-second
settled sample. A paused panel measured 0.78 ms CPU per forced redraw. The heavier
58,240-process / 4x replay sample measured 61.01 ms CPU per second, including trace
decoding and captures. These are workstation smoke measurements with OS CPU-time
granularity, not frame-synchronized comparisons or a guarantee for live builds.

The supplied v53 trace was also checked: it contains `Hits 0 Misses 0` without a
Cache title. A narrowly scoped caption fallback now supplies **Cache**, without
duplicating recorded headings or relabelling unrelated status rows. The zoomed
lane-number gutter is measured in a UI-sized font, not the enlarged bar font.

Windows Development builds and all regressions pass. Actual IDE embedding and
live named/TCP sources remain to be exercised end-to-end. macOS has static view
switching adaptations but has not been compiled or visually validated here.

### Cache-aware header, structured tooltips, and helper actions

Borderless `-parent` startup selects Active Work even when the saved configuration
selects the overview. Parent HWNDs retain the existing hexadecimal command-line
format. A successful `SetParent` returning no previous parent is no longer treated
as an error. Actual IDE/AWT integration remains for host-side validation.

Both modern headers show Cache only after a recorded lookup/write or nonzero
scheduler hit/miss counter. The initial `Hits 0 Misses 0` is hidden, including its
duplicate status row. Visibility is latched for that trace and reset on a new
trace/backward seek. Scheduler counts remain authoritative; when unavailable,
the header indicates cache activity or write count instead of inventing hit rates.

Process and resource-graph hover reports now use Segoe UI with semibold headings,
padding, subtle borders and sections. Process metrics are read from typed stats
into aligned operation/count/duration/size fields without repeating column-heading
rows. Detours summary, individual operations and lifecycle metrics have separating
space; memory and duration fields have their own labels. The selected process's decoded report and wrapped layout
are cached, and only visible rows are drawn. Long descriptions, breadcrumbs and
logs wrap; pinning/scrolling remains available. Graph reports include the helper
and sample time, neutral values and small series-color keys. Clipboard output
retains the original text format, including legacy session summaries.

Tooltip width now follows the content, with measured numeric columns and no space
reserved for unused bytes fields. Metadata/resource pairs align within their own
groups. Padding is 8 pixels, normal rows use the unchanged font height plus one
pixel, and section/group gaps are compact but retained. Long labels and values
wrap instead of being clipped in narrow windows. Column measurements, numeric
alignment widths and wrapped rows are cached; running duration text updates without
reflowing the report. UI regression covers sizing, wrapping, omitted/used bytes
columns and no text remeasurement on warm paints.

The checked **Active Work view** menu item toggles both ways, just like Ctrl+Tab.
Parented mode defaults to Active Work only at startup; it does not lock the view.
Controller tests cover toggling this default while preserving overview layers;
actual parent-host integration is left for host-side validation.

The quiet **Info** text button and separate external-link icon have independent hit
targets. Clicking the remainder of a header toggles that helper. The link icon
appears only when client info supplies a URL; the header itself never opens it.
The flat Layers menu now includes bulk expand/collapse commands after its toggles.

`Tests/UiRegression.cpp` verifies cache status/event gating, reset/seek behavior,
header/info/link separation, bulk collapse, semantic statistic columns and warm
layout reuse. `generate_trace.py --cache status --links --io` supplies a UI fixture.
Native captures checked the new process/graph cards, link icon, header behavior,
and updated Layers menu. `Smoke.ps1 -Exercise -MeasureTooltip` on the 320-process
fixture measured 2.34 ms process CPU per forced redraw with the report pinned and
0 ms in the subsequent two-second idle sample. This includes the entire underlying
view, not just the tooltip, and is a local smoke measurement rather than a
cross-machine performance guarantee. Windows build and existing panel, label and
replay regressions pass; macOS adaptations remain uncompiled.

### Active Work canvas watermark

Active Work draws a centered, black-weight Segoe UI watermark behind the bars:
**In Progress** while running, **Paused** during paused replay, and **Success** or
**Error** when finished. A recording with known outstanding work says **Incomplete**
rather than Success. Empty scheduling gaps do not signal completion.

**Cancelled** uses the same bold, faint neutral watermark. Existing trace formats
have no dedicated build-cancelled event, so it is inferred from recorded process
cancellation or a terminal Summary record with unfinished work. A known completed
build is not relabelled because an earlier process was cancelled/retried; racing
and memory-kill exits are excluded, and build errors take precedence. Abrupt EOF
or host/connection loss with unresolved work remains **Incomplete**. A deliberately
truncated recording that includes a Summary marker cannot always be distinguished
from cancellation. `Tests/CancellationRegression.cpp` covers these rules and reset/
replay boundaries using actual wire events. Tracking is incremental and the
watermark decision is constant-time, with no additional timer or process scans.

D2D fits the visible glyph height to about one-third of the process canvas, shrinking
only as needed to fit its width. Success/error use faint green/red tints; other
states use a neutral tint. Colors are preblended against the actual canvas color,
so the text is a normal solid draw, not an opacity layer or effect. Font and size
measurements are retained until the canvas size or status changes; there is no new
timer or idle repaint loop. GDI uses its heavy font fallback.

Panel regression covers status selection and warm-font reuse; the D2D regression
checks actual black font weight and ink measurement. Native success, error and
running captures were inspected. The completed success panel measured 0.69 ms
process CPU per forced redraw and 0 ms over its two-second idle sample on this
workstation (smoke measurements, not a universal performance guarantee).

### Helper policies and smoother compact labels

Bulk expand/collapse now affects helpers only, preserving even a manually collapsed
coordinator. `CollapseNewHelpers` is a persisted arrival default rather than an
override of existing helpers. UI regression covers both policies and preserved
Detours group spacing without redundant column headings.

Panel regression checks labels fading to opacity 1 at a fixed 10-pixel height,
no labels below the readability threshold, disabled/settled animation, and
subpixel/invertible time mapping after an hour. The D2D raster regression verifies
distinct quarter-pixel label positions and an exact one-pixel translation, alongside
the existing 810 alignment and 60 clipped-cache cases. All four regression suites
and the Windows Development build pass.

The 50-helper / 1,664-process drain fixture at 4x replay measured 43.51 ms of process
CPU per second (about 4.35% of one CPU core), including captures, with the additional
smooth-motion presentation ticks. The settled panel and overview both measured
0 ms CPU over their two-second idle samples. The overview with a pinned process
report measured 1.43 ms CPU per forced redraw. These are local smoke measurements,
not a guarantee for other traces or hardware. Parent-host testing remains with the
embedding application; macOS adaptations have not been compiled here.

### Brighter dark theme and corrected light theme

Dark mode lifts the canvas/header surfaces, process labels, secondary text and
graph strokes. Read, execution and write sections use successively brighter greens.
Selection colors keep enough contrast for their text rather than
simply increasing every fill's brightness.

Light mode uses an off-white canvas, white tooltips, dark ink, and dedicated light
healthy/warning/error badges. It no longer mixes system scrollbar gray, a separate
D2D gray clear color, dark badges and hard-coded white count text. Both renderers
use the theme's actual canvas color. Graph series keep the same hue meanings in
both themes, with darker strokes against light backgrounds. Font size, geometry,
animation cadence, draw-call count and cached rendering paths are unchanged.

`Tests/PaletteRegression.cpp` checks all twelve normal/selected process-state fills
(minimum nominal text contrast 4.53:1 in dark mode and 7.63:1 in light mode), primary/secondary UI text and inline alerts
(at least 4.5:1), graph strokes (at least 3:1), subtle I/O shades, palette round trips
and invalidation of old-colored process/worker atlases. These are color-pair checks,
not a guarantee of glyph readability on every DPI or monitor.

Native dark/light overview, process/graph reports, Active Work labels and inline
alerts were inspected, including the GDI light-mode fallback. `Tests/labels-light.toml`
and `Tests/panel-light.toml` provide reproducible light-mode captures. On the local
320-process fixture, a pinned report measured 2.34 ms CPU per forced redraw in dark
mode and 2.21 ms in light mode; both subsequent two-second idle samples measured
0 ms. These are smoke measurements, not controlled performance comparisons.

### Light-mode process-label follow-up

Light process bars now use substantially brighter pastel fills with dark gray-green
semibold labels, including the small Active Work font tier. Selected bars retain
dark text and high contrast; I/O stays within nearby green shades. Dark-mode
colors and regular label weight are unchanged. Switching themes refreshes the
font tiers and invalidates cached labels so old weights/colors do not survive.

D2D uses true semibold DirectWrite fonts, and GDI requests the matching weight.
No shadow, outline, extra text pass or per-frame font creation is added. Alignment
tests cover both weights, cache reuse and theme switching; the light palette test
requires at least 7.5:1 nominal contrast for all normal/selected process states.
Native D2D overview/compact-panel and GDI overview captures were inspected. The
320-process D2D view with a pinned report measured 1.82 ms CPU per forced redraw;
the compact panel measured 0.91 ms, with 0 ms in both two-second idle samples.
These are local smoke measurements, not controlled comparisons. All six regression
suites pass. macOS retains the regular-font fallback and has not been validated.

### Structured session-summary migration and graph readability

`UbaSessionSummary.h` defines a rendering-independent summary model: ordered
sections, metrics, intentional gaps and fallback text, with indentation and named
values. Values have a count/bytes/nanoseconds unit, a 64-bit base-unit value and
exact/rounded/less-than accuracy. Identifiers such as `CreateFile`, `WaitOnResponse`
and `MapViewOfFile3` are not split into words in either tooltip type.

The current `SessionSummary` and `CacheSummary` trace events still carry text.
`AppendLegacySummaryLine` translates each received line once, retaining original
spelling, units and precision. Raw/compressed bytes, send-size limits and worker
maxima have distinct named fields. Unknown, ambiguous or overflowing inputs are
kept as text; raw lines remain intact for clipboard copying. This adapter uses
the existing summary printer's decimal byte units. Do not derive exact totals
from its rounded or bounded values.

The tooltip consumes only the model, with measured columns, preserved grouping,
wrapped machine details and cached layout. A future structured trace event can
populate `Session::summaryData` directly (incrementing its revision) without using
the text adapter or changing the tooltip. Moving the data-only schema to shared
code and adding a versioned writer/reader are future work; no helper, protocol or
trace-version changes are included here. Future structured clipboard export also
needs a model-to-text path when raw lines are absent.

Graphs now use more separated yellow CPU, green memory, cyan-blue receive,
violet send and coral/red drive hues, with darker variants for light mode.
**Ctrl+wheel over a graph** adjusts its height in 8-pixel steps; **Layers** offers
24/48/80/128-pixel presets. `GraphHeight` is saved independently of bar/text and
horizontal zoom, clamped to 24-192 pixels. The 24-pixel default remains for dense
fleets; Active Work stays minimal. Graph cache keys include height, while unchanged
frames retain decimated geometry and process-label atlases are not invalidated.

UI regression covers typed/bounded values, direct structured input, preserved
function names, unknown text, scrolling/layout reuse, late summaries and reset,
plus graph geometry, time alignment and process/graph hit targets at six heights.
Palette regression checks separated resource hues and both-theme contrast. All
seven suites pass. `SummaryRegression.cpp` checked the supplied v55 recording:
33 summaries, 2,761 metrics, 192 sections, 292 gaps, no unrecognised rows.

Native dark/light captures of that recording use `Tests/summary-dark.toml` and
`Tests/summary-light.toml`. With a pinned summary, the whole D2D view measured
3.13/3.39 ms CPU per forced redraw respectively and 0 ms over each subsequent
two-second idle sample. These are local smoke measurements, not controlled
performance comparisons. macOS adaptations remain uncompiled; no parent-host
test was attempted.

### Error-count tooltip, source links and helper identity fields

Hover a nonzero **errors** count in Overview or Active Work to see recorded failed
processes and their diagnostic output. Click the count to pin the card, then click
underlined source locations. Wheel scrolls; Esc or a click outside dismisses the
card. Clicking its background or a source link keeps it pinned. Missing diagnostics
are explicitly identified; the build counter counts failed actions, whereas the
trace can also contain failed attempts that were retried. Counts are not silently
forced to match and compiler notes/context are retained. Existing trace-side log
limits still apply.

The trace reader builds a small failure-location index on actual exit and reuse
events, excluding cancellation and memory-kill cleanup. Locations account for
reconnected helper IDs. Rendering does not scan all processes; report parsing,
source-path detection, wrapping and hit widths are cached. Replay/reset clears
the index and report. MSVC `file.cpp(line,column):` and Clang `file.cpp:line:column:`
locations are supported, including quoted paths, spaces and relative paths.
Only source/document extensions are linkable: URI schemes, executable/script
associations, alternate data streams, UNC/device paths and malformed locations
remain plain text. File opening occurs only on an explicit pinned-link click.

Standalone Windows opens an existing file using its Windows association. Relative
paths are tried in the current working directory and recording directory; no
recursive search or guessed remote-root remapping is performed. The default file
association may not support jumping to a line. Failed opens report inline feedback.

Embedded mode first offers the path, one-based line and column to the parent, then
the root host if different, using the versioned `WM_COPYDATA` contract documented
in `Private/Windows/UbaVisualizerHost.h`. Each request has a 200 ms timeout. The host
must implement that contract and return 1 when accepted; absent support, refusal
or timeout falls back to the Windows association. Parent-side integration and
end-to-end parent testing are not included. The payload is data, never a command.

Helper descriptions now pass through `ParseSessionInfo` into labelled CPU, Processor,
Architecture, Memory, Cache, Zone, AWS instance, Capacity, Platform, Sentry and
Transport fields when recognised. Unknown fragments remain Details rather than being
dropped. Values wrap within their own columns; no trace-format change is needed.

The CPU entry names the processor in brackets when the producer knows it
(`CPU[AMD Ryzen 9 7950X]:16 @ 4.5GHz`, or the arm core design where only the MIDR is
readable), which becomes the Processor field; the architecture arrives separately as
`Arch:`. A clock the producer could not read is reported as `@ ?GHz`, and one derived
from the processor identity rather than measured is tilde-marked as `@ ~2.5GHz`.

`ErrorRegression.cpp` covers path formats and safety, failed/reused/reconnected
processes, both header layouts at multiple widths, pinned dispatch, missing files,
scroll clipping, cache reuse, replay/reset, helper fields and the bracketed processor
form, including a brand string carrying spaces and its own clock, an entry with no
bracket at all, and an unterminated one. All eight regression suites pass.
`generate_trace.py --errors 3 --diagnostics` supplies a synthetic trace
for `Smoke.ps1 -CheckErrors` (use `-ErrorHoverX 130` for the compact panel fixture).
Native dark/light hover/pin and failed-open feedback were inspected, along with
the real recording's reformatted helper metadata. The completed dark overview
with a pinned error report measured 1.30 ms CPU per forced redraw and 0 ms over its
two-second idle sample; the compact light panel measured 0.78 ms and 0 ms. These
are local smoke measurements, not controlled performance comparisons. macOS
source-link/pinning adaptations have not been compiled or visually validated.

### First-error popup and wider diagnostic layout

Options > **Automatically show first error** is enabled by default, including for
existing configurations without `AutoShowFirstError`. The first nonzero scheduler
error count automatically pins the error card in Overview or Active Work. This
also applies when opening an already-failed recording. Esc/outside-click dismisses
it; subsequent updates, additional errors and backward seeks do not reopen it.
A new build/source load or explicit replay restart rearms it. Disabling the option
leaves manual hover/pin available; enabling it after a build's first error has
already been observed takes effect on the next build. The preference uses the
normal settings save mechanism. There is no new timer, process scan or file-open
action associated with automatic display.

Errors size to their content up to the available viewport width, with no fixed
narrow-card limit. They use slightly more line/section spacing and cached
word/directory-boundary wrapping. Parenthesized absolute paths appended to messages
such as UbaObjTool's diagnostics get a separate path row. Full text is retained;
recognized source/document/build-artifact paths are interactive. Other process,
session and graph tooltip sizing remains compact.

Validated with `Documents/Trace (19).uba`: all three recorded errors, automatic
pinning, dismissal, replay/seek/reload behavior and disabled preference. All eight
regression suites pass; diagnostic layout tests also verify intact text, compact
statistics sizing, narrow viewport bounds and zero repeated text measurements on
warm redraw. Native dark and light screenshots use `Tests/errors-wide-dark.toml`
and `Tests/errors-wide-light.toml`, which deliberately omit the new preference.
The complete views with the error card pinned measured 4.43/3.13 ms CPU per forced
redraw respectively and 0 ms over their two-second idle samples (different window
sizes; local smoke measurements, not controlled performance comparisons). No
parent-host test was attempted; macOS changes remain uncompiled on this machine.

### Error text selection and path actions

In the pinned error report, drag to select text, Ctrl+C to copy, Ctrl+A to select
all, or Shift-click to extend the selection. The context menu offers Copy selected
text, Copy all errors and Select all. Right-click a path for Open path / Copy path.
Copying uses the logical report text, so visual wrapping does not insert newlines
into a filename. Copy path strips enclosing parentheses/quotes and excludes the
compiler line/column suffix. Scrolling retains the selection; data replacement or
font/viewport reflow clears it so offsets cannot refer to stale text.

Standalone paths and UbaObjTool's parenthesized filenames are recognized in
addition to compiler locations. Build artifacts such as `.obj`, `.lib` and `.pdb`
are supported. Recognition, hovering and copying never probe the disk. Links
underline only on hover, and a drag selects rather than opens them. A plain click
opens on mouse-up, offering the original path to the parent first, then trying a
local Windows association as before. A missing file remains clickable/copyable;
failure is reported inline. Executable/script/URI/device/UNC targets remain
excluded from association launching; this is not a shell-command facility.

Selection hit testing uses proportional-font prefix measurements, computed lazily
and cached. Warm selection highlights do not repeat text measurements, no timer
is added, and only visible runs need hit rectangles. GDI creates its measurement
DC lazily (geometry-only hit tests do not need one). macOS has matching drag,
Cmd+C/Cmd+A and context-menu bindings, but is not compiled/tested on Windows.

All eight regression suites pass, including forward/reverse selections, exact
copy text across wrapped lines, missing object-path dispatch, click-versus-drag,
hover-only underlines, cached highlight metrics and GDI caret measurement. Native
dark/light/GDI checks on `Documents/Trace (19).uba` use
`Smoke.ps1 -CheckErrorEditing` with the `errors-wide-*` configs. They verify drag
highlighting and the missing-path context menu without opening a file or modifying
the user's clipboard. D2D's final dark check measured 3.13 ms CPU per forced redraw
and 0 ms over two idle seconds; these are local smoke samples, not controlled
benchmarks. The original Visualizer and the trace protocol are unchanged.

### Selection/copy in every pinned details card

The same drag-selection, Ctrl+C, Ctrl+A, Shift-click and right-click copy commands
now apply to process/task/cache details, session/helper summaries, resource graphs,
the active-process graph and work records, as well as errors. Graphs and work
records use persistent cached reports rather than temporary or legacy log-rendered
cards. Their data remains available for selection after painting and, for work,
when the selected lane scrolls out of view. Compact tooltip sizing is unchanged.

Copy all details exports labels and values with tab-separated columns, retaining
empty count/time positions, indentation, section gaps and original explicit
newlines. Soft wraps never add clipboard newlines. Hit testing distinguishes the
columns and uses the actual origin of right-aligned numbers. Running durations
continue to update; subsequent selection offsets are adjusted when their text
length changes. Other process/session/work/error data updates wait while text is
selected, then catch up when selection is cleared, so live data cannot erase a
selection before it is copied. A different target, trace reset or layout reflow
still clears the selection.

Work hints have an in-memory revision counter for coalesced updates (no trace
format change). Graph/work report layouts and selection prefix measurements are
reused; visible text-run hit targets are rebuilt alongside the existing draw calls.
No new timer or background scan is used. macOS has matching bindings but remains
uncompiled on this Windows machine; parent-host testing was not attempted.

All nine regression suites pass. `TooltipSelectionRegression.cpp` covers every
report type, label/value/count/time/bytes selection, multiline offsets, TSV copy,
scrolling, live-duration remapping, held updates, graph lifetime/cache reuse and
actual coalesced WorkHint events. `Smoke.ps1 -CheckDetailEditing` verifies a pinned
card's selection highlight and copy menu without modifying the user's clipboard.
With the summary fixtures, pin targets are session `(42,51)`, graph `(200,72)` and
process `(400,117)`, supplied through `-PinTooltipX/-PinTooltipY`. Native process,
session and graph checks passed, including light mode and GDI fallback. The D2D
session sample measured 2.87 ms CPU per forced redraw (dark), 2.34 ms (light), and
0 ms over each subsequent two-second idle sample; these are local smoke results,
not controlled benchmarks.

### Clipboard shortcut input isolation

The Windows `WM_CHAR` handler now always returns instead of falling through to
`WM_VSCROLL`. `TranslateMessage` emits character 3 for Ctrl+C, which was being
misinterpreted as `SB_PAGEDOWN` after copying selected tooltip text. Ctrl+A's
character 1 could likewise enter scrolling. These shortcut characters now do no
filtering, layout or redraw work, and handled Ctrl+C/Ctrl+A key events are consumed.
Normal printable-character filtering remains available.

`KeyboardRegression.cpp` first reproduced the viewport movement against the old
handler. It now verifies the actual Win32 key-plus-character sequences, repeated
copy, exact copied text, unchanged zoom/scroll/selection, both view modes, and
normal filtering. The test replaces the clipboard sink and only changes its own
thread's keyboard state; it creates no parent/window, sends no global input and
does not modify the user's clipboard. Keyboard, tooltip-selection and error
regressions pass with the rebuilt executable.

### Pinned tooltip feedback

Pinning any details card immediately changes its neutral outline to the
theme-aware blue cursor accent and adds a semibold `Pinned` label in the existing
footer. The label remains visible during source-opening feedback; shortcut hints
adapt to the remaining width. Hover cards retain their quieter outline. This uses
the shared renderer, cached pens and existing layout, with no animation timer,
additional row or per-frame text measurements.

Tooltip selection, palette, keyboard and error regressions cover both theme
outlines, pin/unpin feedback, action-status persistence, unchanged report layout
and copy content. Native dark/light session-card checks verify pinning, selection
and the copy menu; both two-second idle samples reported 0 ms CPU. These are local
smoke checks, not controlled performance benchmarks.

### Help and cross-platform navigation

`Help` follows `Options` in both modern headers, including before a trace has
loaded. F1 and the context menu also open it. It is a pinned, selectable details
card using the same renderer, outline, footer, scrolling and copy actions as
process/session/error details. It includes the actual UBA version/build string,
trace-format compatibility, navigation, layers, helper collapse, inspection,
search/filtering, replay, and a command-line reference with an example near the
bottom. Help does not pause the build. Esc or an outside click dismisses it.
Its prose layout is width-capped and word-wrapped, cached until font/viewport
changes; opening Help adds no timer.

Wheel navigation now goes through shared C++ handling on Windows and macOS:

- Ctrl + scroll titles/summary/timeline changes UI text size.
- Ctrl + scroll a graph changes graph height; its time alignment stays intact.
- Ctrl + scroll process lanes changes their height without changing the time axis.
- Ctrl + scroll Active Work changes maximum active-row height.
- Shift + scroll zooms time at the pointer. macOS also supports Cmd + scroll.
- Normal scroll pans; fractional trackpad input accumulates rather than vanishing.
- Pinned cards consume all wheel modifiers and typing; copy cannot move the view.

Manual horizontal zoom disables auto-fit. Re-enabling automatic horizontal
scaling in Options restores it. Nonzero error counts retain priority when the
extra Help action competes with an inline scheduler alert in a narrow panel.

The Cocoa path has matching Help/F1, Ctrl+Tab, Ctrl+L, Cmd+C/Cmd+A, Shift-click
selection, pinch-to-resize, empty-canvas/middle-button panning, timeline seek,
replay controls and filtering. Key focus and key equivalents are routed to the
details card. Replay holds off live-source switching. Tooltip wrapping preserves
UTF-8 boundaries (UTF-16 on Windows); Cocoa clips text to absolute rectangles
without inserting ellipses that would disagree with selection offsets. Native
Helvetica Neue fonts avoid depending on Segoe UI. Float geometry and text opacity
are implemented for Active Work, with a separate animation timer only while
motion is needed (30 Hz for more than 256 rows, otherwise 60 Hz). Mac bitmap-cache
ownership and temporary text-color cleanup were also corrected.

macOS launch syntax is documented separately: its current launcher accepts a
positional trace path or no arguments to listen on `Default`; it does not support
the Windows command-line switches. The help explicitly says so. No parent-host
integration was exercised.

All eleven Windows regression suites pass, including `HelpNavigationRegression`
(shared input logic, both platforms' help content, version/CLI text, Unicode
boundaries, pin/copy/cache/dismiss, section zoom and pan bounds). Native dark/light
D2D and narrow GDI Help checks cover opening via the actual header, modifier-wheel
scrolling, dismissal, F1 reopening and the Layers menu. The dark D2D Help sample
measured 2.73 ms CPU per forced redraw and 0 ms over two idle seconds; the light
sample measured 3.13 ms and 15.63 ms respectively. These are smoke samples, not
controlled benchmarks.

macOS source changes have **not been compiled or run on this Windows host**.
Before shipping on Mac, build with the Apple SDK and check Retina/non-Retina
text/selection alignment, mouse and trackpad gesture direction, Ctrl-scroll and
pinch, both themes, all copy menus and path actions, replay while listening,
Active Work fade/slide behavior and CPU usage while active/settled/minimized.

### Spaced, aligned tooltip columns

Detail cards now leave at least 18 px after labels and 16 px between numeric
columns, scaling those gaps with the tooltip font. Counts, times and byte/memory
values share right-aligned columns across resource, Detours, lifecycle, Session,
Storage and Kernel sections. Byte-only counters use the bytes column instead of
a separate label/value layout. Compound section values start at the shared
detail rail; the initial identity fields remain compact and prose Help keeps its
own layout. Resource/lifecycle labels retain their muted color and intentional
vertical gaps are unchanged. Empty numeric columns still consume no space, and
long labels wrap when the viewport is narrow.

The layout remains cached; warm redraws do not remeasure text. The shared renderer
and typed report construction apply on Windows and macOS. `TooltipColumnsRegression`
checks cross-section alignment, minimum gaps, content-sized width, narrow wrapping,
semantic clipboard columns and selection/cache stability. UI, selection, Help,
error, keyboard and summary regressions also pass. Native dark/light process-card
and dark session-card checks confirm pinned selection and copy menus. No timer
or extra per-frame text measurement was added. Native macOS validation is still pending.

### Separated error cards

Error headings no longer include numbering. Each failed process has a padded
block with the same muted red background (pale pink in light mode), separated
from its neighbors by a neutral gutter. The title and pinned footer stay neutral.
Color indicates severity rather than row order, leaving room for yellow warning
entries later. Text, metadata and path links retain at least 4.5:1 contrast on the
red background. Exit codes in the error card use signed 32-bit decimal values, so
`4294967295` displays as `-1`; stored trace values are unchanged.

Session headers show `1 error` or `N errors` in the error color immediately after
their completed-process count. The count uses the same filtered failure criteria as
the error report, so cancellations, killed/racing work and idle records are not
misidentified as errors. It remains visible for collapsed and disconnected helpers.
The reader updates a derived per-session counter while parsing failure events, so
header painting does not scan process lanes or the global failure list.

Block bounds are cached with the report layout. Painting adds one solid rectangle
per visible error, clipped to the scrollable body, without additional timers or
text measurement. Logical clipboard text and source-link hit regions still come
from the original rows. Error and palette regressions cover block padding,
consistent coloring through scrolling, signed-code boundaries, copy/link behavior and
theme contrast. Native Windows checks use `Trace (19).uba` in both themes;
the shared renderer is used on Mac but native Mac validation remains pending.

### Inline trace tabs and pins

Multiple build traces share the primary header row, immediately before
View, the three-dot menu and ?. There is no additional tab row or reduction in process
canvas height. Tabs shrink and ellipsize before a +N chooser lists every trace;
the number counts hidden tabs, and the list marks the current trace and pins. Optional
header metrics yield to the trace controls. With just one trace, only its pin
is shown. Each tab has an independent pin target and an active underline. New traces
are inserted at the front without reordering existing tabs. The chooser uses the
visualizer context menu and follows the same order from top to bottom.

Pinning retains the raw trace mapping, including subsequent events while another
build is selected. Pinned traces survive the producer ending and remain available
until unpinned or the visualizer exits. Pinning the selected trace also keeps it
focused when new builds arrive. Pinned details, explicit replay and open menus
defer automatic switching; polling existing traces does not
undo a manual selection. Unpinned, finished background traces are removed. Pins are not
persisted across visualizer restarts; Save trace remains the permanent export.
An error card holds an unpinned trace only while the visualizer has focus. When
unfocused, new traces replace the old error card; a pinned trace still keeps focus.
Replay and seek reuse retained data instead of requiring the original producer.
Unpinning a completed selected trace immediately removes its tab and opens the
newest running trace, including when replaying or viewing a saved file. If no
running trace can be opened, the completed view remains available.

Inactive pins do not parse events, hold GPU caches or run a new update timer.
Trace discovery remains on the existing listener cadence; tab state and selection
are updated on the UI thread. Tab hit regions use indices, not per-frame string
copies. Ellipsized labels are measured only when tab width or font changes. Shared layout/retention logic is
used on Windows and Mac; Mac listener notifications are asynchronous and coalesced
to avoid blocking the UI thread when it joins the listener.

`TraceTabsRegression` exercises real private-channel producers, late events,
producer exit, single/multiple trace controls, inactive pinning, unpin/release,
live/file replay, failed attachment and narrow overflow. `--preview` provides
four short-lived writers on `VisualizerTabsPreview` for `Smoke.ps1 -Listen` checks.
Windows dark/light screenshots were checked; native Mac testing remains pending.

### Compact menus and embedded diagnostic links

The header uses View, a three-dot menu, and ? at the far right. View's width is
measured once per font change. View exposes modes, common layers, graph-height
presets and helper-collapse controls directly, separated by rules. Only infrequent
display switches use the single Advanced display submenu; Active Work exposes
only its applicable controls. The three-dot menu is flat: trace/playback,
appearance and preferences all take one click. Context menus contain only actions
for the hovered item (graph presets, process text/copy, or helper controls), not
nested copies of the header menus. Both frontends use the same command model.
Pinned trace icons are solid; unpinned outlines are quieter. Hovering a trace tab
shows its full name; pins show a compact action hint. Other header buttons have no
hover tooltip. Menus suppress transient cards while keeping pinned details available.

Error messages recognize embedded absolute source and artifact paths, including
whyinclude's file=, compile-primary= and recursive JSON report paths. Multiple paths
in a line become individual links, without checking whether they exist locally.
Existing safe-extension/URI checks, hover underlines, open and copy actions apply.
Path detection runs when the report is built, not on every redraw.
