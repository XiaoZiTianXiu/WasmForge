// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TemporaryPositionOverride.h"

#include "FlyoutOverlayManager.h"

namespace UE::ControlRigEditor
{
FFlyoutTemporaryPositionOverride::FFlyoutTemporaryPositionOverride(FPrivateToken, FFlyoutOverlayManager& InManager)
	: ManagerToRestore(&InManager)
	{}
	
FFlyoutTemporaryPositionOverride::FFlyoutTemporaryPositionOverride(FFlyoutTemporaryPositionOverride&& Other)
	: ManagerToRestore(Other.ManagerToRestore)
{
	Other.Cancel();
}

FFlyoutTemporaryPositionOverride::~FFlyoutTemporaryPositionOverride()
{
	if (ManagerToRestore)
	{
		ManagerToRestore->StopTemporaryWidgetPosition();
	}
}
}
