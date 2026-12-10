// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "ToolsetRegistryEditor/Module.h"

#include "Containers/Ticker.h"
#include "CoreGlobals.h"
#include "Delegates/IDelegateInstance.h"
#include "HAL/FileManager.h"
#include "JsonObjectConverter.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreMiscDefines.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "UObject/ICookInfo.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#include "ToolsetRegistry/Module.h"
#include "ToolsetRegistry/ModuleManifestBaker.h"
#include "ToolsetRegistry/ToolsetManifestPaths.h"
#include "ToolsetRegistry/ToolsetRegistryManifest.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

#define LOCTEXT_NAMESPACE "FToolsetRegistryEditorModule"

namespace UE::ToolsetRegistry::Private
{
	static FDelegateHandle GModifyCookHandle;
	static FDelegateHandle GCookFinishedHandle;
	static TSet<FName> GRuntimeToolsetModules;
	static bool bRuntimeToolsetModulesSnapshotTaken = false;

	TArray<FName> SnapshotRuntimeToolsetModulesForCook()
	{
		bRuntimeToolsetModulesSnapshotTaken = true;
		TArray<FName> ModuleNames = GRuntimeToolsetModules.Array();
		ModuleNames.Sort(FNameLexicalLess());
		return ModuleNames;
	}

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
	// Absolute so the logged path can be passed to a client as -ToolsetDevManifestDir, which
	// resolves relative paths against its own working directory.
	static FString GetDevManifestDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ToolsetDevManifests")));
	}

	// Writes ModuleName's baked manifest to the dev manifest dir for -ToolsetDevManifestDir.
	static void ExportDevManifestForModule(FName ModuleName)
	{
		// Skip during cook and other headless runs: the dev manifest is an iteration aid for
		// an interactive developer, and writing during a cook would race the cooker's file I/O.
		if (IsRunningCommandlet() || !GIsEditor)
		{
			return;
		}

		UToolsetRegistryManifest* Manifest =
			UE::ToolsetRegistry::BakeManifestForModule(ModuleName, GetTransientPackage());
		if (!Manifest)
		{
			return;
		}

		const FString FilePath = FPaths::Combine(GetDevManifestDir(), ModuleName.ToString() + TEXT(".json"));
		FString JsonText;
		FJsonObjectConverter::UStructToJsonObjectString(UToolsetRegistryManifest::StaticClass(), Manifest, JsonText);
		const int32 ToolsetCount = Manifest->Toolsets.Num();
		// The baker marks its result standalone for the cooker; this copy is only serialized.
		Manifest->ClearFlags(RF_Standalone | RF_Public);
		if (!FFileHelper::SaveStringToFile(JsonText, *FilePath))
		{
			UE_LOGF(LogToolsetRegistry, Warning,
				"Failed to write dev manifest for '%ls' to '%ls'", *ModuleName.ToString(), *FilePath);
			return;
		}

		UE_LOGF(LogToolsetRegistry, Display,
			"Wrote dev manifest for '%ls' to '%ls' (%d toolsets)",
			*ModuleName.ToString(), *FilePath, ToolsetCount);
	}

	static TSet<FName> GPendingDevManifestModules;
	static FTSTicker::FDelegateHandle GDevManifestExportHandle;

	// A module registers its toolsets one at a time, usually from one StartupModule, so the export
	// waits a tick to bake each module once with all of its toolsets.
	static void QueueDevManifestExport(FName ModuleName)
	{
		if (IsRunningCommandlet() || !GIsEditor)
		{
			return;
		}

		GPendingDevManifestModules.Add(ModuleName);
		if (GDevManifestExportHandle.IsValid())
		{
			return;
		}

		GDevManifestExportHandle = FTSTicker::GetCoreTicker().AddTicker(TEXT("ToolsetDevManifestExport"), 0.0f,
			[](float)
			{
				GDevManifestExportHandle.Reset();
				TSet<FName> ModuleNames;
				Swap(ModuleNames, GPendingDevManifestModules);
				for (const FName PendingModuleName : ModuleNames)
				{
					ExportDevManifestForModule(PendingModuleName);
				}
				return false;
			});
	}

	static void CancelDevManifestExports()
	{
		if (GDevManifestExportHandle.IsValid())
		{
			FTSTicker::RemoveTicker(GDevManifestExportHandle);
			GDevManifestExportHandle.Reset();
		}
		GPendingDevManifestModules.Reset();
	}

	// Files from an earlier session may describe stale code, so each module rewrites its own
	// when it registers a runtime toolset this session.
	static void DeleteDevManifests()
	{
		if (IsRunningCommandlet() || !GIsEditor)
		{
			return;
		}
		IFileManager::Get().DeleteDirectory(*GetDevManifestDir(), /*RequireExists=*/false, /*Tree=*/true);
	}
