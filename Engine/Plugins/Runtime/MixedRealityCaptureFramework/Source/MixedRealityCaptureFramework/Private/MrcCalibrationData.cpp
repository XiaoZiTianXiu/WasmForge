// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MrcCalibrationData.h"

UMrcCalibrationData::UMrcCalibrationData(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{}

UMrcCalibrationSaveGame::UMrcCalibrationSaveGame(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SaveSlotName = TEXT("MrcCalibration");
	UserIndex = 0;
	ConfigurationSaveVersion = 1;
}
