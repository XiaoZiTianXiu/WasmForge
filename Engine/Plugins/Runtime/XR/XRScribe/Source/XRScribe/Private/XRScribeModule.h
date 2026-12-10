// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "IOpenXRExtensionPlugin.h"
#include "Modules/ModuleInterface.h"
#include "UObject/NameTypes.h"

class FXRScribeModule : public IModuleInterface, public IOpenXRExtensionPlugin
{
public:
	/************************************************************************/
	/* IModuleInterface                                                     */
	/************************************************************************/
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/************************************************************************/
	/* IOpenXRExtensionPlugin                                               */
	/************************************************************************/
	virtual FString GetDisplayName() override;
	virtual bool InsertOpenXRAPILayer(PFN_xrGetInstanceProcAddr& InOutGetProcAddr) override;

	/************************************************************************/
	/* FXRScribe                                                             */
	/************************************************************************/
	static FXRScribeModule* Get();

private:
	static FName GetFeatureName()
	{
		static FName FeatureName = FName(TEXT("XRScribe"));
		return FeatureName;
	}

private:
	PFN_xrGetInstanceProcAddr ChainedGetProcAddr = nullptr;
};
