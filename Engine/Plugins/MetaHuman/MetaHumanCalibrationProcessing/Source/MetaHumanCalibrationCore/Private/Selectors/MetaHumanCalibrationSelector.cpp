// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selectors/MetaHumanCalibrationSelector.h"

#include "CaptureData.h"
#include "CameraCalibration.h"

UCameraCalibration* UMetaHumanCalibrationSelector::SelectCalibration_Implementation(UFootageCaptureData* InCaptureData, const TArray<UCameraCalibration*>& InCameraCalibrations) const
{
	TArray<UCameraCalibration*> OrderedCalibration = OrderCalibrations(InCaptureData, InCameraCalibrations);
	if (OrderedCalibration.IsEmpty())
	{
		return nullptr;
	}

	// Get first calibration
	return OrderedCalibration[0];
}
