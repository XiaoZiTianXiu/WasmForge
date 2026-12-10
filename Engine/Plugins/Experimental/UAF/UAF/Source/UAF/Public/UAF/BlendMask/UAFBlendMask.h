// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "UAFBlendMask.generated.h"

namespace UE::UAF
{
	class FValueBundle;
}

// An asset to define what parts to include in a blend when layering.
UCLASS(Abstract, MinimalAPI)
class UUAFBlendMask : public UObject
{
	GENERATED_BODY()
	
public:
	virtual void PopulateWeightsBundle(UE::UAF::FValueBundle& PerValueWeights) const PURE_VIRTUAL(UUAFBlendMask::PopulateWeightsBundle, );
};