// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IOpenCVLensCalibrationModule.h"



DEFINE_LOG_CATEGORY(LogOpenCVLensCalibration)

//////////////////////////////////////////////////////////////////////////
// FOpenCVLensCalibrationModule
class FOpenCVLensCalibrationModule : public IOpenCVLensCalibrationModule
{

};

//////////////////////////////////////////////////////////////////////////

IMPLEMENT_MODULE(FOpenCVLensCalibrationModule, OpenCVLensCalibration)