#endif

	void OnRuntimeToolsetModuleRegistered(FName ModuleName)
	{
		if (bRuntimeToolsetModulesSnapshotTaken && !GRuntimeToolsetModules.Contains(ModuleName))
		{
			UE_LOGF(LogToolsetRegistry, Error,
				"Module '%ls' registered a toolset with AIRuntimeCallable tools after this cook generated its toolset "
				"manifests, so its toolsets will not register at cooked runtime. Load the module before the cook starts.",
				*ModuleName.ToString());
		}
		GRuntimeToolsetModules.Add(ModuleName);

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
		QueueDevManifestExport(ModuleName);
#endif
	}
}


namespace UE::ToolsetRegistry::Private
{
	// UToolsetRegistrySettings used to declare config=EditorPerProjectUserSettings. It now uses config=Game
	// so the settings are checked in and honored at cooked runtime. Any existing values in the old file
	// are silently ignored -- warn once at startup so downstream projects know to migrate.
	static void WarnOnStaleUserSettingsSection()
	{
		static const TCHAR* StaleSection = TEXT("/Script/ToolsetRegistry.ToolsetRegistrySettings");
		bool bHasEntries = false;
		GConfig->ForEachValueInSection(StaleSection, GEditorPerProjectIni,
			[&bHasEntries](FName /*Key*/, const FString& /*Value*/)
			{
				bHasEntries = true;
			});

		if (bHasEntries)
		{
			UE_LOGF(LogToolsetRegistry, Warning,
				"Found stale [%ls] section in %ls. UToolsetRegistrySettings now uses "
				"config=Game -- move this section to Config/DefaultGame.ini or the values will be ignored.",
				StaleSection, *GEditorPerProjectIni);
		}
	}
}


/*virtual*/ void FToolsetRegistryEditorModule::StartupModule()
{
	UE::ToolsetRegistry::Private::WarnOnStaleUserSettingsSection();

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
	// Runs before SetRuntimeToolsetModuleCallback, which replays modules that registered runtime
	// toolsets earlier and so writes their dev manifests.
	UE::ToolsetRegistry::Private::DeleteDevManifests();
#endif

	UE::ToolsetRegistry::SetRuntimeToolsetModuleCallback(&UE::ToolsetRegistry::Private::OnRuntimeToolsetModuleRegistered);

	// The shared seed's splitter emits a manifest for every module that registered a runtime toolset.
	UE::ToolsetRegistry::Private::GModifyCookHandle = UE::Cook::FDelegates::ModifyCook.AddLambda(
		[](UE::Cook::ICookInfo& CookInfo, TArray<UE::Cook::FPackageCookRule>& InOutRules)
		{
			UE::Cook::FPackageCookRule Rule;
			Rule.PackageName = FName(UE::ToolsetRegistry::SeedPackageName);
			Rule.InstigatorName = TEXT("ToolsetRegistry");
			Rule.CookRule = UE::Cook::EPackageCookRule::AddToCook;
			InOutRules.Add(MoveTemp(Rule));
		});

	// Cooks can run inside an editor session, which keeps loading modules afterwards.
	UE::ToolsetRegistry::Private::GCookFinishedHandle = UE::Cook::FDelegates::CookFinished.AddLambda(
		[](UE::Cook::ICookInfo& CookInfo)
		{
			UE::ToolsetRegistry::Private::bRuntimeToolsetModulesSnapshotTaken = false;
		});
}


/*virtual*/ void FToolsetRegistryEditorModule::ShutdownModule()
{
	UE::Cook::FDelegates::ModifyCook.Remove(UE::ToolsetRegistry::Private::GModifyCookHandle);
	UE::ToolsetRegistry::Private::GModifyCookHandle.Reset();
	UE::Cook::FDelegates::CookFinished.Remove(UE::ToolsetRegistry::Private::GCookFinishedHandle);
	UE::ToolsetRegistry::Private::GCookFinishedHandle.Reset();

	UE::ToolsetRegistry::SetRuntimeToolsetModuleCallback({});
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
	UE::ToolsetRegistry::Private::CancelDevManifestExports();
#endif
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FToolsetRegistryEditorModule, ToolsetRegistryEditor);
DEFINE_LOG_CATEGORY(LogToolsetRegistryEditor);
