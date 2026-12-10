// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * Lightweight struct used to list the MIP levels of rendered assets.
 */
struct FRenderedTextureStats
{
	int32 MaxMipLevelShown;
	FString TextureGroup;
};
