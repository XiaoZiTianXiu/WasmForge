// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Install/UnrealCanvasInstallDecision.h"

#include "Internationalization/Internationalization.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasVersionManager.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasInstall"

namespace UE::UnrealCanvasBridge
{
	// Both are normalised first because the install root comes from the platform and
	// discovery paths come from settings. The separator check matters: without it
	// "C:/Builds2/v1" reads as living under "C:/Builds", and a shared-folder build would be
	// misfiled as an installed one - which silently turns the silent tier into an update
	// banner for exactly the developers requirement 2 promises never to nag.
	bool IsUnderRoot(const FString& Path, const FString& Root)
	{
		if (Path.IsEmpty() || Root.IsEmpty())
		{
			return false;
		}
		FString NormalisedPath = Path;
		FString NormalisedRoot = Root;
		FPaths::NormalizeDirectoryName(NormalisedPath);
		FPaths::NormalizeDirectoryName(NormalisedRoot);

		if (NormalisedPath.Equals(NormalisedRoot, ESearchCase::IgnoreCase))
		{
			return true;
		}
		return NormalisedPath.StartsWith(NormalisedRoot + TEXT("/"), ESearchCase::IgnoreCase);
	}

	namespace
	{
		/** The launcher's compatibility gate, reused verbatim so this function and
		 *  LaunchServer can never disagree about what "compatible" means. */
		bool IsCompatible(const FString& ServerSemver)
		{
			using namespace UE::UnrealCanvasBridge::Private;
			return !ServerSemver.IsEmpty() && IsServerVersionSupported(ParseSemver(ServerSemver));
		}
	}

	EUnrealCanvasInstallAction DecideInstallAction(
		const TOptional<FUnrealCanvasReleaseInfo>& Manifest,
		const FUnrealCanvasInstallState& Installed,
		const TArray<FUnrealCanvasVersionInfo>& Discovered,
		const FString& ActiveVersionPath,
		const FString& InstallRoot,
		FText& OutReason)
	{
		OutReason = FText::GetEmpty();

		// No manifest means the plugin was synced without the Perforce delivery
		// payload. That is the pre-existing shared-folder-only world, not an error.
		if (!Manifest.IsSet())
		{
			return EUnrealCanvasInstallAction::None;
		}

		const FString PlatformKey = GetRunningPlatformKey();
		if (PlatformKey.IsEmpty() || Manifest->FindPlatform(PlatformKey) == nullptr)
		{
			OutReason = FText::Format(
				LOCTEXT("NoAssetForPlatform", "The Unreal Canvas release manifest has no build for this platform ({0})."),
				FText::FromString(PlatformKey.IsEmpty() ? TEXT("unsupported") : PlatformKey));
			return EUnrealCanvasInstallAction::None;
		}

		// Pre-flight: the launch gate would refuse this payload after extracting it,
		// so do not offer a 57 MB install that ends in a modal.
		if (!IsCompatible(Manifest->ServerVersion))
		{
			OutReason = FText::Format(
				LOCTEXT("ServerVersionOutOfStep",
					"The Unreal Canvas plugin supports server v{0}, but the server build included with "
					"it is v{1}.\n\nUpdate the plugin, then restart Unreal Editor."),
				FText::FromString(UE::UnrealCanvasBridge::Private::SupportedServerRangeString()),
				FText::FromString(Manifest->ServerVersion));
			return EUnrealCanvasInstallAction::None;
		}

		const bool bHaveCompatibleBuild = Discovered.ContainsByPredicate(
			[](const FUnrealCanvasVersionInfo& Version)
			{
				return IsCompatible(Version.UnrealCanvasServerVersion);
			});

		if (!bHaveCompatibleBuild)
		{
			return EUnrealCanvasInstallAction::InstallRequired;
		}

		// A build from a shared folder (or any non-install search path) is its own delivery
		// channel. Never interrupt it — the panel keeps a manual install action instead.
		if (!IsUnderRoot(ActiveVersionPath, InstallRoot))
		{
			return EUnrealCanvasInstallAction::None;
		}

		return Installed.IsInstalled(Manifest->Version)
			? EUnrealCanvasInstallAction::None
			: EUnrealCanvasInstallAction::UpdateAvailable;
	}

	bool TryMakeUninstalledReleaseOption(
		const TOptional<FUnrealCanvasReleaseInfo>& Manifest,
		const TArray<FUnrealCanvasVersionInfo>& Discovered,
		const FString& InstallRoot,
		bool bZipPresent,
		FUnrealCanvasVersionInfo& OutOption)
	{
		if (!Manifest.IsSet() || !bZipPresent || !IsCompatible(Manifest->ServerVersion))
		{
			return false;
		}

		// Installed already, so discovery lists it like any other build. A folder of the
		// same name elsewhere, such as on a shared folder, is not the installed one.
		const bool bInstalled = Discovered.ContainsByPredicate(
			[&Manifest, &InstallRoot](const FUnrealCanvasVersionInfo& Version)
			{
				return Version.FolderName == Manifest->Version && IsUnderRoot(Version.FolderPath, InstallRoot);
			});
		if (bInstalled)
		{
			return false;
		}

		OutOption = FUnrealCanvasVersionInfo();
		OutOption.FolderName = Manifest->Version;
		OutOption.Version = Manifest->Version;
		OutOption.UnrealCanvasServerVersion = Manifest->ServerVersion;
		// The manifest's commit_date is optional; without one the entry is listed undated.
		if (!FDateTime::ParseIso8601(*Manifest->CommitDate, OutOption.CommitTime))
		{
			OutOption.CommitTime = FDateTime();
		}
		OutOption.bNotInstalled = true;
		return true;
	}
}

#undef LOCTEXT_NAMESPACE
