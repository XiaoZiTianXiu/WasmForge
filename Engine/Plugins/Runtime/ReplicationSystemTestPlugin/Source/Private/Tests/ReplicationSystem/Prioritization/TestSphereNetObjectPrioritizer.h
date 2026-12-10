// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Iris/ReplicationSystem/Prioritization/SphereNetObjectPrioritizer.h"
#include "TestSphereNetObjectPrioritizer.generated.h"

UCLASS()
class USphereNetObjectPrioritizerForTest : public USphereNetObjectPrioritizer
{
	GENERATED_BODY()

public:
	USphereNetObjectPrioritizerForTest();

	struct FPrioritizeParams
	{
		UE::Net::FReplicationView View;
		TArrayView<const FVector> InPositions;
		TArrayView<float> OutPriorities;
	};

	// Method for testing purposes.
	void PrioritizeWithParams(FPrioritizeParams& Params);

	const USphereNetObjectPrioritizerConfig* GetConfig() const
	{
		return Config.Get();
	}
};
