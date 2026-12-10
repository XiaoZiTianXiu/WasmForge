// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

/**
 * Interface for QuicMessagingTransport module
 */
class IQuicMessagingTransportModule : public IModuleInterface
{
public:
	/** Get the QuicMessagingTransport module */
	static IQuicMessagingTransportModule& Get()
	{
		static const FName ModuleName = TEXT("QuicMessagingTransport");
		return FModuleManager::Get().GetModuleChecked<IQuicMessagingTransportModule>(ModuleName);
	}
};
