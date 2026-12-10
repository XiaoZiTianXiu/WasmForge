// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"
#include "HAL/PlatformProcess.h"
#include "Containers/Ticker.h"
#include "Templates/SharedPointer.h"
#include "UnrealCanvasVersionManager.h"
#include "Install/UnrealCanvasAssetInstaller.h"
#include "Install/UnrealCanvasInstallDecision.h"
#include "Install/UnrealCanvasInstaller.h"
#include "Install/UnrealCanvasRemoteCatalog.h"

class FObjectPostSaveContext;
class SNotificationItem;
class ILevelEditor;
class SWindow;
class UWorld;
struct IModelContextProtocolTool;
namespace UE::ToolsetRegistry { class FMCPClientToolset; }

UNREALCANVASBRIDGE_API DECLARE_LOG_CATEGORY_EXTERN(LogUnrealCanvasBridge, Log, All);

/** Lifecycle state of the managed server, surfaced to the UI so the panel
 *  can distinguish "still starting" (spinner) from "failed to start" (error card). */
enum class EUnrealCanvasServerState : uint8
{
	Starting,
	Ready,
	Failed,
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnServerStateChanged, EUnrealCanvasServerState /*State*/, FText /*Reason*/);


namespace UE::UnrealCanvasBridge::Private
{
	/** Semver triple from `--version` or the version file (UE::UnrealCanvas::ExternalNames::VersionFileName) line 4. Default
	 *  {0,0,0} = ancient (fails both IsAtLeast feature gates and the launcher range gate). */
	struct FServerVersion
	{
		uint32 Major = 0;
		uint32 Minor = 0;
		uint32 Patch = 0;

		bool IsAtLeast(uint32 InMajor, uint32 InMinor, uint32 InPatch) const
		{
			if (Major != InMajor)
			{
				return Major > InMajor;
			}
			if (Minor != InMinor)
			{
				return Minor > InMinor;
			}
			return Patch >= InPatch;
		}

		bool operator==(const FServerVersion& Other) const
		{
			return Major == Other.Major && Minor == Other.Minor && Patch == Other.Patch;
		}
		bool operator!=(const FServerVersion& Other) const { return !(*this == Other); }

		/** Render as "X.Y.Z" for log messages and modal copy. */
		FString ToString() const { return FString::Printf(TEXT("%u.%u.%u"), Major, Minor, Patch); }
	};

	/** Parse "X.Y.Z" semver; returns {0,0,0} on failure (treated as "ancient"
	 *  by feature gates and "unsupported" by the launcher range gate). */
	FServerVersion ParseSemver(const FString& VersionStr);

	/** Cached --version probe result plus the mtime of the binary we probed. */
	struct FCachedServerVersion
	{
		FServerVersion Version;
		FDateTime BinaryMtime;
	};

