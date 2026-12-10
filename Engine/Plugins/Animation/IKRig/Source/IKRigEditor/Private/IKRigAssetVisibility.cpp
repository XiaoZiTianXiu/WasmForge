// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IKRigAssetVisibility.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/SkeletalMesh.h"
#include "IAssetTools.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Retargeter/IKRetargeter.h"
#include "Rig/IKRigDefinition.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"

namespace UE::IKRigEditor::Private
{
	bool IsAssetVisible(const FAssetData& InAsset)
	{
		if (!InAsset.IsValid() || InAsset.PackageName == GetTransientPackage()->GetFName())
		{
			return true;
		}
		return IAssetTools::Get().IsAssetVisible(InAsset);
	}

	bool IsAssetVisible(const UObject* InAsset)
	{
		if (!InAsset || InAsset->GetPackage() == GetTransientPackage())
		{
			return true;
		}

		// a subobject is judged by the asset that owns it, whose class is the one the class permissions name
		const UObject* OwningAsset = InAsset;
		while (OwningAsset->GetOuter() && !OwningAsset->GetOuter()->IsA<UPackage>())
		{
			OwningAsset = OwningAsset->GetOuter();
		}
		return IsAssetVisible(FAssetData(OwningAsset));
	}

	bool IsAssetVisible(const FSoftObjectPath& InAsset)
	{
		if (InAsset.IsNull())
		{
			return true;
		}

		IAssetRegistry* AssetRegistry = IAssetRegistry::Get();

		// a path through a redirector reads the asset it redirects to, so both must be visible
		const FSoftObjectPath AssetPath = InAsset.GetWithoutSubPath();
		if (AssetRegistry)
		{
			const FSoftObjectPath RedirectedPath = AssetRegistry->GetRedirectedObjectPath(AssetPath);
			if (RedirectedPath.IsValid() && RedirectedPath != AssetPath && !IsAssetVisible(RedirectedPath))
			{
				return false;
			}
		}

		// a loaded asset is judged as it is
		if (const UObject* LoadedAsset = InAsset.ResolveObject())
		{
			return IsAssetVisible(LoadedAsset);
		}

		// otherwise by what the asset registry knows of it, without loading it
		if (AssetRegistry)
		{
			const FAssetData RegisteredAsset = AssetRegistry->GetAssetByObjectPath(AssetPath);
			if (RegisteredAsset.IsValid())
			{
				return IsAssetVisible(RegisteredAsset);
			}
		}

		// and with no asset there, by its folder, the check IAssetTools::IsAssetVisible makes that needs no asset class
		const FString PackageName = AssetPath.GetLongPackageName();
		if (PackageName == GetTransientPackage()->GetName())
		{
			return true;
		}
		IAssetTools& AssetTools = IAssetTools::Get();
		return AssetTools.GetFolderPermissionList()->PassesStartsWithFilter(FPackageName::GetLongPackagePath(PackageName));
	}

	TArray<FString> GetHiddenAssets(TConstArrayView<FAssetData> InAssets)
	{
		TArray<FString> Hidden;
		for (const FAssetData& Asset : InAssets)
		{
			if (!IsAssetVisible(Asset))
			{
				Hidden.AddUnique(Asset.GetObjectPathString());
			}
		}
		return Hidden;
	}

	TArray<FString> GetHiddenRetargetAssets(const UIKRetargeter* InRetargeter, const USkeletalMesh* InSourceMesh, const USkeletalMesh* InTargetMesh)
	{
		TArray<FString> Hidden;
		auto AddIfHidden = [&Hidden](const FSoftObjectPath& InAsset)
		{
			if (!IsAssetVisible(InAsset))
			{
				Hidden.AddUnique(InAsset.ToString());
			}
		};

		// a hidden retargeter is not read any further, so its IK Rigs and their meshes are not reported
		if (InRetargeter && !IsAssetVisible(InRetargeter))
		{
			Hidden.Add(InRetargeter->GetPathName());
			InRetargeter = nullptr;
		}
		for (const ERetargetSourceOrTarget SourceOrTarget : { ERetargetSourceOrTarget::Source, ERetargetSourceOrTarget::Target })
		{
			const USkeletalMesh* Mesh = SourceOrTarget == ERetargetSourceOrTarget::Source ? InSourceMesh : InTargetMesh;
			if (Mesh)
			{
				AddIfHidden(FSoftObjectPath(Mesh));
			}
			if (!InRetargeter)
			{
				continue;
			}

			// the retargeter holds its IK Rigs by hard reference, so they are loaded with it
			const UIKRigDefinition* IKRig = InRetargeter->GetIKRig(SourceOrTarget);
			if (!IKRig)
			{
				continue;
			}
			if (!IsAssetVisible(IKRig))
			{
				Hidden.AddUnique(IKRig->GetPathName());
			}
			else if (!Mesh)
			{
				AddIfHidden(IKRig->PreviewSkeletalMesh.ToSoftObjectPath());
			}
		}
		return Hidden;
	}

	FString GetHiddenAssetsReason(TConstArrayView<FString> InHiddenAssetPaths)
	{
		return FString::Printf(TEXT("Cannot use %s: %s not available."),
			*FString::Join(InHiddenAssetPaths, TEXT(", ")), InHiddenAssetPaths.Num() == 1 ? TEXT("the asset is") : TEXT("the assets are"));
	}
}
