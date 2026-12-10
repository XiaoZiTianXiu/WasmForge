# Native Linux UbaVisualizer

## Build

Use the existing UBT target from Windows:

```bat
Engine\Build\BatchFiles\RunUBT.bat UbaVisualizer linux development
```

Output: `Engine/Binaries/Linux/UnrealBuildAccelerator/UbaVisualizer`.
Windows builds still use the existing Win32/D2D implementation.

Only the normal Unreal Linux cross-toolchain and engine dependencies are required
on the build machine. **No WSL, Linux desktop development packages, pkg-config,
wayland-scanner, generated protocol files, or staged system `.so` files are needed
by UBT.** This also applies to farm builds and module-rule instantiation.

The module uses the engine's existing FreeType headers through an include-only
module reference, without linking its library. `UbaVisualizerLinuxApi` declares
the narrow desktop ABI and resolves entry points with `dlopen`/`dlsym` at runtime.
`UbaVisualizerWaylandProtocols` contains UBA-owned bindings for the explicitly
negotiated protocol versions; libwayland still implements transport and dispatch.
There is no source download, FetchContent, SDL, Qt, Skia, GLFW, or newly bundled
graphics implementation. Windows retains its existing build dependency graph.

The obsolete `PrepareLinuxSdk.sh`, `UBA_VISUALIZER_WSL_DISTRO` setting, and staged
`Intermediate/Build/UbaVisualizerLinuxSdk` inputs are no longer used. The linker
does not need `--allow-shlib-undefined` or link-time desktop libraries.

The machine **running** the Linux binary needs EGL/OpenGL and FreeType, plus the
libraries of the window system it uses: Wayland client (1.20+) and xkbcommon for
the Wayland host, or Xlib for the X11 host. It also needs a font (DejaVu Sans or
Liberation Sans, or `-font=/path/font.ttf`). Only the selected host's libraries
are opened, so an X11-only machine is never asked for Wayland packages, or the
reverse. These are loaded using the normal system SONAMEs, not redistributed
beside UBA. Missing libraries/entry points produce a startup diagnostic naming
the requirement. Using system packages does not remove their license terms.

```sh
UbaVisualizer -check-runtime
UbaVisualizer -x11 -check-runtime
```

This checks libraries and entry points without connecting to a display, for the
window system that would actually be used. `--help` does not load any desktop
libraries. The initial cross-build configuration is
Linux x64; a native Linux UBT build likewise only needs its normal Unreal SDK.

## Run in Linux, X11 or WSLg

```sh
/path/to/Engine/Binaries/Linux/UnrealBuildAccelerator/UbaVisualizer -file=/path/to/build.uba
/path/to/Engine/Binaries/Linux/UnrealBuildAccelerator/UbaVisualizer -listen
/path/to/Engine/Binaries/Linux/UnrealBuildAccelerator/UbaVisualizer -named=trace-name
/path/to/Engine/Binaries/Linux/UnrealBuildAccelerator/UbaVisualizer -file=/path/to/build.uba -replay=2
```

The window is a native Wayland or X11 client; it does not use Wine or Win32.
The window system is chosen from the environment: `WAYLAND_DISPLAY` selects the
Wayland host, otherwise `DISPLAY` selects the X11 host. `-wayland` or `-x11`
forces one, which is also how you get an X11 window inside a session that runs
both. For Wayland, `WAYLAND_DISPLAY` and `XDG_RUNTIME_DIR` must identify the
current session; WSLg normally supplies them. The X11 host needs no nested
compositor, so remote desktops such as NICE DCV, VNC, Xvfb and plain
`ssh -X`/`ssh -Y` forwarding work as-is. A launch prints the selected window
system and the actual GL renderer:
`llvmpipe` means software rendering, not hardware acceleration. Installing a
recent distro alone does not guarantee working GPU drivers or WSLg acceleration.

