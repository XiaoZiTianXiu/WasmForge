// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#include "UAFAssetTraceInfo.generated.h"

// Traced state for a node whose only interesting debug state is which asset it is playing. Its details
// customization just names the asset, leaving the value side of the row empty, so nodes with no debug
// widget of their own can trace this rather than a bespoke struct (see FUAFSequenceTraceInfo for one
// that draws a playback timeline).
//
// A property referenced by UAF_TRACE_ASSETINFO has to be a struct: the asset info track draws its rows
// from the referenced struct's details customization, and skips values of any other type.
USTRUCT()
struct FUAFAssetTraceInfo
{
	GENERATED_BODY()

	FUAFAssetTraceInfo() = default;
	explicit FUAFAssetTraceInfo(const UObject* InAsset)
		: Asset(InAsset)
	{
	}

	UPROPERTY(VisibleAnywhere, Category = Properties)
	TWeakObjectPtr<const UObject> Asset;
};
