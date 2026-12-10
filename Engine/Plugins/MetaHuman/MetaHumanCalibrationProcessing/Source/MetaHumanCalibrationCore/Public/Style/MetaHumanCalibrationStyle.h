// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

#define UE_API METAHUMANCALIBRATIONCORE_API

class FMetaHumanCalibrationStyle : public FSlateStyleSet
{
public:

	UE_API FMetaHumanCalibrationStyle();
	UE_API virtual ~FMetaHumanCalibrationStyle() override;

	UE_API static FMetaHumanCalibrationStyle& Get();
};

#undef UE_API