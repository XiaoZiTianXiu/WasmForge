// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "HarmonixDsp/Modulators/Settings/ModulatorSettings.h"
#include "HarmonixDsp/Modulators/ModulatorTarget.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ModulatorSettings)

FModulatorSettings::FModulatorSettings()
	: Target(EModulatorTarget::None)
	, Range(0.0f)
	, Depth(0.0f)
{}
