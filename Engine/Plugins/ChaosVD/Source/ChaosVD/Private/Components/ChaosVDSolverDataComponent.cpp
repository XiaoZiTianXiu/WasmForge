// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/ChaosVDSolverDataComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosVDSolverDataComponent)

void UChaosVDSolverDataComponent::SetScene(const TWeakPtr<FChaosVDScene>& InSceneWeakPtr)
{
	SceneWeakPtr = InSceneWeakPtr;
}

void UChaosVDSolverDataComponent::SetVisibility(bool bNewIsVisible)
{
	bIsVisible = bNewIsVisible;
}
