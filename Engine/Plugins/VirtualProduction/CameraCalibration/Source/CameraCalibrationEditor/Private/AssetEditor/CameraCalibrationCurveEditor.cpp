// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CameraCalibrationCurveEditor.h"


FCameraCalibrationCurveEditor::FCameraCalibrationCurveEditor()
	: FCurveEditor()
{
	//Disable zoom axis snapping behavior. 
	InputSnapEnabledAttribute = false;
}