On this workstation Mesa initially selected llvmpipe. Hardware rendering and the
same regression suite passed on the RTX 5080 with this **per-process** WSLg
override (no Windows code is involved in the application):

```sh
GALLIUM_DRIVER=d3d12 MESA_LOADER_DRIVER_OVERRIDE=d3d12 \
    /path/to/UbaVisualizer -file=/path/to/build.uba
```

Do not apply that override on an ordinary Linux desktop; its native Mesa/vendor
driver should be selected normally. No global driver settings are changed by UBA.

Settings default to `$XDG_CONFIG_HOME/UbaVisualizer/settings.toml`, or
`$HOME/.config/UbaVisualizer/settings.toml`. `-config=` overrides the location.
`--help` lists the command-line options.

Settings menu actions are active, including **Wheel zooms horizontally**, theme,
display layers, text sizes, and **Save settings now**. With **Remember window and
settings** enabled, edits are saved after a short idle period and pending changes
are flushed on normal close. Disabling remembering saves that preference itself;
subsequent edits stay in the current window only until explicitly saved. Manual
save works even with remembering disabled.

**Fit timeline automatically** takes precedence over the saved horizontal scale
when a trace opens. Turn it off explicitly to restore your manual scale after a
restart. Wheel/menu zoom temporarily suspends fitting for the current view, but
does not change that remembered auto-fit preference.

The normal window size is restored before creating the Wayland/EGL or X11/EGL
window, in logical units rather than display pixels. Window position remains
controlled by the compositor or window manager. On X11 the UI scale comes from
the `Xft.dpi` X resource, since X11 has no fractional-scale protocol.
Smoke/self-test modes suppress normal settings writes so
they cannot rewrite the user's profile or source-tree fixture configurations.

## Live shared-memory builds

No recorded `.uba` file is required. Launch with no arguments or use:

```sh
UbaVisualizer -listen
UbaVisualizer -listen=MyChannel
```

The listener stays active when a build finishes or the channel becomes empty.
It refreshes discovery and active process data every 100 ms, shows concurrent
traces in the trace controls, and follows new builds automatically. Pinning a
trace intentionally prevents a new build from stealing the view; unpinning
resumes following the pending build. You can also select another active trace.

Discovery uses the existing UBA trace channel (`/tmp/UbaTrace_<channel>`, or
`$UBA_TRACE_CHANNEL_DIR/UbaTrace_<channel>` when that variable is set). It
deliberately ignores `TMPDIR`, which soong, UBA's detoured child processes and
desktop launchers each set differently; a visualizer opened from the dock and
a build started from a shell must meet at the same file. A listed trace whose
format version this visualizer cannot read (a newer UbaHost/UbaCli than the
visualizer binary) is reported once on the console and on the empty screen,
its tab dot turns red, and auto-switching skips it instead of retrying it and
leaving the other traces unattached. The trace data itself is read directly from the producer's
shared-memory mapping, acquired through UBA's fd-transfer socket. Reader and
producer must have access to the same Linux environment/channel directory.
The reader uses the actual mapping capacity, retries initializing traces, ignores
disappeared mappings without asserting, and finalizes active processes when the
producer exits unexpectedly.

Under WSL this follows **Linux/WSL builds**. Native Windows mapping objects are
in a different OS namespace and are not exposed by `-listen` inside WSL.

`UbaVisualizer -live-test` verifies this with independent producer processes and
real mappings: delayed initial records, 256 MiB capacity, additions/exits during a
build, overlapping builds, selecting/pinning/unpinning, completion, a new build
after an empty channel, stale mappings, and abrupt producer death. It runs through
the normal listener/event loop, exits on completion, and uses an isolated channel.

## Implemented

- Existing trace parsing, overview/graphs, filtering, active-work view and reports.
- Recorded files, file replay, named traces and live channel discovery.
- OpenGL 3.3 core rendering through EGL, batched rectangles/graph geometry and
  a bounded 16 MiB GPU glyph atlas; nested clipping and opacity.