	/** Supported server versions: an inclusive range whose MIN is a floor and
	 *  whose MAX is a far-future ceiling, checked against the version in
	 *  the server's Cargo.toml, and only on this stream's release line (see
	 *  UNREALCANVAS_SERVER_RELEASE_LINE). Both bounds sit on that line.
	 *
	 *  A range rather than an exact pin (MIN == MAX), so the server ships on its own. An
	 *  exact pin would make every server release a paired plugin change, and synced editors
	 *  would reject the version they already have until both landed. The Perforce payload under
	 *  UnrealCanvasBridge/Binaries (three platform zips plus the release manifest) is the whole
	 *  delivery, so a `p4 sync` alone hands an editor a newer server and Latest resolves to
	 *  it, with no plugin rebuild.
	 *
	 *  MIN is the real gate. Raise it only when a contract genuinely breaks:
	 *
	 *  - 0.20.0 is the first server to print its stdout events under ServerEventSentinel,
	 *    the only prefix this plugin reads; a stream on the eap line starts at 0.20.1, the
	 *    first eap version above it. It also covers the per-instance ports,
	 *    which only reach a server new enough to receive them, and is the
	 *    server generation this plugin's single mount, /mcp, is matched to.
	 *  - The MOUNT SET is the trap, and the reason MIN has to move when it changes. An
	 *    unrecognised or unserved mount does not 404, it answers 200 with an empty tool list
	 *    - deliberately so, since an interactive MCP client that guesses a segment gets a
	 *    recovery pointer rather than a dead end. On /mcp an empty list is ALSO the ordinary
	 *    answer until the Unreal Canvas frontend attaches, which is why registration counts real
	 *    tools and retries rather than treating zero as a fault (see CountRealTools in
	 *    UnrealCanvasBridgeModule.cpp). So a server that renames or drops /mcp fails silently with
	 *    nothing left to catch it; only MIN keeps such a server away from this plugin.
	 *
	 *  What MAX stops buying, and the two rules that replace it:
	 *
	 *  - A launch argument this plugin passes must never be REMOVED server-side. clap
	 *    rejects an unknown argument and exits, so a retired flag is a server that will not
	 *    start, and MAX is no longer there to keep that build out of the picker. Retire a
	 *    flag by accepting and ignoring it instead. Flag ADDITIONS are already safe: each is
	 *    gated on Version.IsAtLeast at its call site, so an older server simply is not
	 *    passed the new argument.
	 *  - MAX stays inside the current major on purpose. The server's 1.0.0 bump kept every
	 *    contract above, so the range spans 0.20.0 through 1.x. A 2.0.0 server falls outside
	 *    it and forces a deliberate read of this block rather than inheriting a ceiling
	 *    nobody revisited. */
	inline const FServerVersion UNREALCANVAS_SERVER_MIN_VERSION{ 0, 20, 0 };
	inline const FServerVersion UNREALCANVAS_SERVER_MAX_VERSION{ 1, 99, 0 };

	/** A release line of the web frontend repo. Its main branch ships x.y.0 (it bumps only the minor) and
	 *  its eap branch ships x.y.z with z above 0 (it bumps only the patch), so the patch
	 *  number names a build's line. */
	enum class EUnrealCanvasServerReleaseLine : uint8
	{
		/** The frontend repo's main branch, which may need engine or plugin features only the
		 *  mainline stream has. The mainline stream takes this line. */
		Main,
		/** The frontend repo's eap branch, the builds released to Partner-VP-5.8 and checked
		 *  against it. Partner-VP-5.8 takes this line. */
		Eap,
	};

	/** The one line this stream lists. A build on the other line drops out of the picker,
	 *  Latest, pins and the installer, since all of them go through IsServerVersionSupported. */
	inline constexpr EUnrealCanvasServerReleaseLine UNREALCANVAS_SERVER_RELEASE_LINE = EUnrealCanvasServerReleaseLine::Main;

	inline EUnrealCanvasServerReleaseLine GetServerReleaseLine(const FServerVersion& Version)
	{
		return Version.Patch > 0 ? EUnrealCanvasServerReleaseLine::Eap : EUnrealCanvasServerReleaseLine::Main;
	}

	/** True when Version falls inside [MIN, MAX] inclusive and is on this stream's release line. */
	inline bool IsServerVersionSupported(const FServerVersion& Version)
	{
		return GetServerReleaseLine(Version) == UNREALCANVAS_SERVER_RELEASE_LINE
			&& Version.IsAtLeast(UNREALCANVAS_SERVER_MIN_VERSION.Major, UNREALCANVAS_SERVER_MIN_VERSION.Minor, UNREALCANVAS_SERVER_MIN_VERSION.Patch)
			&& UNREALCANVAS_SERVER_MAX_VERSION.IsAtLeast(Version.Major, Version.Minor, Version.Patch);
	}

	/** Render the supported version(s) for logs and dialogs: a single "X.Y.Z" when
	 *  MIN == MAX, else the "X.Y.Z - X.Y.Z" range, followed by the release line. */
	inline FString SupportedServerRangeString()
	{
		const FString MinStr = UNREALCANVAS_SERVER_MIN_VERSION.ToString();
		const FString MaxStr = UNREALCANVAS_SERVER_MAX_VERSION.ToString();
		const FString Range = MinStr == MaxStr ? MinStr : FString::Printf(TEXT("%s - %s"), *MinStr, *MaxStr);
		const TCHAR* Line = UNREALCANVAS_SERVER_RELEASE_LINE == EUnrealCanvasServerReleaseLine::Eap
			? TEXT("eap releases (x.y.z, z above 0)")
			: TEXT("main builds (x.y.0)");
		return FString::Printf(TEXT("%s, %s"), *Range, Line);
	}
}


class FUnrealCanvasBridgeModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	/** Mesh tool work runs this module's code on worker threads, so the code stays loaded until exit. */
	virtual bool SupportsDynamicReloading() override { return false; }

	static const FName UnrealCanvasTabId;

	/** Version manager instance (accessed by UI for version display/selection) */
	FUnrealCanvasVersionManager VersionManager;

	/** Restart the Unreal Canvas server (called by UI when user changes version) */
	void RestartServer();

	/** Folder name of the currently-active resolved Unreal Canvas version (used for display + ServerExe). Empty if none. */
	const FString& GetActiveVersionFolder() const { return ActiveVersionFolder; }

	/**
	 * Re-scan the builds folders and re-resolve the active version per the current settings.
	 * If the resolved folder changed (Latest mode), restarts the server.
	 * Returns true if the active version changed.
	 */
	bool RefreshAndResolve();

	/**
	 * Async version of RefreshAndResolve that performs the builds-folder rescan in a background thread and calls the specified callback when complete
	 * @param Callback The callback invoked on the game thread when the refresh is completed. Takes a boolean parameter that indicates if the active version changed
	 */
	void RefreshAndResolve_Async(TFunction<void(bool)> Callback);

	/** Drives the Perforce install bootstrap. Owned by the module so the panel can
	 *  be closed and reopened mid-install without interrupting it. */
	UE::UnrealCanvasBridge::FUnrealCanvasInstaller& GetInstaller() { return Installer; }

	/** Drives the Stage-2 asset runner. Module-owned for the same reason the
	 *  bootstrap installer is: a download measured in hundreds of megabytes must
	 *  survive the panel being closed. */
	UE::UnrealCanvasBridge::FUnrealCanvasAssetInstaller& GetAssetInstaller() { return AssetInstaller; }

	/**
	 * Everything the Stage-2 command line needs that the manifest does not carry.
	 *
	 * @param VersionFolder Folder name of the build whose runner should be used.
	 *        A build already known to discovery contributes its own containing
	 *        folder as the builds root, so a runner on a share is invoked from
	 *        there; anything else (notably a build installed moments ago, before
	 *        the rescan) resolves against the install root.
	 */
	UE::UnrealCanvasBridge::FUnrealCanvasAssetInvocationParams BuildAssetInvocationParams(const FString& VersionFolder) const;

	/** The build server's catalog. Off (empty, never fetching) in Local paths mode. */
	const UE::UnrealCanvasBridge::FUnrealCanvasRemoteCatalog& GetRemoteCatalog() const { return *RemoteCatalog; }

	/** Re-read the build server's index.json (or switch it off in Local paths mode).
	 *  bUserInitiated also forgets which automatic downloads failed this session, so
	 *  a Refresh click is how a user retries one. */
	void RefreshRemoteCatalog(bool bUserInitiated);

	/** Fired after VersionManager's remote entries change, for the version dropdowns. */
	FSimpleMulticastDelegate& OnRemoteVersionsChanged() { return OnRemoteVersionsChangedDelegate; }

	/**
	 * Download and install a build listed by the build server, then run it. With
	 * bPinWhenInstalled the pin moves to it on success, which is what picking it from a
	 * version dropdown means. Progress and the outcome arrive through GetInstaller(),
	 * except a failure to read the build's manifest, which is reported here.
	 * False when the version is not listed or an install is already running.
	 */
	bool InstallRemoteVersion(const FString& Version, bool bPinWhenInstalled);

	/** A build Latest would run, downloaded and installed in the background while another
	 *  build was serving. Empty when there is none. The running build is kept until the
	 *  user applies it (ApplyPendingUpdate) or the server next restarts for any reason,
	 *  including the next editor launch. */
	const FString& GetPendingUpdateVersion() const { return PendingUpdateVersion; }

	/** Restart the server on the pending update. No-op when there is none. */
	void ApplyPendingUpdate();

	/**
	 * The newest release or main build, installed or on the build server, when it is
	 * newer than the build running: a held update, a pin on an older build, or a newer
	 * build Latest has not fetched yet. Unset when the running build is the newest, and
	 * always outside Artifactory mode and in developer mode. Preview, PR and branch
	 * builds are never the newer build.
	 */
	TOptional<FUnrealCanvasVersionInfo> FindNewerBuildThanActive() const;

	/** Move to FindNewerBuildThanActive() the way the current mode implies: apply the
	 *  held update, move the pin (downloading first if needed), or download it for Latest. */
	void SwitchToNewerBuild();

	/** Fired when GetPendingUpdateVersion() changes, for the panel's toolbar button. */
	FSimpleMulticastDelegate& OnPendingUpdateChanged() { return OnPendingUpdateChangedDelegate; }

	/** Build Source or Artifactory Server URL changed: rescan, refetch, re-resolve. */
	void HandleBuildSourceChanged();

	/** Which install prompt, if any, the panel should show right now. Re-reads the
	 *  manifest and install state on every call — both are small files and this is
	 *  driven by panel open, not by tick. */
	UE::UnrealCanvasBridge::EUnrealCanvasInstallAction EvaluateInstallAction(FText& OutReason) const;

	/** The build this plugin's Binaries/ carries, when it is an update for the running
	 *  build: not installed, its zip present in this workspace, and a newer server than
	 *  the one running. Unset otherwise, and always in developer mode. */
	TOptional<UE::UnrealCanvasBridge::FUnrealCanvasReleaseInfo> FindPerforceUpdate() const;

	/** Re-snapshot the tool lists in place (`UnrealCanvas.RefreshToolset`). True means dispatched, not fresh. */
	bool RefreshUnrealCanvasToolset();

	/** Delayed, retried re-snapshot: the panel's tools are only advertised once it has attached. */
	void ScheduleToolsetRefresh();

	/** Delegate fired whenever the server's lifecycle state changes, so the UI can
	 *  show a spinner (Starting), the browser (Ready), or an error card (Failed). */
	FOnServerStateChanged& OnServerStateChanged()
	{
		return OnServerStateChangedDelegate;
	}

	/** Current server lifecycle state (queried by a panel opened after a
	 *  transition already happened). */
	EUnrealCanvasServerState GetServerState() const { return ServerState; }

	/** Human-readable reason accompanying a Failed state; empty otherwise. */
	const FText& GetServerStateReason() const { return ServerStateReason; }

	/** Updates the Unreal Canvas button in the level editor toolbar to match UUnrealCanvasBridgeSettings::bShowToolbarButton setting in the unrealcanvas bridge preferences*/
	void RefreshToolbarButton();

	/** This editor's per-instance viewport stream port, or 0 when none was assigned - in which case
	 *  the caller uses the fixed 9880. 0 is not an error sentinel and does not need to
	 *  be distinguished from a "real" value: developer mode and -ModelContextProtocolPort= leave it
	 *  0 deliberately, a failed probe leaves it 0 with a warning, and both consumers treat 0
	 *  identically (omit --viewport-port / default to 9880). */
	uint16 GetViewportStreamPort() const { return ViewportStreamPort; }
	/** Port this process's MCP server actually bound, or 0 if it is not running. See MCPServerPort. */
	uint16 GetMCPServerPort() const
	{
		return MCPServerPort;
	}

	/** Rebuild and re-register the MCP tool set against the current settings.
	 *  Called on server refresh and when a setting that gates tool availability
	 *  changes (bAllowBlueprintFunctionExecution). No-op before the MCP module
	 *  is loaded (LateStartup performs the first registration). */
	void RegisterTools();

