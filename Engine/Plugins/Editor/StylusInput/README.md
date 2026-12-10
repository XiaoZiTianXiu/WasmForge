---
name: StylusInput
purpose: 'Editor-only stylus and tablet input — pressure, tilt, twist, rotation and barrel buttons — delivered per-`SWindow` from platform digitizer APIs.'
status: beta
---

## Purpose

The plugin has two public surfaces in the `StylusInput` module: `StylusInput.h` for tools that consume stylus packets, and `StylusInputInterface.h` for modules that implement a platform backend — a supported extension point for licensee code, not only for the in-tree backends. The types both are built on (`StylusInputInstance.h`, `StylusInputPacket.h`, `StylusInputTabletContext.h`) live in `StylusInputTypes`, a `Core`-only `UncookedOnly` module that also exposes a third surface, the `IStylusInput` modular feature (`IStylusInput.h`), for code that cannot depend on `StylusInput` itself; how consumers choose between the three ways of depending on the plugin is described under Dependencies. The other four modules are backends (`StylusInputWintab`, `StylusInputRealTimeStylus`, `StylusInputMac`) and a diagnostic tool (`StylusInputDebugWidget`); none of them expose public headers.

## Status

Stylus interface backends are available for Windows and Mac, but not yet for Linux. The functionality is currently inconsistent between the different backends. NSEvent has no equivalent of a driver-level tablet context, so the Mac backend synthesizes them by enumerating IOKit devices and sorting events by device ID; context semantics there are not interchangeable with the Windows backends'.

Both Windows backends are supported and neither is being retired, so the hard-coded interface selection is a gap rather than a transitional state: `RegisterInterface` promotes `RealTimeStylus` to the front of the list on Windows. This should eventually be a user-visible editor setting for the preferred interface.

## Usage Notes

- The packet stream is additive. Nothing in this plugin intercepts or suppresses Slate pointer input, so the same physical stroke also arrives as ordinary mouse events. Take position from the Slate event and use packets only for the properties Slate does not carry.
- An instance is bound to the `SWindow` it was created for. A widget that moves to a different window — a docked tab torn off, for example — must release its instance and create a new one; `SStylusInputDebugWidget::NotifyWidgetRelocated` is the worked example.
- `EEventHandlerThread::Asynchronous` is not portable. RealTimeStylus honours it, Wintab rejects the call and returns false, and Mac silently installs the handler on the game thread. Check the return value, and do not assume the handler runs on the thread that was requested.
- Tablet-context and stylus IDs are unique only within a single instance. Caching `IStylusInputTabletContext` by ID in one map shared across windows is incorrect even though it appears to work whenever only one tablet is attached.
- `FStylusInputPacket` always carries every field, but only the ones flagged by `IStylusInputTabletContext::GetSupportedProperties()` hold data. Unset fields are zero, which is indistinguishable from a real reading — branch on the capability flags, not on the value.
- Backend modules are `EditorNoCommandlet`, and Wintab additionally skips initialization under a null (headless) application. In those configurations nothing registers and `CreateInstance` returns `nullptr` after logging a warning; callers must degrade rather than treat that as an error. `CreateInstance` has already checked `WasInitializedSuccessfully()` and released the instance before returning `nullptr`, so consumers never need to call it themselves — it is a contract for backend implementers.
- `IStylusInput` is registered in the `StylusInput` module's `StartupModule`, before any backend has registered; use `IStylusInput::GetPtr()` (`nullptr` while the plugin is off) and still expect `CreateInstance` to return `nullptr` when no backend exists. Instances are owned by the backend modules and die when those shut down, which happens before the feature is unregistered, so `IModularFeatures::OnModularFeatureUnregistered` is a late signal: forget your instance pointer there, never call `ReleaseInstance` from it, and release instances while widgets are torn down (Slate shuts down before modules unload).
- `UE::Modeling::FStylusInputHandler` in ModelingToolsEditorMode is the reference consumer — it takes position from Slate and reads only `NormalPressure` from the packet.

## Testing

