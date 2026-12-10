// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "TraitCore/TraitSharedData.h"

#include "BlendSmootherPerBoneTraitData.generated.h"

/** An additive trait that smoothly blends with per-bone weights. */
USTRUCT(meta = (DisplayName = "Blend Smoother Per Bone Core", ShowTooltip=true))
struct FAnimNextBlendSmootherPerBoneCoreTraitSharedData : public FAnimNextTraitSharedData
{
	GENERATED_BODY()
};