// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGGenerateLandscapeTextures.h"

#include "PCGGenerateGrassMaps.generated.h"

UCLASS(MinimalAPI, BlueprintType, Deprecated, meta = (DeprecationMessage = "Deprecated 5.7. Use UPCGGenerateLandscapeTexturesSettings instead."))
class UDEPRECATED_PCGGenerateGrassMapsSettings : public UPCGGenerateLandscapeTexturesSettings
{
	GENERATED_BODY()
};
