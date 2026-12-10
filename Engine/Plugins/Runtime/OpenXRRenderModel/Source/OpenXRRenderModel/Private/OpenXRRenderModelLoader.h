// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "OpenXRRenderModelExt.h"
#include "OpenXRRenderModelPfns.h"

// Caller owns both handles. Spec destroy order: xrDestroySpace before xrDestroyRenderModelEXT
// (destroying the handle invalidates derived spaces).
struct FOpenXRRenderModelAsset
{
	TArray<uint8>    Gltf;
	XrUuid           CacheId     = {};
	XrSpace          ModelSpace  = XR_NULL_HANDLE;
	XrRenderModelEXT ModelHandle = XR_NULL_HANDLE;
	FString          DebugName;
};

class FOpenXRRenderModelLoader
{
public:
	explicit FOpenXRRenderModelLoader(const FOpenXRRenderModelPfns& InPfns)
		: Pfns(InPfns) {}

	// Partial success: returns XR_SUCCESS with OutAssets populated as long as at least one
	// candidate loaded. A hard error is only returned when every candidate failed transiently.
	XrResult ResolveAndLoadGltfsForDevice(
		XrSession Session, XrPath InteractionProfile, XrPath DevicePath,
		TArray<FOpenXRRenderModelAsset>& OutAssets) const;

private:
	const FOpenXRRenderModelPfns& Pfns;
};
