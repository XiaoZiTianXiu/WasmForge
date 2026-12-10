// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor/AssetReferenceFilter.h"
#include "AssetRegistry/AssetData.h"

IAssetReferenceFilter::FOnIsCrossPluginReferenceAllowed IAssetReferenceFilter::OnIsCrossPluginReferenceAllowedDelegate;

bool IAssetReferenceFilter::IsCrossPluginReferenceAllowed(const FAssetData& ReferencingAssetData, const FAssetData& ReferencedAssetData)
{
	return OnIsCrossPluginReferenceAllowedDelegate.IsBound() ? OnIsCrossPluginReferenceAllowedDelegate.Execute(ReferencingAssetData, ReferencedAssetData) : false;
}