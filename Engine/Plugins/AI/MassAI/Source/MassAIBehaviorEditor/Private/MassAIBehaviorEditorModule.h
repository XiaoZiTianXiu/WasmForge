// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma  once

#include "Modules/ModuleInterface.h"

#define UE_API MASSAIBEHAVIOREDITOR_API

class FMassAIBehaviorEditorModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	UE_API virtual void StartupModule() override;
	UE_API virtual void ShutdownModule() override;
	//~ End IModuleInterface
};

#undef UE_API
