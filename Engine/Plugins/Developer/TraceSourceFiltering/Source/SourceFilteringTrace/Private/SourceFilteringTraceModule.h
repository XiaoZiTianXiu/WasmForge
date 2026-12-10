// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"


class FSourceFilteringTraceModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
protected:
	void TraceFilterClasses();
#if WITH_EDITOR	
	void HandleNewFilterBlueprintCreated(class UBlueprint* InBlueprint);
#endif // WITH_EDITOR
};
