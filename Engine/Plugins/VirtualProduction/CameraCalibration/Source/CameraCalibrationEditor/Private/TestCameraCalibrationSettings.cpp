// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "TestCameraCalibrationSettings.h"

UTestCameraCalibrationSettings::UTestCameraCalibrationSettings() 
{
}

FName UTestCameraCalibrationSettings::GetCategoryName() const 
{ 
	return TEXT("Plugins"); 
}

#if WITH_EDITOR
FText UTestCameraCalibrationSettings::GetSectionText() const 
{ 
	return NSLOCTEXT("TestCameraCalibrationSettings", "TestCameraCalibrationSettingsSection", "Camera Calibration Test Settings"); 
}

FName UTestCameraCalibrationSettings::GetSectionName() const 
{	
	return TEXT("Camera Calibration Test"); 
}
#endif
