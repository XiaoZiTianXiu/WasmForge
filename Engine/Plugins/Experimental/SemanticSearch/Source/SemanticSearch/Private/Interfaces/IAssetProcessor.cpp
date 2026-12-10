// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Interfaces/IAssetProcessor.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"

namespace UE::SemanticSearch
{

bool IAssetProcessor::CanLoadAsset(const FAssetData& InAsset, FString& OutError) const
{
	// Root asset's class must be resolvable.
	if (!FindObject<UClass>(nullptr, *InAsset.AssetClassPath.ToString()))
	{
		OutError = FString::Printf(
			TEXT("Slow path: asset %s rejected — class %s could not be resolved (module/plugin likely not loaded)"),
			*InAsset.GetObjectPathString(),
			*InAsset.AssetClassPath.ToString());
		return false;
	}

	// Walk transitive hard package dependencies. Any dep package that's missing on disk OR
	// contains assets whose class can't be resolved would make LoadObject either return null or
	// fatally assert in FLinkerLoad::Preload. Reject up-front.
	IAssetRegistry& AR = IAssetRegistry::GetChecked();
	using namespace UE::AssetRegistry;

	TSet<FName> Visited;
	TArray<FName> Frontier;
	const FName RootPkg = InAsset.PackageName;
	Visited.Add(RootPkg);
	Frontier.Add(RootPkg);

	while (!Frontier.IsEmpty())
	{
		const FName Cur = Frontier.Pop(EAllowShrinking::No);
		const FName PackageName = Cur;

		TArray<FName> Deps;
		AR.GetDependencies(PackageName, Deps, EDependencyCategory::Package, EDependencyQuery::Hard);

		for (const FName DepName : Deps)
		{
			bool bAlready = false;
			Visited.Add(DepName, &bAlready);
			if (bAlready)
			{
				continue;
			}

			const FString DepStr = DepName.ToString();
			// Code modules (`/Script/...`) aren't on-disk packages — skip.
			if (DepStr.StartsWith(TEXT("/Script/")))
			{
				continue;
			}

			if (!FPackageName::DoesPackageExist(DepStr))
			{
				OutError = FString::Printf(
					TEXT("Slow path: asset %s rejected — transitive dependency package %s missing on disk"),
					*InAsset.GetObjectPathString(), *DepStr);
				return false;
			}

			TArray<FAssetData> DepAssets;
			AR.GetAssetsByPackageName(DepName, DepAssets);
			for (const FAssetData& Dep : DepAssets)
			{
				if (!FindObject<UClass>(nullptr, *Dep.AssetClassPath.ToString()))
				{
					OutError = FString::Printf(
						TEXT("Slow path: asset %s rejected — transitive dependency %s has unresolved class %s"),
						*InAsset.GetObjectPathString(),
						*Dep.GetObjectPathString(),
						*Dep.AssetClassPath.ToString());
					return false;
				}
			}

			Frontier.Add(DepName);
		}
	}

	return true;
}

bool IAssetProcessor::GenerateAssetHash(const FAssetData& Asset, FMemoryHasherBlake3& InHasher) const
{
	IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
	if (!AssetRegistry)
	{
		return false;
	}

	if (Asset.HasAnyPackageFlags(PKG_Cooked))
	{
		return false;
	}

	FAssetPackageData AssetPackageData;
	if (IAssetRegistry::GetChecked().TryGetAssetPackageData(Asset.PackageName, AssetPackageData) != AssetRegistry::EExists::Exists)
	{
		return false;
	}

	constexpr FGuid DerivedDataGuid = FGuid(0x47702F04, 0x21B445B6, 0x96DE9103, 0xC16D689E);
 
	// Safe we know the hasher won't modify it
	InHasher << const_cast<FGuid&>(DerivedDataGuid);

	FName PackageName(Asset.PackageName);
	InHasher << PackageName;

	FName AssetName(Asset.AssetName);
	InHasher << AssetName;

	FIoHash PackageHash = AssetPackageData.GetPackageSavedHash();
	InHasher << PackageHash;

	int32 Revision = GetRevision();
	InHasher << Revision;

	return true;
}

}
