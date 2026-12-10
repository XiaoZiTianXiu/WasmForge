// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "NiagaraUIRendererProperties.h"

class FNiagaraUIRendererModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// Process any deferred initialization of UNiagaraUIRendererProperties instances.
		UNiagaraUIRendererProperties::ProcessDeferredInit();
	}

	virtual void ShutdownModule() override
	{
	}
};

IMPLEMENT_MODULE(FNiagaraUIRendererModule, NiagaraUIRenderer)
