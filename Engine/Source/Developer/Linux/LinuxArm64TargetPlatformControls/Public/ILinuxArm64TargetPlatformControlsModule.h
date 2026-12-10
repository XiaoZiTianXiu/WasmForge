// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Interfaces/ITargetPlatformControlsModule.h"

class ILinuxArm64TargetPlatformControlsModule : public ITargetPlatformControlsModule
{
public:
	// Called when the user changes the selected texture formats for the Multi cook target
	virtual void NotifyMultiSelectedFormatsChanged() = 0;
};