- There are no automation tests. Packet delivery depends on vendor drivers and physical hardware, so coverage here is manual by design.
- The **Tools → Debug → Stylus Input** tab (`StylusInputDebugWidget`) switches interface and handler thread at runtime and reports packets/second. It is the intended smoke test for any backend change, and changes must be re-validated per backend on real hardware — passing on RealTimeStylus says nothing about Wintab on the same machine. Wacom Intuos and Cintiq are the baseline devices.
- Soft-dependency build test, valid in any editor target that enables the consumer even where StylusInput stays enabled: build the consumer module, assert the UBT log has no `does not list plugin` line, and check with `dumpbin /dependents` on the consumer DLL and its link response file under `Intermediate/Build` that no `UnrealEditor-StylusInput*` binary is referenced.
- Soft-dependency runtime test: a throwaway content-only project that enables the consumer plugin and does not enable ModelingToolsEditorMode, MeshTerrainMode or anything else that references StylusInput. Confirm StylusInput is not enabled and the consumer works without stylus data, open and close its UI, exit cleanly; then enable StylusInput in that project and confirm packets arrive.

## Dependencies

- The core module must not gain a dependency on any backend. Registration is inverted — backends call `RegisterInterface` from `StartupModule` — which is why they load in the `PostDefault` phase and the core module loads in `Default`.
- Consumers never depend on a backend module. The backends expose no public headers, which enforces this today; promoting one would make a platform backend part of the plugin's public surface. Consumers pick one of three ways to depend on the plugin:
  1. Module `StylusInput`: the full API, including the named-interface `CreateInstance` overload and `GetAvailableInterfaces`. Needs `UnrealEd`; the plugin is a hard dependency.
  2. Module `StylusInputTypes` as a Build.cs dependency: `UnrealEd`-free, but it still links `UnrealEditor-StylusInputTypes`, so the plugin is still a hard dependency.
  3. `StylusInputTypes` by include path — the soft dependency: `PrivateIncludePathModuleNames.Add("StylusInputTypes")` (Public if the types appear in your public headers), the `.uplugin` entry `{"Name": "StylusInput", "Enabled": false, "Optional": true}`, and `IStylusInput::GetPtr()` at runtime with a `nullptr` path. Nothing is linked and the plugin is never enabled by you; the feature is simply absent while the plugin is off.
- Rules that make the soft dependency work:
  - `StylusInputTypes` is header-only by contract: no `STYLUSINPUTTYPES_API`, no out-of-line definitions, `Core` as its only dependency (which also keeps UHT and reflected types out). UBT does not gate module creation on plugin enablement and never links include-path modules, so a violation surfaces as an unresolved external in the first include-path consumer. The review checklist is the "Adding to `StylusInputTypes`?" bullet under Adding new code.
  - Plugin modules only. A module listed in a `.uproject` that references `StylusInputTypes` trips UBT's project-plugin validation (`UEBuildTarget.ValidateModule`), which ignores `Optional`, and warns on every build unless the project enables the plugin.
  - `Enabled: false, Optional: true` is inert at build time (`UEBuildTarget.AddPlugin` returns early for disabled references) and at runtime (`FPluginReferenceDescriptor::IsEnabledForTarget` rejects it); its only build-time effect is to suppress UBT's "does not list plugin" warning (`UEBuildTarget.ValidatePlugin` checks `Optional` regardless of `Enabled`); at runtime `FPluginManager` still records it as an optional sighting, so within the same dependency walk a later `Enabled: true, Optional: true` reference from a dependent plugin is not honoured. `Enabled: true, Optional: true` is different in kind: it enables the plugin wherever it is on disk. Plugins that do want StylusInput should therefore reference it non-optionally.
  - The plugin folder must exist on disk (UBT still needs the Build.cs), which holds for any engine install but not for a fork that deletes the plugin. Because the reference is disabled, the editor never prompts to enable StylusInput and nothing above Verbose is logged (`LogPluginManager` reports the ignored reference at Verbose): a soft consumer silently works without stylus data until the project enables the plugin explicitly.
  - Where it holds: the feature is present iff the plugin is enabled and the process runs as the editor (`GIsEditor`, commandlets included). Program targets, uncooked game targets and `UnrealEditor -game` load `StylusInputTypes` (`UncookedOnly`) but not `StylusInput` (`Editor`), so `IsAvailable()` is `false` there by design. Monolithic and merged-modular builds follow the same rules; keep the reference at `Enabled: false` so that none of the optional-plugin module-availability logic in `FPluginManager` applies to it.
  - A `.uproject` `Enabled: false` does not disable a plugin that another enabled plugin hard-references; UBT and the plugin manager re-enable it through the reference. ModelingToolsEditorMode and MeshTerrainMode still hard-reference and hard-link `StylusInput` (behind a private `ENABLE_STYLUS_SUPPORT` define, which is not a soft dependency), so wherever they are enabled StylusInput is too. Doodle's pending switch to the include-path form is the reference soft consumer. In-tree precedents for the exact shape: `EOSShared` → `SteamShared` and `EditorTelemetry` → `DataValidation`.
