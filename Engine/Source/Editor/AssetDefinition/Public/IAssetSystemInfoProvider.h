// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"

struct FAssetDisplayInfo;

class IAssetSystemInfoProvider
{
public:
	virtual ~IAssetSystemInfoProvider() = default;

	/** Populate the OutAssetDisplayInfo with the information of the Asset like the Path/Size etc... */
	virtual void PopulateAssetInfo(TArray<FAssetDisplayInfo>& OutAssetDisplayInfo) const = 0;
};
