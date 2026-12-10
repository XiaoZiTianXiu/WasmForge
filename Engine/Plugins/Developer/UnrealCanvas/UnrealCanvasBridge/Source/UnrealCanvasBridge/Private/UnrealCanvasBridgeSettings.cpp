// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBridgeSettings.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeModule.h"
#include "Modules/ModuleManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "UnrealCanvasSettingsVisibility.h"
#include "Install/UnrealCanvasInstallState.h"

UUnrealCanvasBridgeSettings::UUnrealCanvasBridgeSettings()
{
	BuildsSearchPaths.Add(UE::UnrealCanvasBridge::GetInstallRoot());

	// The toolbar holds the version dropdown. On the Eap release line that is where the
	// Perforce release is picked or installed; elsewhere Latest needs no picking, so the
	// panel stays full canvas.
	bShowVersionToolbar = UE::UnrealCanvasBridge::Private::UNREALCANVAS_SERVER_RELEASE_LINE
		== UE::UnrealCanvasBridge::Private::EUnrealCanvasServerReleaseLine::Eap;

	bUseDeveloperMode = false;
	DeveloperModeURL = TEXT("http://localhost:1420");
	// SelectedVersionFolder is empty by default and only used when VersionSelectionMode == Pinned.
	UnrealCanvasServerURL = TEXT("http://localhost:7777");
	// Not this engine's default: the value is saved to the project's user settings, and an internal engine opening the
	// project later reads it back. A public engine uses the release store whatever this holds (GetEffectiveBuildSource).
	BuildSource = EUnrealCanvasBuildSource::LocalPaths;
}

void UUnrealCanvasBridgeSettings::PostInitProperties()
{
	Super::PostInitProperties();

	// Everything here runs EXACTLY ONCE PER (USER, PROJECT), guarded by a persisted
	// flag. Not once per user: this class is Config=EditorPerProjectUserSettings, so
	// bBuildsSearchPathsMigrated lands in that project's
	// Saved/Config/EditorPerProjectUserSettings.ini and carries no information about
	// any other project. Opening a second project runs the migration again against
	// that project's own ini — including re-inserting the install root at index 0, so
	// a user who deliberately removed it in one project still gets it in the next.
	// That is per-project settings behaving normally, not the guard failing; do not
	// build machine-wide assumptions on this flag.
	//
	// Re-inserting the install root on every launch would silently undo a deliberate removal.
	if (bBuildsSearchPathsMigrated)
	{
		return;
	}

	const FString InstallRoot = UE::UnrealCanvasBridge::GetInstallRoot();
	if (!InstallRoot.IsEmpty() && !BuildsSearchPaths.Contains(InstallRoot))
	{
		BuildsSearchPaths.Insert(InstallRoot, 0);
	}

	bBuildsSearchPathsMigrated = true;
	SaveConfig();
}

#if WITH_EDITOR
void UUnrealCanvasBridgeSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Restart the server when the developer-mode toggle or URL changes, since that swaps
	// between launching a local server and pointing the browser at an external one.
	// Re-resolve when the version selection mode changes so Latest / Pinned switches
	// actually take effect without an editor restart.
	if (PropertyChangedEvent.Property)
	{
		const FName PropertyName = PropertyChangedEvent.Property->GetFName();
		FUnrealCanvasBridgeModule* Module = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>("UnrealCanvasBridge");
		if (!Module)
		{
			return;
		}

		if (PropertyName == GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, bUseDeveloperMode) ||
			PropertyName == GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, DeveloperModeURL) ||
			PropertyName == GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, ProjectTargetOverride))
		{
			// Developer mode switches the build server off; leaving it re-reads the list
			// before the restart resolves a build from it.
			if (PropertyName == GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, bUseDeveloperMode))
			{
				Module->RefreshRemoteCatalog(/*bUserInitiated=*/true);
			}
			Module->RestartServer();
		}
		else if (PropertyName == GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, VersionSelectionMode) ||
			PropertyName == GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, bShowPreviewBuilds))
		{
			// The preview toggle changes which builds discovery keeps, so it needs the
			// same rescan; opting out while pinned to a preview build falls back to Latest.
			Module->RefreshAndResolve();
		}
		else if (PropertyName == GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, BuildSource) ||
			PropertyName == GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, ArtifactoryServerUrl))
		{
			// Either one changes which folders discovery scans and which server, if any,
			// the catalog reads, so the list is rebuilt from scratch.
			Module->HandleBuildSourceChanged();
		}
		else if (PropertyName == GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, bShowToolbarButton))
		{
			Module->RefreshToolbarButton();
		}
		else if (PropertyName == GET_MEMBER_NAME_CHECKED(UUnrealCanvasBridgeSettings, bAllowBlueprintFunctionExecution))
		{
			// Add or remove the Blueprint reflection tools from the MCP listing
			// immediately, so the opt-in doesn't require an editor restart.
			Module->RegisterTools();
		}
	}
}
#endif

FString UUnrealCanvasBridgeSettings::GetFirstValidBuildsPath() const
{
	const TArray<FString> Paths = GetValidBuildsPaths();
	return Paths.Num() > 0 ? Paths[0] : FString();
}

TArray<FString> UUnrealCanvasBridgeSettings::GetValidBuildsPaths() const
{
	return GetValidBuildsPaths(BuildsSearchPaths, UE::UnrealCanvasBridge::GetInstallRoot());
}

TArray<FString> UUnrealCanvasBridgeSettings::GetValidBuildsPaths(const TArray<FString>& SearchPaths, const FString& InstallRoot)
{
	TArray<FString> Result;
	Result.Reserve(SearchPaths.Num() + 1);
	for (const FString& Path : SearchPaths)
	{
		if (FPaths::DirectoryExists(Path))
		{
			Result.Add(Path);
		}
	}

	const bool bListed = SearchPaths.ContainsByPredicate([&InstallRoot](const FString& Path)
	{
		return FPaths::IsSamePath(Path, InstallRoot);
	});
	if (!bListed && !InstallRoot.IsEmpty() && FPaths::DirectoryExists(InstallRoot))
	{
		Result.Add(InstallRoot);
	}
	return Result;
}

FString UUnrealCanvasBridgeSettings::GetFirstValidAIModelsPath() const
{
	for (const FString& Path : AIModelsSearchPaths)
	{
		if (FPaths::DirectoryExists(Path))
		{
			return Path;
		}
	}
	return FString();
}

TArray<FString> UUnrealCanvasBridgeSettings::GetDiscoveryBuildsPaths() const
{
	if (UsesRemoteBuilds())
	{
		return { UE::UnrealCanvasBridge::GetInstallRoot() };
	}
	return GetValidBuildsPaths();
}

EUnrealCanvasBuildSource UUnrealCanvasBridgeSettings::GetEffectiveBuildSource() const
{
	return ResolveBuildSource(UE::UnrealCanvasBridge::ListsAllBuildSettings(), BuildSource);
}

FString UUnrealCanvasBridgeSettings::GetEffectiveStoreUrl() const
{
	FString Url;
	switch (GetEffectiveBuildSource())
	{
	case EUnrealCanvasBuildSource::Artifactory:
		Url = ArtifactoryServerUrl.TrimStartAndEnd();
		break;
	case EUnrealCanvasBuildSource::Releases:
		Url = UE::UnrealCanvas::ExternalNames::PublicReleaseStoreUrl;
		break;
	case EUnrealCanvasBuildSource::LocalPaths:
		return FString();
	}

	while (Url.EndsWith(TEXT("/")))
	{
		Url.LeftChopInline(1, EAllowShrinking::No);
	}
	return Url.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase) ? Url : FString();
}
