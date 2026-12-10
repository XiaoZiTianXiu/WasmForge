// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FPrimitiveSceneProxy;

/** A data struct that contains parameters for performing the UV light card render pass */
struct FDisplayClusterShaderParameters_UVLightCards
{
	/** A list of primitive scene proxies to render */
	TArray<FPrimitiveSceneProxy*> PrimitivesToRender;

	/** The size of the plane in world units to project the UV space onto */
	float ProjectionPlaneSize = 200.0f;
};
