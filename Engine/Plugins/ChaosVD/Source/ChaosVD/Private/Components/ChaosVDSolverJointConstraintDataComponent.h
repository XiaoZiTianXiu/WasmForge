// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChaosVDConstraintDataComponent.h"
#include "ChaosVDSolverJointConstraintDataComponent.generated.h"

#define UE_API CHAOSVD_API


UCLASS(MinimalAPI)
class UChaosVDSolverJointConstraintDataComponent : public UChaosVDConstraintDataComponent
{
	GENERATED_BODY()

	UE_API virtual void UpdateFromNewSolverStageData(const FChaosVDSolverFrameData& InSolverFrameData, const FChaosVDFrameStageData& InSolverFrameStageData) override;

	virtual void AppendSceneCompositionTestData(FChaosVDSceneCompositionTestData& OutStateTestData) override;
};

#undef UE_API
