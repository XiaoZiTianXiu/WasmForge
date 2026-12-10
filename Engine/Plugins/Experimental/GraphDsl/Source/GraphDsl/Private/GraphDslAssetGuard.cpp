// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/GraphDslAssetGuard.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/World.h"
#include "GraphDsl/GraphDslErrorCodes.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectGlobals.h"

namespace UE::GraphDsl
{
	namespace
	{
		// Whether PackageName holds a map, judged by its file on disk first, so an unfinished registry scan can't hide one.
		bool IsMapPackage(const FName PackageName)
		{
			FString Filename;
			if (FPackageName::DoesPackageExist(PackageName.ToString(), &Filename)
				&& FPaths::GetExtension(Filename, /*bIncludeDot*/ true) == FPackageName::GetMapPackageExtension())
			{
				return true;
			}
			TArray<FAssetData> Assets;
			IAssetRegistry::GetChecked().GetAssetsByPackageName(PackageName, Assets, /*bIncludeOnlyOnDiskAssets*/ true);
			return Assets.ContainsByPredicate([](const FAssetData& Asset)
			{
				return Asset.AssetClassPath == UWorld::StaticClass()->GetClassPathName() || (Asset.PackageFlags & PKG_ContainsMap) != 0;
			});
		}

		/** Whether loading ObjectPath, once redirects are applied, loads the package it names: the object is
		 *  not in memory and its package is absent or only partly loaded, and the path is a sub-object or a map. */
		bool WouldLoadUnopenedPackage(const FSoftObjectPath& ObjectPath)
		{
			const UObject* Resident = ObjectPath.GetAssetFName().IsNone() ? nullptr : ObjectPath.ResolveObject();
			if (Resident && !Resident->IsA<UObjectRedirector>())
			{
				return false;
			}
			const UPackage* Package = FindPackage(nullptr, *ObjectPath.GetLongPackageName());
			if (Package && Package->IsFullyLoaded())
			{
				return false;
			}
			return !ObjectPath.GetSubPathString().IsEmpty() || IsMapPackage(ObjectPath.GetLongPackageFName());
		}

		FGraphDslError MakeNotLoadedError(const FString& AssetPath, const FSoftObjectPath& Target, bool bRedirected)
		{
			const FString Message = bRedirected
				? FString::Printf(TEXT("'%s' redirects to '%s', which is inside %s, which isn't loaded; open %s in the editor first."),
					*AssetPath, *Target.ToString(), *Target.GetLongPackageName(), *Target.GetLongPackageName())
				: FString::Printf(TEXT("'%s' is inside %s, which isn't loaded; open it in the editor first."),
					*AssetPath, *Target.GetLongPackageName());
			return FGraphDslError::Make(ErrorCodes::AssetPackageNotLoaded, EGraphDslErrorKind::BadArgs, Message);
		}
	}

	TOptional<FGraphDslError> CheckAssetLoadOpensNoPackage(const FString& AssetPath)
	{
		if (AssetPath.IsEmpty())
		{
			return {};
		}
		// An object path is held in names, and building a name this long is fatal.
		if (AssetPath.Len() >= NAME_SIZE)
		{
			return FGraphDslError::Make(ErrorCodes::AssetLoadFailed, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("'%s...' is %d characters long; an asset path can hold at most %d. Spell it as /Path/To/Package.AssetName."),
				*AssetPath.Left(40), AssetPath.Len(), NAME_SIZE - 1));
		}
		const FSoftObjectPath ObjectPath(AssetPath);
		if (ObjectPath.IsNull())
		{
			return FGraphDslError::Make(ErrorCodes::AssetLoadFailed, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("'%s' is not an object path; spell it as /Path/To/Package.AssetName."), *AssetPath));
		}
		if (WouldLoadUnopenedPackage(ObjectPath))
		{
			return MakeNotLoadedError(AssetPath, ObjectPath, /*bRedirected*/ false);
		}

		// The loader applies core redirects, then follows redirector objects; check where they lead.
		FSoftObjectPath Redirected = ObjectPath;
		Redirected.FixupCoreRedirects();
		if (Redirected.GetAssetFName().IsNone())
		{
			// A package-only path loads the package's same-named asset.
			Redirected = FSoftObjectPath(FTopLevelAssetPath(Redirected.GetLongPackageFName(),
				FName(FPackageName::GetShortName(Redirected.GetLongPackageName()))));
		}
		Redirected = IAssetRegistry::GetChecked().GetRedirectedObjectPath(Redirected);
		if (Redirected != ObjectPath && WouldLoadUnopenedPackage(Redirected))
		{
			return MakeNotLoadedError(AssetPath, Redirected, /*bRedirected*/ true);
		}
		return {};
	}
}
