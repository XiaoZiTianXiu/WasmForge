// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosVDCameraDataComponent.h"
#include "DataWrappers/ChaosVDCameraDataWrapper.h"
#include "ChaosVDRecording.h"
#include "Algo/Copy.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosVDCameraDataComponent)

UChaosVDCameraDataComponent::UChaosVDCameraDataComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	
	SetCanEverAffectNavigation(false);
	bNavigationRelevant = false;
}

void UChaosVDCameraDataComponent::UpdateCameraData(TConstArrayView<TSharedPtr<FChaosVDCameraDataWrapper>> CameraDataView)
{
	RecordedCameraData.Reset(CameraDataView.Num());
	Algo::Copy(CameraDataView, RecordedCameraData);
}

void UChaosVDCameraDataComponent::UpdateFromNewGameFrameData(const FChaosVDGameFrameData& InGameFrameData)
{
	if (TSharedPtr<FChaosVDCameraDataContainer> CameraDataContainer = InGameFrameData.GetCustomDataHandler().GetData<FChaosVDCameraDataContainer>())
	{
		const TArray<TSharedPtr<FChaosVDCameraDataWrapper>>& RecordedCameraTraceData = CameraDataContainer->CameraData;
		UpdateCameraData(RecordedCameraTraceData);
	}
}

void UChaosVDCameraDataComponent::ClearData()
{
	RecordedCameraData.Reset();
}
