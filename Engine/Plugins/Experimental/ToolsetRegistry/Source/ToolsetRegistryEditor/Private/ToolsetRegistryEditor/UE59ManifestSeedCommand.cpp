// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// UE 5.9: writes /ToolsetRegistry/ToolsetManifestSeed with this engine's package versions. UE6's saved seed
// does not load in 5.9 (a newer custom version), so 5.9 ships a seed saved by its own editor. 5.9-only file.

#include "HAL/IConsoleManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ToolsetRegistryEditor/Module.h"
#include "ToolsetRegistry/ToolsetManifestSeed.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace UE::ToolsetRegistry::UE59
{
	static void SaveManifestSeed()
	{
		static const TCHAR* PackageName = TEXT("/ToolsetRegistry/ToolsetManifestSeed");
		if (FindObject<UToolsetManifestSeed>(nullptr, TEXT("/ToolsetRegistry/ToolsetManifestSeed.ToolsetManifestSeed")))
		{
			UE_LOGF(LogToolsetRegistryEditor, Display, "ToolsetManifestSeed already exists in memory; nothing to do.");
			return;
		}
		UPackage* Package = CreatePackage(PackageName);
		UToolsetManifestSeed* Seed = NewObject<UToolsetManifestSeed>(Package, TEXT("ToolsetManifestSeed"), RF_Public | RF_Standalone);
		Package->MarkPackageDirty();
		const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.Error = GWarn; // a failed save is logged, not fatal
		const bool bSaved = UPackage::SavePackage(Package, Seed, *Filename, SaveArgs);
		UE_LOGF(LogToolsetRegistryEditor, Display, "UE59: %ls ToolsetManifestSeed to '%ls'.", bSaved ? TEXT("saved") : TEXT("FAILED to save"), *FPaths::ConvertRelativePathToFull(Filename));
	}

	static FAutoConsoleCommand SaveManifestSeedCommand(
		TEXT("ToolsetRegistry.UE59.SaveManifestSeed"),
		TEXT("Writes /ToolsetRegistry/ToolsetManifestSeed (an empty UToolsetManifestSeed) with this engine's package versions."),
		FConsoleCommandDelegate::CreateStatic(&SaveManifestSeed));
}
