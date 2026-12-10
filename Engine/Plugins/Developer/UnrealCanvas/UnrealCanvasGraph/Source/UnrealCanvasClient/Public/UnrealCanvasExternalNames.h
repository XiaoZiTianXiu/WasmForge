// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

/**
 * Names the Unreal Canvas plugins share with things outside them: the server, the web page,
 * the release pipeline that publishes builds, and folders on disk that other
 * tools and earlier installs already use. Each one has to match its counterpart exactly, so they
 * keep their original spelling until the counterpart is renamed too. Nothing else in these plugins
 * spells them out.
 */
namespace UE::UnrealCanvas::ExternalNames
{
	/** The server executable, without extension. Also the prefix of its release zips. */
	inline constexpr const TCHAR* ServerName = TEXT("unrealcanvas-server");

	/** The server executable on Windows. */
	inline constexpr const TCHAR* ServerExeName = TEXT("unrealcanvas-server.exe");

	/** The server's source folder, which kept its name when the binary was renamed. */
	inline constexpr const TCHAR* ServerCrateFolderName = TEXT("merlin-server");

	/** Release manifest the pipeline publishes next to the server zips, and ships in Binaries/. */
	inline constexpr const TCHAR* ReleaseManifestName = TEXT("merlin-release.json");

	/** The public release store: index.json and one manifest per release, served as plain files. */
	inline constexpr const TCHAR* PublicReleaseStoreUrl = TEXT("https://raw.githubusercontent.com/EpicGames/UnrealCanvas/main");

	/** Version stamp inside every server build folder. */
	inline constexpr const TCHAR* VersionFileName = TEXT("merlin-version.txt");

	/** Script in Binaries/ that extracts a server zip; its own markers live in the script. */
	inline constexpr const TCHAR* BootstrapScriptName = TEXT("unrealcanvas-bootstrap.py");

	/** Install state and lock written to the install root. Older installs already have them. */
	inline constexpr const TCHAR* InstallStateFileName = TEXT(".merlin-install.json");
	inline constexpr const TCHAR* InstallLockFileName = TEXT(".merlin-install.lock");

	/** Per-item markers for Stage-2 assets, under each asset root. */
	inline constexpr const TCHAR* AssetMarkerFolderName = TEXT(".merlin-assets");

	/** Line prefix the bootstrap script prints for progress. */
	inline constexpr const TCHAR* InstallProgressTag = TEXT("[UNREALCANVAS-INSTALL]");

	/** The progress tag install-assets.py still emits in server builds made before it took InstallProgressTag. Read, never written. */
	inline constexpr const TCHAR* LegacyInstallProgressTag = TEXT("[MERLIN-INSTALL]");

	/** Prefix of a structured event line on the server's stdout. Servers before 0.20.0 print another, which is why that is the MIN server version. */
	inline constexpr const TCHAR* ServerEventSentinel = TEXT("[[UNREALCANVAS]] ");

	/** Name the page reaches the host binding under: window.ue.<name>. */
	inline constexpr const TCHAR* PageBindingName = TEXT("merlin");

	/** Console-message prefixes and DOM event names the page uses. */
	inline constexpr const TCHAR* PageFullscreenSentinel = TEXT("[[MERLIN_FULLSCREEN]] ");
	inline constexpr const TCHAR* PageSceneReviewPrefix = TEXT("MERLIN_SCENE_REVIEW:");
	inline constexpr const TCHAR* PageNativeReviewEvent = TEXT("merlin-native-review");

	/** Environment variables the server reads. */
	inline constexpr const TCHAR* AIModelsRootEnvVar = TEXT("MERLIN_AIMODELS_ROOT");

	/** Telemetry field the server sends, and the attribute name analytics stores it under. */
	inline constexpr const TCHAR* TelemetrySessionIdField = TEXT("merlinSessionId");
	inline constexpr const TCHAR* TelemetrySessionIdAttribute = TEXT("MerlinSessionId");

	/** The desktop app's identifier, which names its data folder on macOS. */
	inline constexpr const TCHAR* DesktopAppId = TEXT("com.epicgames.unrealcanvas");

	/**
	 * Folder name used by every on-disk location the plugin shares: the per-user install and asset roots
	 * (<UserSettingsDir>/<name>), the editor registry (<UserSettingsDir>/UnrealEngine/<name>/Editors),
	 * and project targets (<ProjectDir>/Config/<name>/<Target>/project.json).
	 */
	inline constexpr const TCHAR* SharedFolderName = TEXT("UnrealCanvas");

	/** Project content root that generated assets are written under. */
	inline constexpr const TCHAR* GeneratedContentRoot = TEXT("/Game/UnrealCanvas");

	/**
	 * Mount of the shared conversion cache, with and without its slashes. Other clients address the
	 * same entries by these paths, and existing projects already hold assets under it.
	 */
	inline constexpr const TCHAR* ConversionCacheMountRoot = TEXT("/MerlinCache/");
	inline constexpr const TCHAR* ConversionCacheMountName = TEXT("MerlinCache");

	/** Marker files inside a conversion-cache entry on disk, which other clients also read and write. */
	inline constexpr const TCHAR* ConversionCacheAliveFileName = TEXT(".merlin-alive");
	inline constexpr const TCHAR* ConversionCacheClaimFileName = TEXT(".merlin-claim");

	/** Infix the server puts in the file names of the smaller variants it writes: <stem>-<dim>.<tag>.<ext>. */
	inline constexpr const TCHAR* MipVariantTag = TEXT("merlinmip");

	/** Folders the desktop app keeps under its data folder (see DesktopAppId). */
	inline constexpr const TCHAR* AppDataUploadsFolderName = TEXT("merlin-uploads");
	inline constexpr const TCHAR* AppDataCacheFolderName = TEXT("merlin-cache");
	inline constexpr const TCHAR* AppDataWorkflowsFolderName = TEXT("merlin-workflows");

	/** Keys file in the project's Intermediate/ that the server hands to the web page. */
	inline constexpr const TCHAR* KeysFileName = TEXT("MerlinKeys.json");
}
