// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HarmonixDeveloperSettings.generated.h"

// base class for all settings you want to group with this plugin
// allows configuration to appear in the "Harmonix"
UCLASS(MinimalAPI, Abstract, EditInlineNew)
class UHarmonixDeveloperSettings : public UObject
{
	GENERATED_BODY()
};
