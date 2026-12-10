// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Nodes/ConvertCalibrationNode.h"

#include "CaptureDataConverterNodeParams.h"

#include "MediaSample.h"

class FCaptureConvertCalibrationData final :
	public FConvertCalibrationNode
{
public:

	FCaptureConvertCalibrationData(const FTakeMetadata::FCalibration& InCalibration,
								   const FString& InOutputDirectory,
								   const FCaptureConvertDataNodeParams& InParams,
								   const FCaptureConvertCalibrationOutputParams& InCalibrationParams);

private:

	virtual FResult Run() override;

	FResult CopyCalibrationFile();
	FResult ConvertCalibrationFile();

	FCaptureConvertDataNodeParams Params;
	FCaptureConvertCalibrationOutputParams CalibrationParams;
};