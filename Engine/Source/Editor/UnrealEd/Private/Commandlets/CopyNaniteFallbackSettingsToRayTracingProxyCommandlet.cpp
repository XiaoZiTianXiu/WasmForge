// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Commandlets/CopyNaniteFallbackSettingsToRayTracingProxyCommandlet.h"
#include "Modules/ModuleManager.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/AssetData.h"
#include "FileHelpers.h"
#include "Engine/StaticMesh.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CopyNaniteFallbackSettingsToRayTracingProxyCommandlet)

DEFINE_LOG_CATEGORY_STATIC(LogCopyNaniteFallbackSettingsToRayTracingProxy, Log, All);

UCopyNaniteFallbackSettingsToRayTracingProxyCommandlet::UCopyNaniteFallbackSettingsToRayTracingProxyCommandlet(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

int32 UCopyNaniteFallbackSettingsToRayTracingProxyCommandlet::Main(const FString& Params)
{
	TArray<FString> Tokens;
	TArray<FString> Switches;
	TMap<FString, FString> ParamVals;
	UCommandlet::ParseCommandLine(*Params, Tokens, Switches, ParamVals);

	// Display help
	if (Switches.Contains("help"))
	{
		UE_LOGF(LogCopyNaniteFallbackSettingsToRayTracingProxy, Display, "CopyNaniteFallbackSettingsToRayTracingProxy");
		UE_LOGF(LogCopyNaniteFallbackSettingsToRayTracingProxy, Display, "This commandlet will copy non default Nanite Fallback Settings to the Ray Tracing Proxy Settings.");
		return 0;
	}

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

	UE_LOGF(LogCopyNaniteFallbackSettingsToRayTracingProxy, Display, "Searching for static meshes within the project...");

	AssetRegistry.SearchAllAssets(true);

	TArray<FAssetData> StaticMeshAssets;
	AssetRegistry.GetAssetsByClass(UStaticMesh::StaticClass()->GetClassPathName(), StaticMeshAssets, true);

	UE_LOGF(LogCopyNaniteFallbackSettingsToRayTracingProxy, Display, "Found %d static meshes", StaticMeshAssets.Num());

	int32 Count = 0;

	for (const FAssetData& AssetData : StaticMeshAssets)
	{
		if (UStaticMesh* StaticMesh = Cast<UStaticMesh>(AssetData.GetAsset()))
		{
			if (StaticMesh->GetNaniteSettings().FallbackTarget != ENaniteFallbackTarget::Auto && StaticMesh->GetRayTracingProxySettings().FallbackTarget == ENaniteFallbackTarget::Auto)
			{
				StaticMesh->GetRayTracingProxySettings().FallbackTarget = StaticMesh->GetNaniteSettings().FallbackTarget;
				StaticMesh->GetRayTracingProxySettings().FallbackPercentTriangles = StaticMesh->GetNaniteSettings().FallbackPercentTriangles;
				StaticMesh->GetRayTracingProxySettings().FallbackRelativeError = StaticMesh->GetNaniteSettings().FallbackRelativeError;

				StaticMesh->MarkPackageDirty();

				if ((++Count % 100) == 0)
				{
					UEditorLoadingAndSavingUtils::SaveDirtyPackages(/*bSaveMaps=*/false, /*bSaveAssets=*/true);
					CollectGarbage(RF_NoFlags, true);
				}
			}
		}
	}

	UEditorLoadingAndSavingUtils::SaveDirtyPackages(/*bSaveMaps=*/false, /*bSaveAssets=*/true);
	CollectGarbage(RF_NoFlags, true);

	UE_LOGF(LogCopyNaniteFallbackSettingsToRayTracingProxy, Display, "Done");

	return 0;
}

