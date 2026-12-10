// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Logging/LogMacros.h"

DECLARE_LOG_CATEGORY_EXTERN(LogPCGMegaMeshInterop, Log, All);

namespace UE::MeshPartition
{
struct FOnChangedEventInfo;

class FPCGMegaMeshInteropModule final : public IModuleInterface
{
public:
	/**
	* Called right after the module DLL has been loaded and the module object has been created
	*/
	virtual void StartupModule();

	/**
	* Called before the module is unloaded, right before the module object is destroyed.
	*/
	virtual void ShutdownModule();

private:

#if WITH_EDITOR
	void OnPostEngineInit();
	void OnMegaMeshChanged(const UE::MeshPartition::FOnChangedEventInfo& ChangedEventInfo);
#endif
};
}