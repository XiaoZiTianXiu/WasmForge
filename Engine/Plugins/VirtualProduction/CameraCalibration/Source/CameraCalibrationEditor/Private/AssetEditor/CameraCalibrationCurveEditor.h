// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CurveEditor.h"

/**
 * Custom Curve editor child class
 */
class FCameraCalibrationCurveEditor : public FCurveEditor
{
public:
	FCameraCalibrationCurveEditor();
	
public:
	/** Delegate instance when new Data Point added */
	FSimpleDelegate OnAddDataPointDelegate;
};

