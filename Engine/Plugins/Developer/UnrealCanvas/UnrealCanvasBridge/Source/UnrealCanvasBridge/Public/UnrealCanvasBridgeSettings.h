// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "UnrealCanvasBridgeSettings.generated.h"

class UMovieGraphConfig;

UENUM()
enum class EUnrealCanvasVersionSelectionMode : uint8
{
	Latest UMETA(DisplayName="Latest (any kind, by commit date)"),
	Pinned UMETA(DisplayName="Pinned to a specific version"),
};

UENUM()
enum class EUnrealCanvasBuildSource : uint8
{
	Artifactory UMETA(DisplayName="Artifactory (download builds)"),
	LocalPaths UMETA(DisplayName="Local paths (Builds Search Paths)"),
	Releases UMETA(DisplayName="Unreal Canvas releases (offer updates)"),
};

/**
 * Per-project editor settings for the UnrealCanvasBridge plugin.
 * Accessible via Edit > Editor Preferences > Plugins > Unreal Canvas Bridge.
 */
UCLASS(Config=EditorPerProjectUserSettings, meta=(DisplayName="Unreal Canvas Bridge"))
class UNREALCANVASBRIDGE_API UUnrealCanvasBridgeSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UUnrealCanvasBridgeSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/** Get the first builds path that exists on disk, or empty string if none exist.
	 *  Retained for callers that only need a single path; new code should prefer
	 *  GetValidBuildsPaths so versions from every reachable folder are listed. */
	FString GetFirstValidBuildsPath() const;

	/** Return every configured builds path that currently exists on disk, in the
	 *  same order they appear in BuildsSearchPaths, plus the install root when the
	 *  list leaves it out. Used by version discovery to aggregate builds across the
	 *  install root, shared folders, and any local test folders. */
	TArray<FString> GetValidBuildsPaths() const;

	/**
	 * GetValidBuildsPaths for a given list and install root.
	 *
	 * The install root is where the Perforce release is extracted, so it is always
	 * searched: a list edited without it would leave the installed build unfound and
	 * the server with nothing to launch. Appended rather than put first, so a list
	 * that orders its folders keeps that order. Checks the filesystem.
	 */
	static TArray<FString> GetValidBuildsPaths(const TArray<FString>& SearchPaths, const FString& InstallRoot);

	virtual void PostInitProperties() override;

	/** Return the first AIModels search path that exists on disk, or empty
	 *  string if none exist. The plugin passes this to the server via
	 *  --ai-models-root so the server's model-dir hints (SAM2, DepthAnything,
	 *  VGGT, LangSAM, DexiNed, pose-fit) all derive from the same root. Mirrors
	 *  GetFirstValidBuildsPath; same first-existing-wins precedence. */
	FString GetFirstValidAIModelsPath() const;

	/** The folders version discovery scans for GetEffectiveBuildSource(). Local paths:
	 *  GetValidBuildsPaths(). A build server: the install root alone, even before it
	 *  exists, since downloaded builds land there and a share's builds would let a
	 *  stale mount build outrank the newest one on the server. */
	TArray<FString> GetDiscoveryBuildsPaths() const;

	/** The URL of the build server GetEffectiveBuildSource() selects (Artifactory Server URL or
	 *  the public release store), trimmed and without trailing slashes. The public store's URL is
	 *  ExternalNames::PublicReleaseStoreUrl and is not a setting, so no config can point an editor
	 *  at another store. Empty when
	 *  that is Local paths or the result is not an https:// URL, which means
	 *  this editor makes no request to a build server. */
	FString GetEffectiveStoreUrl() const;

	/** True when builds come from a build server. A server source without a usable URL acts as Local paths,
	 *  which scans the install root and offers the build in this plugin's Binaries/. */
	bool UsesRemoteBuilds() const { return !GetEffectiveStoreUrl().IsEmpty(); }

	/** The Build Source an engine starts with. An internal build runs the builds in its folders and
	 *  contacts no server. Any other engine lists the public releases, which is how its users are
	 *  offered an update between engine releases. */
	static EUnrealCanvasBuildSource GetDefaultBuildSource(bool bInternalBuild)
	{
		return bInternalBuild ? EUnrealCanvasBuildSource::LocalPaths : EUnrealCanvasBuildSource::Releases;
	}

	/** The Build Source in force for a saved BuildSource. An internal build uses the saved one. Any other
	 *  engine uses its default whatever was saved: a project first opened with an earlier engine has Local
	 *  paths in its config, and no config may send an editor to a server other than the public release store. */
	static EUnrealCanvasBuildSource ResolveBuildSource(bool bInternalBuild, EUnrealCanvasBuildSource SavedBuildSource)
	{
		return bInternalBuild ? SavedBuildSource : GetDefaultBuildSource(bInternalBuild);
	}

	/** ResolveBuildSource for this engine and BuildSource. Read this, not BuildSource, to decide behavior. */
	EUnrealCanvasBuildSource GetEffectiveBuildSource() const;

	/** True when the editor downloads builds from the build server on its own: Artifactory, which fetches
	 *  the newest build in Latest mode and a pin that is not installed. False for Unreal Canvas releases,
	 *  where the server in this plugin's Binaries/ is the one that installs and updates on its own, and a
	 *  listed release is offered and downloaded only when the user accepts it. */
	bool DownloadsBuildsAutomatically() const { return GetEffectiveBuildSource() == EUnrealCanvasBuildSource::Artifactory && UsesRemoteBuilds(); }
	/**
	 * When enabled, the Unreal Canvas panel shows a toolbar with the current version and a switcher,
	 * which is also where a Perforce release that is not installed yet can be picked. When
	 * disabled, the panel is full-screen Unreal Canvas canvas. Takes effect immediately. The default
	 * follows the release line (see the constructor): on for the Eap line, off elsewhere.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Display", meta=(DisplayName="Show Version Toolbar in Panel"))
	bool bShowVersionToolbar = false;

	/**
	 * When enabled (default), a Unreal Canvas button is added to the Level Editor toolbar
	 * that opens the Unreal Canvas panel. Disabling hides the button; the panel can still
	 * be opened from Tools > Unreal Canvas. Takes effect immediately.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Display", meta=(DisplayName="Show Unreal Canvas Toolbar Button"))
	bool bShowToolbarButton = true;

	/**
	 * Where Unreal Canvas server builds come from. The default is Local paths on an internal
	 * engine build and Unreal Canvas releases on any other, which ignores this setting
	 * (GetEffectiveBuildSource). Local paths lists the
	 * folders in Builds Search Paths, offers to install the build in this plugin's Binaries/,
	 * and never contacts a server. Artifactory lists the builds on Artifactory Server URL,
	 * downloads the one you pick (in Latest mode, the newest one) into your user folder and
	 * runs it from there. Unreal Canvas releases runs the build in this plugin's Binaries/ and
	 * lists the public releases; a newer one is offered, and is
	 * downloaded only when you accept it or pick it.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Version Management", meta=(DisplayName="Build Source"))
	EUnrealCanvasBuildSource BuildSource = EUnrealCanvasBuildSource::LocalPaths;

	/**
	 * Root of the Artifactory repository builds are downloaded from; its index.json
	 * lists them. Only plain anonymous file reads are made, so no credentials are
	 * needed or sent. Empty by default: set it to the repository you deploy builds to.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Version Management",
		meta=(DisplayName="Artifactory Server URL", EditCondition="BuildSource == EUnrealCanvasBuildSource::Artifactory"))
	FString ArtifactoryServerUrl;

	/**
	 * Search paths for folders containing versioned Unreal Canvas server builds. Used only
	 * when Build Source is Local paths.
	 * Versions are discovered across **every** path that exists on disk; duplicates
	 * (same folder name) are deduplicated with the earliest path winning.
	 *
	 * Defaults, in order: the local install folder written by the Perforce
	 * installer, then nothing else. Append a UNC path here to add a
	 * shared build folder. The local install folder is searched even when removed
	 * from this list.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Version Management",
		meta=(DisplayName="Builds Search Paths", EditCondition="BuildSource == EUnrealCanvasBuildSource::LocalPaths"))
	TArray<FString> BuildsSearchPaths;

	/**
	 * True once the migration in PostInitProperties has run AND been persisted, so the
	 * install root is inserted once rather than on every launch, which would silently
	 * undo a user's deliberate removal of it in Editor Preferences.
	 */
	UPROPERTY(Config)
	bool bBuildsSearchPathsMigrated = false;

	/**
	 * Search paths for the AI models tree (SAM2/, DepthAnything/, DexiNed/, VGGT/,
	 * LangSAM/, pose-fit/). The first path that exists on disk is passed to
	 * the server via --ai-models-root; per-model subpaths are derived by
	 * convention server-side (see src/routes/config.rs in the server crate).
	 *
	 * Leave this list empty (or point to a missing path) to fall back to the
	 * server's own resolution chain (env var AIModelsRootEnvVar, then the
	 * default baked into the server).
	 */
	UPROPERTY(Config, EditAnywhere, Category="Model Management", meta=(DisplayName="AI Models Search Paths"))
	TArray<FString> AIModelsSearchPaths;

	/**
	 * How the active Unreal Canvas server version is chosen on startup and on Refresh.
	 * Default: Latest.
	 * Latest: newest build by git commit date (line 3 of the version file), falling
	 *         back to file mtime when the date is absent or for dirty builds.
	 * Pinned: use SelectedVersionFolder explicitly; falls back to Latest for the
	 *         current session if the pinned folder is missing/invalid.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Version Selection", meta=(DisplayName="Version Selection Mode"))
	EUnrealCanvasVersionSelectionMode VersionSelectionMode = EUnrealCanvasVersionSelectionMode::Latest;

	/**
	 * Opt in to preview builds: builds deployed with experimental functionality that
	 * may be unstable. When disabled (default), preview builds are not discovered at
	 * all, so they never appear in a version dropdown and are never launched. When
	 * enabled they are listed with a "(Preview)" tag and can be pinned; Latest still
	 * prefers a regular build and only falls back to a preview one when nothing else
	 * is available.
	 *
	 * On a stream whose builds arrive as Perforce releases (the Eap release line), it
	 * also covers builds that are not releases, such as every shared-folder build of the
	 * release branch: off, Unreal Canvas lists and runs only releases, which is what
	 * partners get; on, those builds are listed with an "(Unreleased)" tag and take
	 * part in Latest.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Version Selection", meta=(DisplayName="Show Preview and Unreleased Builds"))
	bool bShowPreviewBuilds = false;

	/**
	 * Skip launching a local server and point the embedded browser at DeveloperModeURL.
	 * See the description of `DeveloperModeURL` for details.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Version Management", meta=(DisplayName="Use Developer Mode"))
	bool bUseDeveloperMode;

	/**
	 * URL loaded in the embedded browser when bUseDeveloperMode is enabled.
	 *
	 * Default http://localhost:1420 corresponds to `npm run dev:all`
	 * (Vite HMR on 1420 + the server on 7777, cross-origin API calls).
	 *
	 * For the server without HMR (`npm run dev:server`/`npm run serve`),
	 * use http://localhost:7777.
	 *
	 * Accepts any URL, so remote dev machines (e.g. http://192.168.x.x:1420) work too.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Version Management", meta=(DisplayName="Developer Mode URL", EditCondition="bUseDeveloperMode"))
	FString DeveloperModeURL;

	/**
	 * Pinned version folder name (used when VersionSelectionMode == Pinned).
	 * In Latest mode this field is ignored at resolve time and is no longer
	 * auto-written by the module — it persists only as the user's explicit pin.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Version Selection",
		meta=(DisplayName="Pinned Version",
		      EditCondition="VersionSelectionMode == EUnrealCanvasVersionSelectionMode::Pinned"))
	FString SelectedVersionFolder;

	/**
	 * URL of the Unreal Canvas web server loaded in the embedded browser, determined by the plugin.
	 * In developer mode, mirrors DeveloperModeURL; otherwise, updated from the ephemeral port
	 * announced in the server's ready event (or the legacy 7777 fallback).
	 * To target a different server, enable Use Developer Mode and set Developer Mode URL.
	 */
	UPROPERTY(Config, VisibleAnywhere, Category="Server", meta=(DisplayName="Unreal Canvas Server URL (Current)"))
	FString UnrealCanvasServerURL;

	/**
	 * Serve MCP on a free port the OS picks instead of the configured Model Context Protocol port,
	 * which stays free for an editor that external MCP clients expect there. For an app whose MCP
	 * server only serves its own Unreal Canvas panel, such as UnrealCanvasApp. Has no effect while the Model
	 * Context Protocol plugin's Auto Start Server is on, because UnrealCanvasBridge keeps a server already
	 * running on the configured port. Ignored in developer mode and with -ModelContextProtocolPort=.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Server", meta=(DisplayName="Always Use a Free MCP Port", ConfigRestartRequired=true))
	bool bUseAnyFreeMCPPort = false;

	/**
	 * Per-user override of the project-wide Unreal Canvas project target
	 * (UUnrealCanvasProjectSettings.ProjectTarget). Empty = use the project default.
	 * The dropdown offers only targets discovered under Config/<SharedFolderName>/ —
	 * when the project declares a default there is deliberately no
	 * "developer mode" escape here.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Project", meta=(DisplayName="Project Target Override"))
	FString ProjectTargetOverride;

	/**
	 * SECURITY WARNING: exposes Blueprint reflection over this editor's MCP server —
	 * the tools behind Unreal Canvas's Blueprint Call node (ListBlueprintFunctions,
	 * GetBlueprintFunctionSignature, CallBlueprintFunction).
	 *
	 * This is the same class of capability as the editor's Python scripting toolset.
	 *
	 * While enabled, any client that can reach this editor's MCP port — Unreal Canvas
	 * graphs, AI assistants, or any other local MCP client — can invoke
	 * BlueprintCallable functions with the editor's full permissions. That is
	 * arbitrary editor scripting: functions exist that modify or delete assets,
	 * mutate the open level, execute console commands, and touch the filesystem.
	 *
	 * Leave this disabled unless you are actively using the Unreal Canvas Blueprint Call
	 * node and trust every process on this machine. Off by default; toggling takes
	 * effect immediately. This is separate from (and required in addition to) the
	 * Blueprint Call checkbox in Unreal Canvas's own Settings panel.
	 */
	UPROPERTY(Config, EditAnywhere, Category="Blueprint", meta=(DisplayName="Allow Blueprint Function Execution (Security Risk)"))
	bool bAllowBlueprintFunctionExecution = false;
	
	/** MRG graph preset used by the MRG Render node. */
	UPROPERTY(Config, EditAnywhere, NoClear, Category="Movie Render Graph", meta=(DisplayName="MRG Node Preset"))
	TSoftObjectPtr<UMovieGraphConfig> MrgPreset{ FSoftObjectPath(TEXT("/UnrealCanvasBridge/MRG/MrgNodePreset.MrgNodePreset")) };
};