private:
	/**
	 * Resolve the active version from the already-discovered list per the current
	 * settings, restarting the server if the resolved folder changed. Must run on
	 * the game thread (touches Slate/tickers via RestartServer). Returns true if
	 * the active version changed.
	 */
	bool ResolveActiveVersionAndRestart();

	void RegisterTab();
	void UnregisterTab();

	/** Registers UnrealCanvasBridge.MainMenu, the menu bar for a host whose window is all Unreal Canvas panel (the standalone
	 *  app names it in its config). Registered in every editor; the full editor never shows it. */
	void RegisterAppMenu();

	void LaunchServer();
	void StopServer();
	bool TickWatchdog(float DeltaTime);

	/** Store the new state + reason and broadcast OnServerStateChanged. Always
	 *  broadcasts (a repeated Failed may carry a new reason). */
	void SetServerState(EUnrealCanvasServerState NewState, const FText& Reason = FText());

	/** One direction of IO to/from the server: an OS pipe pair plus the accumulated
	 *  read-side buffer that's awaiting line boundaries across ticks. */
	struct FServerPipe
	{
		void* ReadHandle = nullptr;
		void* WriteHandle = nullptr;
		FString Buffer;

		/** Close handles (if open), null them, and reset the buffer. Idempotent. */
		void Close();
	};

	/** Polls the child's stdout+stderr pipes and forwards log lines / handles structured server event lines. */
	bool TickPipeReader(float DeltaTime);

	/** Drain one pipe into LogUnrealCanvasServer at the given verbosity. When bScanSentinel is true,
	 *  server event lines (UE::UnrealCanvas::ExternalNames::ServerEventSentinel) are routed to HandleStructuredEvent instead of logged. When
	 *  bCaptureAsLastError is true, the last non-empty line is stashed in LastStderrLine
	 *  so a crash report can quote the terminal error. */
	void TickOnePipe(FServerPipe& Pipe, ELogVerbosity::Type Verbosity, const TCHAR* Prefix, bool bScanSentinel, bool bCaptureAsLastError);

	/** Parse and dispatch a single structured event payload (JSON object). */
	void HandleStructuredEvent(const FString& Json);

	/** Register one FMCPClientToolset per UNREALCANVAS_TOOLSETS entry at UnrealCanvasServerOrigin + that
	 *  entry's mount. A single entry today: the bare `/mcp` union of Unreal Canvas's own tools.
	 *
	 *  Refuses to swap in a toolset carrying no real tools, because on `/mcp` an empty
	 *  tools/list is the ordinary pre-attach answer and arrives as a success — see
	 *  CountRealTools and ScheduleToolsetRefresh in the .cpp. */
	void RegisterMCPClientToolset(const FString& UnrealCanvasServerOrigin);

	/** Unregister and drop every toolset in UnrealCanvasToolsets. Safe to call repeatedly. */
	void UnregisterMCPClientToolsets();

	/** Close both pipes and clear their buffers. Safe to call repeatedly. */
	void CloseServerPipe();

	/** Game-thread callback fired by LaunchServer's async probe continuation. Updates the
	 *  version cache and chains into FinishLaunchServer. */
	void HandleProbeComplete(const FString& ServerExe, const FString& VersionFolder, const FDateTime& BinaryMtime, const UE::UnrealCanvasBridge::Private::FServerVersion& Version);

	/** Second half of LaunchServer, invoked once the server version is known (synchronously
	 *  on cache hit, or on the game thread via AsyncTask after a cache-miss probe completes). */
	void FinishLaunchServer(const FString& ServerExe, const UE::UnrealCanvasBridge::Private::FServerVersion& Version);

	/** Start the MCP HTTP server and choose this editor's MCP + viewport ports. Deferred to
	 *  post-engine-init.
	 *
	 *  The two ports pick differently. Developer mode gates the viewport one, and for MCP it only
	 *  switches UUnrealCanvasBridgeSettings::bUseAnyFreeMCPPort off.
	 *  MCP, in order: adopt the configured port (project setting, or -ModelContextProtocolPort=)
	 *  when this process is already serving MCP on it; else take it when it is free, unless
	 *  bUseAnyFreeMCPPort leaves it to an editor; else fall back
	 *  to a per-instance ephemeral port so concurrent editors keep their own servers;
	 *  and if no ephemeral port can be acquired either, attempt the configured port regardless,
	 *  which fails the post-start check and leaves MCPServerPort 0. That last case is degenerate
	 *  rather than intended — the .cpp says why attempting a held port beats the alternatives.
	 *  Nothing relocates a port this process already serves: moving an already-serving
	 *  well-known port silently breaks external MCP clients configured against it. Viewport: a
	 *  per-instance free port on the production path, and left 0 (i.e. the fixed 9880) in developer
	 *  mode or under the port override. */
	void EnsureMCPServer();

	/** Heavy initialization deferred to post-engine-init (MCP module, ticker, tab, server). */
	void LateStartup();

	/** The level tools need the level editor, which exists only after LateStartup in a full editor
	 *  and never in an app without a level. */
	void HandleLevelEditorCreated(TSharedPtr<ILevelEditor> LevelEditor);

	/** Lists this editor for Unreal Canvas apps (see UnrealCanvasEditorRegistry.h) once it knows whether it has a
	 *  level editor; called again when the level changes. */
	void PublishToEditorRegistry();
	/** MainFrame builds the level editor before it reports the window created, so an editor without
	 *  one by then has none. */
	void HandleMainFrameCreated(TSharedPtr<SWindow> RootWindow, bool bIsRunningStartupDialog);
	void HandleMapChange(uint32 MapChangeFlags);
	/** Save As renames the level without a map change. */
	void HandlePostSaveWorld(UWorld* World, FObjectPostSaveContext Context);
	/** Withdraws the entry before the editor tears down, so no Unreal Canvas app sends it work meanwhile. */
	void HandleEditorPreExit();

	/**
	 * Report a Stage-2 outcome. Handled here rather than in the panel because the
	 * run outlives any panel, and because the outcome is never fatal: a failure
	 * becomes a dismissible notification, not the panel's error card, since Unreal Canvas
	 * itself is installed and running either way.
	 */
	void HandleAssetInstallFinished(bool bSuccess, FText Reason);

	/**
	 * A server install succeeded: move a pin on the build it replaced to the new one
	 * (the version dropdown always pins), then rescan and run on the new build. Here
	 * rather than in the panel, which may close while the install runs.
	 */
	void HandleServerInstallFinished(bool bSuccess, FText Reason);

	/** The catalog changed: relist remote entries, then download whatever Latest (or an
	 *  uninstalled pin) now needs. */
	void HandleRemoteCatalogChanged();

	/** Recompute VersionManager's remote entries from the catalog and the installed
	 *  builds, and broadcast OnRemoteVersionsChanged. */
	void RebuildRemoteVersions();

	/**
	 * The server build this editor should be running but has not installed, if any.
	 * Artifactory mode only. Pinned: the pin, when it is listed but not installed.
	 * Latest (or a pin found nowhere): the newest release or dev build, when it is not
	 * installed and is newer than every installed build. Never a preview, PR or branch
	 * build unless pinned.
	 */
	TOptional<UE::UnrealCanvasBridge::FUnrealCanvasRemoteBuild> FindDesiredRemoteBuild() const;

	/** Start downloading FindDesiredRemoteBuild(), unless an install is running, it
	 *  already failed this session, or there is nothing to fetch. A source that does not
	 *  download on its own (Unreal Canvas releases) gets OfferRemoteUpdate() instead. */
	void MaybeStartAutoInstall();

	/** Tell the user, once per version each session, that the build server lists a build
	 *  newer than the one running, with a button that downloads it. Latest mode only, and
	 *  only with the toolbar hidden, since its Update button carries the same offer. */
	void OfferRemoteUpdate();

	/** Close the OfferRemoteUpdate() toast, if it is still up. */
	void DismissRemoteUpdateOffer();

	/** Install the build this plugin's Binaries/ carries, unless an install is running or it was
	 *  already tried this session. True when the install started. */
	bool MaybeStartPerforceAutoInstall();

	/** During the launch update check, install FindPerforceUpdate() in place of starting
	 *  the build just resolved; the server starts once the install finishes, on the new
	 *  build or, if the install fails, on the old one. True when the install started. */
	bool MaybeStartPerforceLaunchUpdate();

	/** End the launch update check once the build server has answered and no update it
	 *  started is still installing. Updates found after that are held for the user. */
	void SettleLaunchUpdateCheck();

	/** Fetch Build's manifest, then hand it to the installer. */
	void StartRemoteInstall(const UE::UnrealCanvasBridge::FUnrealCanvasRemoteBuild& Build, bool bPinWhenInstalled, bool bAutomatic);

	/** With a build server selected and nothing installed and running, put the reason in
	 *  the server state: downloading, checking the server, or why neither is possible.
	 *  A source that does not download on its own only reports a download the user started. */
	void ReportNoInstalledBuild();

	/** In Artifactory mode, tell the user once when the pin names a build that only a
	 *  Local paths folder has, since resolution is about to fall back to Latest. */
	void WarnIfPinOnlyOnLocalPaths();

	/** Record (or clear, with an empty Version) the pending update, broadcast it, and
	 *  when the panel toolbar is hidden offer it in a toast that stays until answered. */
	void SetPendingUpdate(const FString& Version);

	/** Fade out the pending-update toast, if one is showing. */
	void DismissPendingUpdateToast();

	/** Report a remote install that never reached the installer. */
	void HandleRemoteInstallNotStarted(const FString& Version, const FText& Reason, bool bAutomatic);

	FDelegateHandle OnRefreshToolsHandle;
	FDelegateHandle OnEngineInitCompleteHandle;
	FDelegateHandle OnLevelEditorCreatedHandle;
	FDelegateHandle OnMainFrameCreatedHandle;
	FDelegateHandle OnMapChangeHandle;
	FDelegateHandle OnPostSaveWorldHandle;
	FDelegateHandle OnEditorPreExitHandle;
	FDelegateHandle OnWindowSharePortChangedHandle;
	/** Whether this process has a level editor, and so registers the level tools. */
	bool bHasLevelEditor = false;
	bool bMainFrameCreated = false;
	bool bEditorExiting = false;
	FProcHandle ServerProcess;
	FTSTicker::FDelegateHandle WatchdogHandle;
	FTSTicker::FDelegateHandle PipeReaderHandle;
	FTSTicker::FDelegateHandle ToolsetRefreshHandle;
	FOnServerStateChanged OnServerStateChangedDelegate;

	FServerPipe StdoutPipe;
	FServerPipe StderrPipe;

	TMap<FString, UE::UnrealCanvasBridge::Private::FCachedServerVersion> ServerVersionCache;

	/** Tool instances we registered with the MCP module. */
	TArray<TSharedRef<IModelContextProtocolTool>> RegisteredTools;

	/** The MCP-client toolsets we registered with UToolsetRegistrySubsystem so the
	 *  editor's AI assistant can see them. A failed re-snapshot keeps the previous registration.
	 *
	 *  Only the bare `/mcp` union is registered today; the container stays plural
	 *  because nothing here depends on the count. See UNREALCANVAS_TOOLSETS in the .cpp. */
	TArray<TSharedPtr<UE::ToolsetRegistry::FMCPClientToolset>> UnrealCanvasToolsets;

	/** Origin of the last register attempt, so RefreshUnrealCanvasToolset can retry it. Empty until then. */
	FString LastMcpOrigin;

	/** Monotonic counter bumped on every LaunchServer dispatch, RestartServer and ShutdownModule. The async probe
	 *  continuation captures its value at dispatch time and bails if it no longer matches,
	 *  so a restart or shutdown mid-probe cleanly supersedes the in-flight result. Only
	 *  read/written on the game thread. */
	uint64 LaunchGeneration = 0;

	/** Id of the newest version scan. RefreshAndResolve_Async and RefreshAndResolve
	 *  each take a new one, and a background scan that finishes after a newer one
	 *  started publishes nothing over it. Game thread only. */
	uint64 VersionScanGeneration = 0;

	/** Set by ShutdownModule: a background scan finishing afterwards must not touch
	 *  the module or restart the server. Game thread only. */
	bool bShutDown = false;

	/** Resolved version currently running. Transient; not persisted to config. */
	FString ActiveVersionFolder;

	/** Drives the Perforce install bootstrap; ticked alongside the server pipe reader. */
	UE::UnrealCanvasBridge::FUnrealCanvasInstaller Installer;

	/** Drives the Stage-2 asset runner; ticked alongside the bootstrap installer. */
	UE::UnrealCanvasBridge::FUnrealCanvasAssetInstaller AssetInstaller;

	/** Shared so in-flight HTTP completions can hold it weakly. */
	TSharedRef<UE::UnrealCanvasBridge::FUnrealCanvasRemoteCatalog> RemoteCatalog = MakeShared<UE::UnrealCanvasBridge::FUnrealCanvasRemoteCatalog>();

	FSimpleMulticastDelegate OnRemoteVersionsChangedDelegate;

	/** A manifest fetch for a remote install is in flight; the installer is not busy yet. */
	bool bRemoteManifestFetchInFlight = false;

	/** The running (or last) remote install was started by MaybeStartAutoInstall. */
	bool bAutoInstallInFlight = false;

	/** Set from module load until SettleLaunchUpdateCheck. Updates found meanwhile are
	 *  forced: they install and the server switches to them without asking. */
	bool bLaunchUpdateCheckPending = true;

	/** The automatic install running (or its manifest fetch) is a forced launch update. */
	bool bLaunchUpdateInFlight = false;

	/** LateStartup has asked the build server for its builds; until then the catalog's
	 *  status says nothing about whether an update exists. */
	bool bLaunchCatalogRequested = false;

	/** Version a dropdown pick asked to pin once its install succeeds. */
	FString PinAfterInstallVersion;

	/** The selection when that pick started. The pin is applied only if it is still
	 *  this, so a choice the user made during the download is not overwritten. */
	EUnrealCanvasVersionSelectionMode PinModeAtInstallStart = EUnrealCanvasVersionSelectionMode::Latest;
	FString PinFolderAtInstallStart;

	/** Versions an automatic download was started for this session, whatever the
	 *  outcome. Not retried until the user refreshes, so neither a broken build, a dead
	 *  network, nor a build that installs but discovery then rejects can loop the
	 *  installer. A lost install lock is the exception: that retries on a timer. */
	TSet<FString> AttemptedAutoInstallVersions;

	/** Versions OfferRemoteUpdate() has shown this session. Not offered again until the
	 *  user refreshes, so declining one is not answered with the same toast. */
	TSet<FString> OfferedRemoteUpdateVersions;
	TWeakPtr<SNotificationItem> RemoteUpdateOfferToast;

	FTSTicker::FDelegateHandle AutoInstallRetryHandle;

	/** Lock-contention retries this session; capped so a lock that never clears (a live
	 *  but wedged editor) cannot retry forever. Reset by a success or a user refresh. */
	int32 AutoInstallLockRetries = 0;

	/** The pinned build lives on a builds folder Artifactory mode does not scan; the user
	 *  was told once this session. */
	bool bWarnedPinOnLocalPath = false;

	FString PendingUpdateVersion;
	TWeakPtr<SNotificationItem> PendingUpdateToast;
	FSimpleMulticastDelegate OnPendingUpdateChangedDelegate;

	/** Why the last build-server install failed; shown until a refresh or a success. */
	FText LastRemoteInstallError;

	/** This editor's UE MCP + viewport ports, used locally and handed to its spawned sidecar on
	 *  the production path so concurrent editors get their own ports. 0 when unassigned.
	 *
	 *  MCPServerPort is the configured port when this process owns it, or when it is free and
	 *  bUseAnyFreeMCPPort is off; an ephemeral one when another editor holds it or the setting is
	 *  on; and 0 when neither could be bound. It is only ever set
	 *  from a port confirmed to have a listening listener in this process, so it is never a port
	 *  some other editor serves, and 0 is the single degraded value. Neither developer mode nor
	 *  -ModelContextProtocolPort= pins it, and in particular the configured port is NOT guaranteed.
	 *  ViewportStreamPort is the one those two still gate — they leave it 0, the same
	 *  0 an unassigned or failed probe leaves, which every consumer reads as "use the fixed 9880";
	 *  see GetViewportStreamPort. */
	uint16 MCPServerPort = 0;
	uint16 ViewportStreamPort = 0;

	/** Set when the server reports project-config-invalid (it exits right
	 *  after). Suppresses the watchdog auto-restart so a malformed checked-in
	 *  config can't crash-loop the launcher. Cleared by RestartServer (i.e.
	 *  any settings change or manual restart). */
	bool bSuppressWatchdogRespawn = false;

	/** Current lifecycle state + reason, surfaced via GetServerState/Reason and
	 *  pushed to the UI through OnServerStateChanged. */
	EUnrealCanvasServerState ServerState = EUnrealCanvasServerState::Starting;
	FText ServerStateReason;

	/** FPlatformTime::Seconds timestamps of recent watchdog respawns, pruned to a
	 *  sliding window. When the count hits the threshold the watchdog stops
	 *  respawning and reports Failed instead of crash-looping forever. */
	TArray<double> RestartTimestamps;

	/** Last non-empty stderr line from the server, captured so a crash report
	 *  can quote the terminal error (e.g. a Rust panic message). */
	FString LastStderrLine;
};
