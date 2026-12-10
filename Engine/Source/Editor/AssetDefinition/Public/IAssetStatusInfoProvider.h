// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetRegistry/AssetData.h"
#include "Containers/UnrealString.h"

class UPackage;

class IAssetStatusInfoProvider
{
public:
	virtual ~IAssetStatusInfoProvider() = default;

	/** Try to find the Package without loading it, if the package is not loaded it will return nullptr */
	virtual UPackage* FindPackage() const = 0;

	/** Try to get the filename, return empty otherwise */
	virtual FString TryGetFilename() const = 0;

	/** Try to get the AssetData, return an empty FAssetData otherwise */
	virtual FAssetData TryGetAssetData() const = 0;
};
