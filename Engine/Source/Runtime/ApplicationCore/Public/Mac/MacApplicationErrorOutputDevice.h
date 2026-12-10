// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Mac/MacErrorOutputDevice.h"

class FMacApplicationErrorOutputDevice : public FMacErrorOutputDevice
{
protected:
	virtual void HandleErrorRestoreUI() override;
};