- Wayland and X11 hosts over the same EGL/OpenGL renderer and the same view code.
  Only window creation, input translation, the clipboard and the event loop
  differ; both use `dlopen`/`dlsym`, with no window-system link dependency.
- Fractional output scaling when the compositor exposes fractional-scale and
  viewporter, or from `Xft.dpi` on X11. Logical UI coordinates stay independent
  of framebuffer pixels.
- Pointer hover, double-click-to-pin, context menus, wheel scrolling/zoom, left/middle-button
  pan, keyboard filtering, UTF-8 backspace, key repeat, F1 and Escape. X11 wheel
  buttons 4-7 become the same detents as Wayland axis frames, and the X server's
  own auto-repeat replaces the Wayland repeat timer.
- Report text copy via the Wayland clipboard with nonblocking pipe writes, or via
  X11 CLIPBOARD selection ownership answering `TARGETS`, `TIMESTAMP`,
  `UTF8_STRING`, `STRING`, `TEXT` and the `text/plain` types, and refusing
  anything else. A selection larger than the X server's
  request limit is refused with a warning rather than truncated.
- Client-drawn title bar with move, resize, maximize and close controls, using
  xdg-shell on Wayland and `_NET_WM_MOVERESIZE`/`_NET_WM_STATE` with
  `_MOTIF_WM_HINTS` on X11. Because the window manager draws no frame, the
  outer 8 logical pixels of the window are the resize handles, with 20 pixel
  corner zones on all four corners (the top corners take precedence over the
  title bar). The pointer changes to the matching edge or corner resize cursor
  over a handle and returns to the arrow inside; handles are disabled while
  maximized.
- Client-drawn vertical scrollbar beside the right edge when the content is
  taller than the window (hidden in the active-work view, like the native
  Windows bar). It spans only the scrolling region between the fixed summary
  and the timeline, and is inset from the edge so the strip outside it and the
  two right-hand corners remain resize handles. Track clicks page, the thumb
  drags. It overlays the content instead of reserving client width.
