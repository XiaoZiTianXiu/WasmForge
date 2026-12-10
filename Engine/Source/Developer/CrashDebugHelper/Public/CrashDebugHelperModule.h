// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class ICrashDebugHelper;

class FCrashDebugHelperModule : public IModuleInterface
{
public:
	virtual void StartupModule();
	virtual void ShutdownModule();

	/** Gets the crash debug helper singleton or returns NULL */
	CRASHDEBUGHELPER_API ICrashDebugHelper* Get();
	
	/** Gets a new crash debug helper singleton for use with multiple report sending */
	CRASHDEBUGHELPER_API ICrashDebugHelper* GetNew();

private:
	class ICrashDebugHelper* CrashDebugHelper;
};
