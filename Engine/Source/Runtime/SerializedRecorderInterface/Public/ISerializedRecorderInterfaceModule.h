// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"


class ISerializedRecorderInterfaceModule
	: public IModuleInterface
{
public:

	static ISerializedRecorderInterfaceModule& Get()
	{
#if PLATFORM_IOS
        static ISerializedRecorderInterfaceModule& LiveLinkInterfaceModule = FModuleManager::LoadModuleChecked<ISerializedRecorderInterfaceModule>("LiveLinkInterface");
        return LiveLinkInterfaceModule;
#else
        return FModuleManager::LoadModuleChecked<ISerializedRecorderInterfaceModule>("Interface");
#endif
	}

public:

	/** Virtual destructor. */
	virtual ~ISerializedRecorderInterfaceModule() = default;
};

