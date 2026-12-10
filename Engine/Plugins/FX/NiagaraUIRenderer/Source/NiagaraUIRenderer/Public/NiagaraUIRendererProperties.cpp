// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraUIRendererProperties.h"
#include "NiagaraUIDebugRenderer.h"

#include "Modules/ModuleManager.h"

namespace NiagaraUIRendererPropertiesPrivate
{
	static TArray<TWeakObjectPtr<UNiagaraUIRendererProperties>> PropertiesPendingInit;
}

void UNiagaraUIRendererProperties::PostInitProperties()
{
	using namespace NiagaraUIRendererPropertiesPrivate;

	Super::PostInitProperties();

	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		if (!FModuleManager::Get().IsModuleLoaded("Niagara"))
		{
			PropertiesPendingInit.Add(this);
			return;
		}
		InitBindings();
	}
}

void UNiagaraUIRendererProperties::ProcessDeferredInit()
{
	using namespace NiagaraUIRendererPropertiesPrivate;

	for (TWeakObjectPtr<UNiagaraUIRendererProperties>& WeakProperties : PropertiesPendingInit)
	{
		if (UNiagaraUIRendererProperties* Properties = WeakProperties.Get())
		{
			Properties->InitBindings();
		}
	}
	PropertiesPendingInit.Empty();
}

FNiagaraRenderer* UNiagaraUIRendererProperties::CreateEmitterRenderer(ERHIFeatureLevel::Type FeatureLevel, const FNiagaraEmitterInstance* Emitter, const FNiagaraSystemInstanceController& InController)
{
#if WITH_NIAGARA_RENDERER_DEBUGDRAW
	return new FNiagaraUIDebugRenderer(FeatureLevel, this, Emitter);
#else
	return nullptr;
#endif
}

FNiagaraBoundsCalculator* UNiagaraUIRendererProperties::CreateBoundsCalculator()
{
	return nullptr;
}

bool UNiagaraUIRendererProperties::IsSimTargetSupported(ENiagaraSimTarget InSimTarget) const
{
	return InSimTarget == ENiagaraSimTarget::CPUSim;
}
