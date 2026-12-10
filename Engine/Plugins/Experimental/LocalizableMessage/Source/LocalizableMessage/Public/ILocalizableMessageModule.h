// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

#define UE_API LOCALIZABLEMESSAGE_API

class FLocalizableMessageProcessor;

class ILocalizableMessageModule : public IModuleInterface
{
public:
	static UE_API ILocalizableMessageModule& Get();

	virtual FLocalizableMessageProcessor& GetLocalizableMessageProcessor() = 0;
};

#undef UE_API