- The X11 window publishes the Windows build's icon (`Resources/Windows/
  UbaVisualizer.ico`, embedded as `UbaVisualizerIcon.h`) through
  `_NET_WM_ICON`, so GNOME Shell and other window managers show it in the
  dash, task switcher and title bar instead of a generic executable icon.
  Wayland has no window-icon request in the negotiated xdg-shell version; a
  compositor there needs a `.desktop` file matching the
  `com.epicgames.UbaVisualizer` app id.
- Event-driven rendering with compositor frame callbacks, or the EGL swap
  interval on X11; no continuous repaint loop for an idle, completed trace. A
  redraw requested while painting (incremental card layout, resize buffer
  reacquire) is kept for the next iteration rather than waiting for input, and
  smoke-frame runs never block in the event wait between frames.

## Current limitations

This is an initial native implementation, not full Windows feature parity.

- No native file chooser, URI drag/drop, clipboard paste, IME integration,
  TCP `-host` connection UI, or source-editor launching yet. Use `-file` to open a
  recording. Unsupported platform menu actions produce an explicit warning.
- The X11 host uses `XLookupString`, not an input method, so keyboard text is
  Latin-1 widened to UTF-8; the Wayland host uses full xkbcommon translation.
  Clipboard transfers are single-request, without `INCR` for very large copies.
  X11 decoration suppression relies on `_MOTIF_WM_HINTS`; a window manager that
  ignores it will draw its own title bar above the client-drawn one.
- Text uses FreeType grayscale glyphs and UTF-8 decoding, but not complex-script
  shaping or automatic font fallback. The selected system font controls coverage.
- The existing cached-label callback is implemented using cached glyph textures,
  not a full per-process bitmap atlas. Linux performance should be profiled on
  representative traces before extending the caching policy.
- Desktop integration and output-scale behavior need testing on native GNOME/KDE,
  not just WSLg and DCV/X11.

## Regression checks

The Linux input path recognizes double-clicks on the same target; single clicks
remain available for dragging. Details disclosure and text selection take
precedence over the pinned-card hit region. Wayland wheel frames are normalized
to the shared zoom handler's detent units, without counting `axis` and
`axis_discrete` twice; touchpad deltas accumulate across frames. X11 keysyms are
numerically the xkbcommon ones, so both hosts feed one key table.

Menu shortcut labels occupy a separate right-aligned column instead of rendering
tab characters as glyphs. Session names reserve room for the link button, whose
idle/hover treatment matches Info. The timeline hover readout follows the ruler
font size and reuses its font on ordinary repaints.

After the UBT build, run in a Linux, X11 or WSLg session:

```sh
bash Engine/Source/Programs/UnrealBuildAccelerator/Visualizer/Tests/LinuxSmoke.sh
```

The script checks runtime loading and asserts that desktop libraries are not ELF
link dependencies, then exercises real live shared-memory producers and generates
fixture traces, checks argument/display/file failures for each forced window
system, runs in-process rendering/input regressions, and captures overview,
labels, errors and replay frames as PPM files under
`Codex/visualizer-linux-tests`. The rendering tests use whichever window system
the session provides, and the printed runtime line names it. `-self-test`
includes pixel checks for clip-stack restoration and cached-label coordinates,
the resize-frame hit test (edges, corners, title bar and maximized state),
the vertical scrollbar (visibility, thumb drag, track paging, corner precedence),
the `_NET_WM_ICON` property on X11,
font metrics, tabs, malformed UTF-8, UTF-8 backspace, help dismissal, and a 150%
render scale when viewporter is available or on X11. On X11 it also asks the X
server for its own CLIPBOARD selection and checks ownership, the advertised
`TARGETS`, the `TIMESTAMP` answer, byte-exact UTF-8 transfer, and refusal of an
unsupported target.
With a trace fixture it also drives the real
Linux pointer/wheel handlers to test double-click pinning, drag cancellation,
pinned Details, Ctrl-wheel/touchpad zoom, link/Info highlight equivalence and
timeline font updates, and captures the reported UI cases. These tests do not replace physical input,
clipboard interoperability or native desktop testing.

`Tests/LinuxRuntimeFailures.sh` additionally checks startup diagnostics and
partial-load cleanup with a test-only `dlopen` fault injector, for a hidden
Wayland, Xlib and FreeType library in turn. It needs a C compiler on the runtime
test machine, is not part of UBT, and changes no system libraries or settings.
`--help` remains usable with a missing desktop runtime.

The X11 host was additionally checked by hand against real X clients on a DCV
session: `xclip` in a separate process read the copied UTF-8 report text and the
advertised targets, and synthetic device input (XTest) through the window manager
confirmed that the client-drawn title bar maximizes, restores to the previous
size, drag-moves the window without resizing it, corner-resizes it, and closes
the process cleanly with no X protocol errors.

`Tests/LinuxSettingsPersistence.sh` (also run by the smoke suite) clicks the actual
settings menu, verifies wheel behavior without modifiers, and starts fresh
processes to check XDG-profile loading, idle/close saving, restored window size,
remembering disabled, and explicit saving. It uses a newly created isolated
profile and checks that read-only verification runs do not modify it.

## Windows isolation

All new host/renderer/protocol sources are under `Private/Linux`. The include-only
FreeType reference and dynamic-loader dependency are Linux-only. No Windows rendering,
caching, input implementation or hot-path dispatch was changed.

The shared fixes are limited to explicit casts preserving existing conversions
for Clang, a string-size type correction, and guarding an obsolete Linux-only
`stropts.h` include; the live follow-up adds Linux-only safe mapping attachment
and fixes the POSIX `SetEndOfFile` success return used by trace channel updates.
Windows build success and unchanged D2D/Win32 source hashes
are checked separately; no Windows frame-time benchmark is implied by the Linux
smoke tests.
