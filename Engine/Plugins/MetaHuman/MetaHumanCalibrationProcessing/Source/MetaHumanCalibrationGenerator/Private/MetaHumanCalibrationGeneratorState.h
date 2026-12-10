// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanCalibrationGeneratorOptions.h"
#include "MetaHumanCalibrationGeneratorConfig.h"
#include "MetaHumanCalibrationPatternDetector.h"

#include "Templates/SharedPointer.h"
#include "Containers/UnrealString.h"

class FMetaHumanCalibrationGeneratorState
{
public:

	TStrongObjectPtr<UMetaHumanCalibrationGeneratorConfig> Config;
	TStrongObjectPtr<UMetaHumanCalibrationGeneratorOptions> Options;
};