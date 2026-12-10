// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"
#include "UnrealCanvasVersionManager.h"
#include "Install/UnrealCanvasAssetPlan.h"
#include "Install/UnrealCanvasReleaseManifest.h"
// Complete type required: TStrongObjectPtr<UUnrealCanvasHolePunchBinding> member —
// a forward declaration only works while unity-build blob grouping happens to
// provide the definition first, which new files silently reshuffle.
#include "HolePunch/UnrealCanvasHolePunchBinding.h"
#include "UnrealCanvasSceneReview.h"
#include "UnrealCanvasDropPaths.h"
#include "UnrealCanvasHostBinding.h"
#include "UObject/StrongObjectPtr.h"

class SWebBrowser;
class SWindow;
class SBox;
class FActiveTimerHandle;
template<typename OptionType> class SComboBox;
class STextBlock;

/**
 * Slate panel that hosts the Unreal Canvas web UI in an SWebBrowser widget.
 * Points at the server running on localhost.
 * Displays current version and allows switching between available versions.
 */
class SUnrealCanvasPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasPanel) {}
		SLATE_ARGUMENT(FString, InitialURL)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SUnrealCanvasPanel();

	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnKeyUp(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnKeyChar(const FGeometry& MyGeometry, const FCharacterEvent& InCharacterEvent) override;

private:
	/** Build the toolbar with version info and dropdown */
	TSharedRef<SWidget> BuildToolbar();

	/** Build the "Waiting for Unreal Canvas to start" placeholder shown in the browser
	 *  host until the server is confirmed to be serving. */
	TSharedRef<SWidget> BuildWaitingWidget();

	/** Construct the SWebBrowser widget pointed at URL. Called lazily the first
	 *  time the server is ready so CEF never loads before the app is serving
	 *  (which would render a 404 error page). */
	void CreateBrowser(const FString& URL);

	/** Hole-punch spike: the live browser wrapped in an overlay carrying the
	 *  rect-tracked test block. Built fresh at each dock-slot mount site. */
	TSharedRef<SWidget> BuildBrowserContent();

	/** Swap the browser host to the waiting placeholder and (re)start the poll
	 *  timer. Called on construct and on every server restart. */
	void EnterWaitingState();

	/** The module's server reported ready: load the browser now, no poll. */
	void ShowReadyServer();

	/** Called once a readiness poll confirms the server is serving: create or
	 *  reload the browser at the current URL and swap it into the host. */
	void ShowBrowser();

	/** Active-timer tick that issues a readiness probe against the server URL,
	 *  when nothing else will report readiness (developer mode, or a server that
	 *  was already ready). Continues until the server is ready, then stops. */
	EActiveTimerReturnType PollServerReady(double InCurrentTime, float InDeltaTime);

	/** Current server URL from settings, falling back to the default
	 *  localhost port when unset. */
	FString GetServerURL() const;

	/** Build the error card shown when the server fails to start or crash-loops:
	 *  the reason text plus a Retry button. */
	TSharedRef<SWidget> BuildErrorWidget(const FText& Reason);

	/** Stop polling and show the error card in the browser host. */
	void ShowErrorState(const FText& Reason);

	/** Retry button handler — asks the module to restart the server. */
	FReply OnRetryClicked();

	/** Build the install card shown in place of the error card when Unreal Canvas is not
	 *  installed and a Perforce payload is available. */
	TSharedRef<SWidget> BuildInstallWidget(const FText& Headline);

	/** Build the in-progress card: message plus a determinate bar. */
	TSharedRef<SWidget> BuildInstallingWidget();

	/** Install button handler - the click is the tier-1 consent, then the module's
	 *  installer takes over. The update banner's Update button runs it too. */
	FReply OnInstallClicked();

	/** Build the banner shown above the browser while the Perforce workspace holds a
	 *  newer Unreal Canvas build than the installed one running. */
	TSharedRef<SWidget> BuildUpdateBanner();

	/** Ask the module again whether a newer Perforce build waits, and keep its version
	 *  for the banner. Called on state changes, not per frame: it reads the release
	 *  manifest and the install state from disk. */
	void RefreshUpdateOffer();

	/** Update banner Dismiss handler: hides the banner for the offered version. */
	FReply OnDismissUpdateClicked();

	/** Build the banner shown while the release's optional components are missing on
	 *  disk. The dialog after a server install is the only other place they are offered,
	 *  so without it a declined or failed download could never be recovered. */
	TSharedRef<SWidget> BuildComponentsBanner();

	/** Check again whether the release's optional components are missing, for the
	 *  components banner. Called on the same state changes as RefreshUpdateOffer, and
	 *  when a components download finishes. */
	void RefreshComponentsOffer();

	/** Components banner Download handler: the usual consent dialog and download, run
	 *  by the active build's runner. */
	FReply OnDownloadComponentsClicked();

	/** Components banner Dismiss handler: hides the banner until the panel opens again. */
	FReply OnDismissComponentsClicked();

	/**
	 * Show the tier-2 consent modal for the offered downloads, and remember which
	 * choices the user left unticked.
	 *
	 * Sourced from the manifest's assets block rather than a file inside the zip:
	 * the runner is manifest-driven, so the block IS the plan, and reading it from
	 * the same place the runner does keeps the dialog and the download in step.
	 *
	 * @param bAskedFor The user asked to see the offer. Without that, an offer of
	 *        nothing but choices the user turned down before is not shown.
	 * @return The item ids the user chose to download. Unset when the dialog was
	 *         closed without downloading, or not shown.
	 */
	TOptional<TArray<FString>> PromptForAssetConsent(
		const UE::UnrealCanvasBridge::FUnrealCanvasReleaseInfo& Manifest,
		const TArray<FString>& OfferedIds,
		const UE::UnrealCanvasBridge::FUnrealCanvasAssetInvocationParams& Params,
		bool bAskedFor);

	/**
	 * After extraction, offer and start the Stage-2 download.
	 *
	 * Deliberately does not gate the server restart that follows it: the items are
	 * resolved lazily by whatever needs them, and a models download is far too long
	 * to hold Unreal Canvas behind. Silent no-op when nothing here needs downloading, or
	 * while a download already runs.
	 *
	 * @param RunnerVersionFolder Build whose Scripts/install-assets.py runs: the one
	 *        just installed, or the active one when the components banner recovers
	 *        missing components later.
	 * @param bAskedFor See PromptForAssetConsent.
	 */
	void BeginAssetInstall(
		const UE::UnrealCanvasBridge::FUnrealCanvasReleaseInfo& Manifest,
		const FString& RunnerVersionFolder,
		bool bAskedFor);

	/** Get the current version display text (or "Developer Mode" if in dev mode) */
	FText GetCurrentVersionText() const;

	/** Build version dropdown items */
	void BuildVersionOptions();

	/** Rebuild the options and refresh the combo only when the list actually changed,
	 *  since replacing the options closes an open dropdown. */
	void RefreshVersionOptionsIfChanged();

	/** Handle version picked from the shared dropdown helper. Atomically pins the version. */
	void OnVersionPicked(TSharedPtr<FUnrealCanvasVersionInfo> NewVersion);

	/** Handle refresh button click */
	FReply OnRefreshClicked();
	FReply OnApplyUpdateClicked();

	/**
	 * Enter or leave true display-filling fullscreen, driven by the web UI's
	 * F11 handler through `window.ue.<PageBindingName>.setfullscreen` (or, from older web
	 * builds, the legacy PageFullscreenSentinel console message).
	 *
	 * The editor's CEF browser renders off-screen (composited to a Slate
	 * texture, not a native child HWND), so reparenting the SWebBrowser widget
	 * between the dock slot and a borderless top-level SWindow preserves the
	 * live page + JS state — no reload, no lost canvas. Idempotent: a repeated
	 * `enabled` value with the window already in that state is a no-op.
	 */
	void SetFullscreen(bool bEnable);

	/** LEGACY: parse a `<PageFullscreenSentinel> {"enabled":bool}` console sentinel
	 *  and drive SetFullscreen on the game thread. Web builds that know about
	 *  `window.ue.<PageBindingName>` call SetFullscreen through the binding instead; this
	 *  stays so an older web build still gets fullscreen, and goes once no
	 *  published build emits the sentinel. Returns true if the message was the
	 *  fullscreen sentinel (so the caller suppresses log-forwarding). */
	bool HandleFullscreenSentinel(const FString& Message);

	/** Host binding handler: the page asked for a server restart. */
	void OnHostRestartRequested();

	TSharedPtr<SWebBrowser> WebBrowser;
	TSharedPtr<FUnrealCanvasSceneReview> SceneReview;
	TStrongObjectPtr<UUnrealCanvasSceneReviewBinding> SceneReviewBinding;
	/** Host container in the dock slot. Holds the SWebBrowser when windowed and
	 *  a "press F11 to restore" placeholder while the browser lives in the
	 *  fullscreen window, so the docked tab never shows a blank pane. */
	TSharedPtr<SBox> BrowserHost;
	/** Borderless topmost window that owns the SWebBrowser while fullscreen.
	 *  Null when windowed. */
	TSharedPtr<SWindow> FullscreenWindow;
	/** Hole-punch spike: receives per-frame rect updates from the web probe. */
	TStrongObjectPtr<UUnrealCanvasHolePunchBinding> HolePunchBinding;
	/** `window.ue.<PageBindingName>`: typed page->host requests (restart, fullscreen). */
	TStrongObjectPtr<UUnrealCanvasHostBinding> HostBinding;

	/** The OS paths of files dropped on the panel, for the page (`drop`). */
	TStrongObjectPtr<UUnrealCanvasDropBinding> DropBinding;
	TSharedPtr<STextBlock> CurrentVersionTextBlock;
	TSharedPtr<SComboBox<TSharedPtr<FUnrealCanvasVersionInfo>>> VersionComboBox;

	/** Version options for dropdown (owned pointers to avoid lifetime issues) */
	TArray<TSharedPtr<FUnrealCanvasVersionInfo>> VersionOptions;

	/** Handle to server state-changed delegate (for unregistering on destruction) */
	FDelegateHandle OnServerStateChangedHandle;

	/** Handle for the module's install-finished delegate. */
	FDelegateHandle OnInstallFinishedHandle;

	/** Handle for the module's components-download-finished delegate. */
	FDelegateHandle OnAssetInstallFinishedHandle;

	/** Handle for the module's remote-versions-changed delegate. */
	FDelegateHandle OnRemoteVersionsChangedHandle;

	/** True while the bootstrap is running, so the poll timer paints progress. */
	bool bInstalling = false;

	/** Set when an install attempt fails, cleared when the user starts another.
	 *  Without it, ShowErrorState re-asks the module what to do, gets
	 *  InstallRequired (nothing was installed, because the install just failed),
	 *  and paints the install card again — so a user whose zip is missing clicks
	 *  Install and lands back on the same button with no explanation. */
	bool bInstallAttemptFailed = false;

	/** Version of the newer Perforce build the banner offers, empty when there is none. */
	FString OfferedUpdateVersion;

	/** The offered version the user dismissed in this panel. A later release, or the
	 *  panel opened again, offers itself again. */
	FString DismissedUpdateVersion;

	/** Some of the release's optional components are missing on disk. */
	bool bComponentsOffered = false;

	/** The components banner was dismissed in this panel. */
	bool bComponentsDismissed = false;

	/** Folder of a release picked from the version dropdown before it was installed,
	 *  empty otherwise. It is pinned only once its install succeeds, so a failed or
	 *  abandoned install never leaves a pin on a folder that does not exist. */
	FString PendingReleasePick;

	/** Indicates that the panel is actively being refreshed */
	bool bIsRefreshing = false;

	/** Active-timer handle for the readiness poll loop. Valid while polling. */
	TSharedPtr<FActiveTimerHandle> PollTimerHandle;

	/** Bumped by EnterWaitingState so an in-flight readiness probe from a prior
	 *  waiting session (e.g. a server restart changed the URL) is discarded on
	 *  completion instead of loading a stale URL. */
	uint64 PollGeneration = 0;

	/** True once a readiness probe has confirmed the server is serving. */
	bool bServerReady = false;

	/** Guards against overlapping readiness probes when one is slow. */
	bool bPollInFlight = false;
};
