// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ColorGradingMixerContextObject.generated.h"	

class UToolMenu;

/** Empty class which can be added to an FToolMenuContext to indicate that the menu originates from the Color Grading panel. */
UCLASS(MinimalAPI)
class UColorGradingMixerContextObject : public UObject
{
	GENERATED_BODY()
};
