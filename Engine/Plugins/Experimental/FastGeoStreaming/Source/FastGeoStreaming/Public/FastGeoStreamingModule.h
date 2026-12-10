// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Modules/ModuleInterface.h"

class FAutoConsoleVariableRef;
class UWorld;

class FFastGeoStreamingModule : public IModuleInterface
{
public:
	static FFastGeoStreamingModule& Get();

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	FASTGEOSTREAMING_API static bool IsFastGeoEnabled();
	FASTGEOSTREAMING_API static bool IsAsyncRenderWorkAllowed();

private:
	void OnWorldPreSendAllEndOfFrameUpdates(UWorld* InWorld);

private:
	FDelegateHandle Handle_OnWorldPreSendAllEndOfFrameUpdates;

	static bool bIsFastGeoEnabled;
	static FAutoConsoleVariableRef CVarIsEnabled;

#if !WITH_EDITOR
	static bool bAllowAsyncRenderWork;
	static FAutoConsoleVariableRef CVarAllowAsyncRenderWork;
#endif
};
