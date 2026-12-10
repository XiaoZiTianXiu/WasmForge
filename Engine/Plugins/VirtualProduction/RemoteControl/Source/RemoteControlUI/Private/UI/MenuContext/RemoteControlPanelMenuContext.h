// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "UObject/Object.h"
#include "RemoteControlPanelMenuContext.generated.h"

class SRemoteControlPanel;

UCLASS()
class URemoteControlPanelMenuContext : public UObject
{
	GENERATED_BODY()

public:
	/** RemoteControlPanel of this context */
	TWeakPtr<SRemoteControlPanel> RemoteControlPanel;
};