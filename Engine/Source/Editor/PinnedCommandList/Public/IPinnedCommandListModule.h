// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class IPinnedCommandList;

class IPinnedCommandListModule : public IModuleInterface
{
public:
	/**
	 * Create a pinned commands list widget
	 * @param	InContextName	The context name used to persist the widget's settings
	 * @return a new pinned commands widget
	 */
	virtual TSharedRef<IPinnedCommandList> CreatePinnedCommandList(const FName& InContextName) = 0;
};
