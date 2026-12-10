// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RendererInterface.h"
#include "ScreenPass.h"

class FViewInfo;
struct FMinimalSceneTextures;

#if !UE_BUILD_SHIPPING
	#define DEBUG_ALPHA_CHANNEL 1
#else
	#define DEBUG_ALPHA_CHANNEL 0
#endif

#if DEBUG_ALPHA_CHANNEL

bool ShouldMakeDistantGeometryTranslucent();

FRDGTextureMSAA MakeDistanceGeometryTranslucent(
	FRDGBuilder& GraphBuilder,
	TArrayView<const FViewInfo> Views,
	FMinimalSceneTextures SceneTextures);

#endif // DEBUG_ALPHA_CHANNEL
