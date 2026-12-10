// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCharacterCandidateFilter.h"

#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Blueprint/BlueprintSupport.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Modules/ModuleManager.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "Misc/PackageName.h"
#include "UObject/Class.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectGlobals.h"

namespace UE::AnimGenOffline
{
	static const UClass* FindNativeParent(const FAssetData& Asset)
	{
		FString NativeParentPath;
		Asset.GetTagValue(FBlueprintTags::NativeParentClassPath, NativeParentPath);
		return FindObject<UClass>(nullptr, *FPackageName::ExportTextPathToObjectPath(NativeParentPath));
	}

	FAnimGenOfflineCharacterCandidateFilter::FAnimGenOfflineCharacterCandidateFilter()
	{
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		AssetAddedHandle = Registry.OnAssetAdded().AddRaw(this, &FAnimGenOfflineCharacterCandidateFilter::InvalidateForAsset);
		AssetRemovedHandle = Registry.OnAssetRemoved().AddRaw(this, &FAnimGenOfflineCharacterCandidateFilter::InvalidateForAsset);
		AssetUpdatedHandle = Registry.OnAssetUpdatedOnDisk().AddRaw(this, &FAnimGenOfflineCharacterCandidateFilter::InvalidateForAsset);
		AssetRenamedHandle = Registry.OnAssetRenamed().AddLambda([this](const FAssetData& Asset, const FString& OldPath)
		{
			InvalidateForAsset(Asset);
		});
		FilesLoadedHandle = Registry.OnFilesLoaded().AddLambda([this]()
		{
			bDirty = true;
		});
	}

	FAnimGenOfflineCharacterCandidateFilter::~FAnimGenOfflineCharacterCandidateFilter()
	{
		FAssetRegistryModule* Module = FModuleManager::GetModulePtr<FAssetRegistryModule>("AssetRegistry");
		if (!Module)
		{
			return;
		}
		IAssetRegistry& Registry = Module->Get();
		Registry.OnAssetAdded().Remove(AssetAddedHandle);
		Registry.OnAssetRemoved().Remove(AssetRemovedHandle);
		Registry.OnAssetUpdatedOnDisk().Remove(AssetUpdatedHandle);
		Registry.OnAssetRenamed().Remove(AssetRenamedHandle);
		Registry.OnFilesLoaded().Remove(FilesLoadedHandle);
	}

	void FAnimGenOfflineCharacterCandidateFilter::InvalidateForAsset(const FAssetData& Asset)
	{
		const UClass* AssetClass = Asset.GetClass(EResolveClass::No);
		if ((AssetClass && (AssetClass->IsChildOf(UBlueprint::StaticClass()) || AssetClass->IsChildOf(USkeletalMesh::StaticClass()))) ||
			Asset.TagsAndValues.Contains(FBlueprintTags::GeneratedClassPath))
		{
			bDirty = true;
		}
	}

	void FAnimGenOfflineCharacterCandidateFilter::RebuildIfNeeded(IAssetRegistry& AssetRegistry)
	{
		if (bDirty)
		{
			Rebuild(AssetRegistry);
			bDirty = false;
		}
	}

	void FAnimGenOfflineCharacterCandidateFilter::Rebuild(IAssetRegistry& AssetRegistry)
	{
		FARFilter BlueprintFilter;
		BlueprintFilter.ClassPaths.Add(UBlueprint::StaticClass()->GetClassPathName());
		BlueprintFilter.bRecursiveClasses = true;
		BlueprintFilter.bIncludeOnlyOnDiskAssets = true;
		TArray<FAssetData> Blueprints;
		AssetRegistry.GetAssets(BlueprintFilter, Blueprints);
		TSet<FName> BlueprintPackages;
		BlueprintPackages.Reserve(Blueprints.Num());
		TSet<FName> SeedPackages;
		for (const FAssetData& Blueprint : Blueprints)
		{
			BlueprintPackages.Add(Blueprint.PackageName);
			const UClass* NativeParent = FindNativeParent(Blueprint);
			if (NativeParent && NativeParent->IsChildOf(ACharacter::StaticClass()))
			{
				SeedPackages.Add(Blueprint.PackageName);
			}
		}
		FARFilter MeshFilter;
		MeshFilter.ClassPaths.Add(USkeletalMesh::StaticClass()->GetClassPathName());
		MeshFilter.bRecursiveClasses = true;
		MeshFilter.bIncludeOnlyOnDiskAssets = true;
		TArray<FAssetData> Meshes;
		AssetRegistry.GetAssets(MeshFilter, Meshes);
		SeedPackages.Reserve(SeedPackages.Num() + Meshes.Num());
		for (const FAssetData& Mesh : Meshes)
		{
			SeedPackages.Add(Mesh.PackageName);
		}
		LikelyPackages = FindLikelyPackages(BlueprintPackages, SeedPackages, [&AssetRegistry](FName PackageName, TArray<FName>& OutReferencers)
		{
			AssetRegistry.GetReferencers(PackageName, OutReferencers, UE::AssetRegistry::EDependencyCategory::Package);
		});
	}

	bool FAnimGenOfflineCharacterCandidateFilter::IsActorBlueprint(const FAssetData& Asset) const
	{
		const UClass* NativeParent = FindNativeParent(Asset);
		return !NativeParent || NativeParent->IsChildOf(AActor::StaticClass());
	}

	bool FAnimGenOfflineCharacterCandidateFilter::IsLikelyCharacter(const FAssetData& Asset) const
	{
		if (!IsActorBlueprint(Asset))
		{
			return false;
		}
		const UClass* NativeParent = FindNativeParent(Asset);
		return LikelyPackages.Contains(Asset.PackageName) || (NativeParent && NativeParent->IsChildOf(ACharacter::StaticClass()));
	}

	TSet<FName> FAnimGenOfflineCharacterCandidateFilter::FindLikelyPackages(
		const TSet<FName>& BlueprintPackages,
		const TSet<FName>& SeedPackages,
		TFunctionRef<void(FName, TArray<FName>&)> GetReferencers)
	{
		TSet<FName> Candidates;
		Candidates.Reserve(BlueprintPackages.Num());
		for (FName SeedPackage : SeedPackages)
		{
			if (BlueprintPackages.Contains(SeedPackage))
			{
				Candidates.Add(SeedPackage);
			}
		}
		TArray<FName> PendingPackages = SeedPackages.Array();
		PendingPackages.Reserve(SeedPackages.Num() + BlueprintPackages.Num());
		TArray<FName> Referencers;
		Referencers.Reserve(32);
		for (int32 PackageIndex = 0; PackageIndex < PendingPackages.Num(); ++PackageIndex)
		{
			Referencers.Reset();
			GetReferencers(PendingPackages[PackageIndex], Referencers);
			for (FName Referencer : Referencers)
			{
				if (BlueprintPackages.Contains(Referencer) && !Candidates.Contains(Referencer))
				{
					Candidates.Add(Referencer);
					PendingPackages.Add(Referencer);
				}
			}
		}
		return Candidates;
	}
}