- Platform digitizer SDKs (Wintab, RTS/COM, IOKit) belong in backend modules only. Keeping them out of the core module is what allows any editor module to depend on `StylusInput` unconditionally on every platform.
- The core module depends on `UnrealEd`. `StylusInputTypes` depends on `Core` only and must stay that way; the `IStylusInput` feature is only registered while the `StylusInput` module is loaded, so nothing in this plugin delivers packets outside the editor.

## Adding new code

- Adding a platform backend? A new module with a `PlatformAllowList`, `Type: EditorNoCommandlet` and `LoadingPhase: PostDefault`, registering and unregistering its `IStylusInputInterface` in module startup/shutdown. This path is public API — licensee plugins register out-of-tree backends the same way — so the `IStylusInputInterface` contract and the `PostDefault` requirement cannot be changed casually.
- Adding a packet property? It is a public API change in two places at once: a field on `FStylusInputPacket` and a flag in `ETabletSupportedProperties`. Every backend must either populate the field and set the flag, or leave the flag clear.
- Adding to `StylusInputTypes`? It is header-only by contract, and this is the review checklist: (a) `grep STYLUSINPUTTYPES_API Source/StylusInputTypes` finds only the comments that forbid it; (b) `Public/` contains only inline or virtual declarations, no out-of-line function or static-data definitions; (c) `PublicDependencyModuleNames` stays exactly `Core` (no `CoreUObject` means no UHT and no reflected types; the C++ standard library is fine); (d) `Private/` contains only `StylusInputTypesModule.cpp`. Breaking (a) or (b) breaks every include-path consumer at link time.
- Need a helper shared by backends? There is no `Internal/` folder. Put it in `UE::StylusInput::Private` in a public header of the core module — that namespace, not folder placement, is what marks the intent.
- Adding UI, visualization or diagnostics? It goes in `StylusInputDebugWidget`, not the core module.

## Deviations

- Include directives use angle brackets (`#include <StylusInput.h>`) for engine and cross-module headers rather than quotes. Reason: house style of this plugin, applied consistently; quoted includes are reserved for headers private to the same module.
- `UE::StylusInput::Private` is declared in `Public/StylusInputUtils.h`. Reason: the backends are separate modules and need the shared log category and container templates, and the plugin has no `Internal/` surface.
- `EPenStatus`, `ETabletHardwareCapabilities` and `ETabletSupportedProperties` hand-roll `|`, `&`, `^` and `~` as free inline functions instead of using `ENUM_CLASS_FLAGS`. Reason: not recorded. The consequence is that `|=`, `&=` and the `EnumHasAnyFlags`/`EnumHasAllFlags` helpers are unavailable, so capability checks read `(Supported & X) != ETabletSupportedProperties::None`; the macro looks like a drop-in replacement, so treat this as an inconsistency to converge rather than a constraint to preserve.
- In the RealTimeStylus backend the plugin class names are inverted relative to UE's threading vocabulary: `FRealTimeStylusPluginSync` (a COM `IStylusSyncPlugin`) serves `EEventHandlerThread::Asynchronous`, and `FRealTimeStylusPluginAsync` serves `OnGameThread`. Reason: Microsoft's RTS *synchronous* plugins run on the stylus thread and *asynchronous* plugins run on the UI thread, the opposite sense to UE's. The names match the COM interfaces they implement and must not be "corrected".

## Performance Expectations

- The per-packet path — backend packet callback through the handler list — runs at digitizer report rate, well above frame rate, and on Windows partly on a driver-owned thread. No heap allocation, no logging and no locks on that path; the `OnDebugEvent` string-formatting channel is opt-in per handler and must stay off the default path.
- Violations are observable rather than theoretical. The Wintab backend counts dropped packets and logs the total when an instance is destroyed, and `GetPacketsPerSecond` is reported live in the debug tab. Check both after changing anything on the packet path.

## See also

- https://learn.microsoft.com/en-us/windows/win32/tablet/realtimestylus-classes-and-interfaces — the RTS plugin and threading model the Windows backend is built on.
- https://developer-docs.wacom.com/docs/icbt/windows/wintab/ — Wintab specification underlying the Wintab backend's context and packet handling.
