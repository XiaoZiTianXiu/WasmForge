// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetStatusAssetDataInfoProvider.h"

#include "AssetRegistry/AssetData.h"
#include "Misc/PackageName.h"
#include "UObject/UObjectGlobals.h"

UPackage* FAssetStatusAssetDataInfoProvider::FindPackage() const
{
	return FindObjectSafe<UPackage>(NULL, *FNameBuilder(AssetData.PackageName), EFindObjectFlags::ExactClass);
}

FString FAssetStatusAssetDataInfoProvider::TryGetFilename() const
{
	FString OutFileName;
	const FString* PackageExtension = AssetData.HasAnyPackageFlags(PKG_ContainsMap) ? &FPackageName::GetMapPackageExtension() : &FPackageName::GetAssetPackageExtension();
	FPackageName::TryConvertLongPackageNameToFilename(AssetData.PackageName.ToString(), OutFileName, *PackageExtension);
	return OutFileName;
}

FAssetData FAssetStatusAssetDataInfoProvider::TryGetAssetData() const
{
	return AssetData.IsValid() ? AssetData : FAssetData();
}
