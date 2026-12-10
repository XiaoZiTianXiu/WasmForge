// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Install/UnrealCanvasInstallState.h"
#include "Install/UnrealCanvasReleaseManifest.h"

struct FUnrealCanvasVersionInfo;

namespace UE::UnrealCanvasBridge
{
	/** What, if anything, the panel should offer the user. */
	enum class EUnrealCanvasInstallAction : uint8
	{
		/** Say nothing. Either there is no Perforce channel, the user already has a
		 *  working build from elsewhere, or the payload is not launchable. */
		None,

		/** Dismissible banner: the user is on an installed build and a newer one is published. */
		UpdateAvailable,

		/** Blocking card: no compatible build is reachable, so Unreal Canvas cannot run. */
		InstallRequired,
	};

	/**
	 * Decide which install prompt tier applies. Pure — no filesystem, no editor.
	 *
	 * @param Manifest                Parsed release manifest, unset when absent.
	 * @param Installed               Machine-wide install/consent bookkeeping.
	 * @param Discovered              Every build version discovery found, across all search paths.
	 * @param ActiveVersionPath       Folder path of the build currently resolved, empty when none.
	 * @param InstallRoot             GetInstallRoot(); used to tell an installed build from a shared-folder one.
	 * @param OutReason               Set when the answer is None *because* something is wrong.
	 *
	 * Version compatibility is resolved internally through the module's
	 * ParseSemver + IsServerVersionSupported, so this function and the launcher
	 * gate can never disagree about what "compatible" means.
	 */
	UNREALCANVASBRIDGE_API EUnrealCanvasInstallAction DecideInstallAction(
		const TOptional<FUnrealCanvasReleaseInfo>& Manifest,
		const FUnrealCanvasInstallState& Installed,
		const TArray<FUnrealCanvasVersionInfo>& Discovered,
		const FString& ActiveVersionPath,
		const FString& InstallRoot,
		FText& OutReason);

	/** True when Path is Root or lives under it, ignoring case and separator style. The
	 *  one test for whether a build folder is an installed one (Root = GetInstallRoot()). */
	UNREALCANVASBRIDGE_API bool IsUnderRoot(const FString& Path, const FString& Root);

	/**
	 * The Perforce release as a version-list entry, flagged bNotInstalled, when it is
	 * not installed yet and an install would be accepted. With a shared-folder build
	 * running, DecideInstallAction offers nothing, so the panel's version dropdown
	 * lists this entry and installs the release when it is picked. Pure.
	 *
	 * @param bZipPresent  Whether the release's zip for this platform is in the workspace.
	 * @return False when there is no manifest or zip, the release is outside the
	 *         supported range or release line, or it is already installed.
	 */
	UNREALCANVASBRIDGE_API bool TryMakeUninstalledReleaseOption(
		const TOptional<FUnrealCanvasReleaseInfo>& Manifest,
		const TArray<FUnrealCanvasVersionInfo>& Discovered,
		const FString& InstallRoot,
		bool bZipPresent,
		FUnrealCanvasVersionInfo& OutOption);
}
