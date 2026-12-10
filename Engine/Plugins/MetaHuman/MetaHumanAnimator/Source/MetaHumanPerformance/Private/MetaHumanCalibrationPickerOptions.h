// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CameraCalibration.h"
#include "MetaHumanCalibrationPickerOptions.generated.h"

/** Options object shown in the calibration picker dialog's DetailsView. */
UCLASS()
class UMetaHumanCalibrationPickerOptions : public UObject
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, Category = "Calibration")
	TObjectPtr<UCameraCalibration> CameraCalibration;
};
