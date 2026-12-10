// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"

class ISteamSharedModule : public IModuleInterface
{
public:
	/** Retrieve steam client handle if steam is enabled, otherwise return a nullptr */
	virtual TSharedPtr<class FSteamClientInstanceHandler> ObtainSteamClientInstanceHandle() = 0;
};
