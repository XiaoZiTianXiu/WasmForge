// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChaosVDConstraintDataComponent.h"
#include "ChaosVDSolverCharacterGroundConstraintDataComponent.generated.h"

#define UE_API CHAOSVD_API

UCLASS(MinimalAPI)
class UChaosVDSolverCharacterGroundConstraintDataComponent : public UChaosVDConstraintDataComponent
{
	GENERATED_BODY()
public:
	UE_API virtual void SetScene(const TWeakPtr<FChaosVDScene>& InSceneWeakPtr) override;

	UE_API virtual void UpdateFromSolverFrameData(const FChaosVDSolverFrameData& InSolverFrameData) override;

	UE_API void HandleSceneUpdated();

	UE_API virtual void BeginDestroy() override;

	virtual void AppendSceneCompositionTestData(FChaosVDSceneCompositionTestData& OutStateTestData) override;
};

#undef UE_API
