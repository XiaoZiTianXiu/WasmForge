// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/ChaosVDSolverJointConstraintDataComponent.h"

#include "ChaosVDMiscSceneObjectTypeNamesForTesting.h"
#include "ChaosVDRecording.h"
#include "ChaosVDSceneCompositionReport.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosVDSolverJointConstraintDataComponent)

void UChaosVDSolverJointConstraintDataComponent::UpdateFromNewSolverStageData(const FChaosVDSolverFrameData& InSolverFrameData, const FChaosVDFrameStageData& InSolverFrameStageData)
{
	if (EnumHasAnyFlags(InSolverFrameStageData.StageFlags, EChaosVDSolverStageFlags::ExplicitStage))
	{
		UpdateConstraintData(InSolverFrameStageData.RecordedJointConstraints);
	}
}

void UChaosVDSolverJointConstraintDataComponent::AppendSceneCompositionTestData(FChaosVDSceneCompositionTestData& OutStateTestData)
{
	Super::AppendSceneCompositionTestData(OutStateTestData);

	int32& CurrentCount = OutStateTestData.ObjectsCountByType.FindOrAdd(Chaos::VD::Test::SceneObjectTypes::JointConstraint);
	CurrentCount+= AllConstraints.Num();
}
