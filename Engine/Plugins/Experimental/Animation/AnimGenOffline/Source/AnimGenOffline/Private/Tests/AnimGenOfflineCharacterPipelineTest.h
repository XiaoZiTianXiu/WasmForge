// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "AnimGenOfflineCharacterPipelineTest.generated.h"

UCLASS(Hidden, Transient)
class UAnimGenOfflinePipelineTestGenerator : public UAnimGenOfflineRegressionGenerator
{
	GENERATED_BODY()

public:
	virtual FName GetEffectorBoneName(EAnimGenOfflineEffector Effector) const override
	{
		return Effector == EAnimGenOfflineEffector::Hips ? FName("pelvis") : NAME_None;
	}
};
