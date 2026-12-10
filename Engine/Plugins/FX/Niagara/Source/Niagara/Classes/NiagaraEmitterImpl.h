// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraEmitter.h"
#include "NiagaraScriptRuntimeData.h"
#include "NiagaraSystem.h"

template<typename TAction>
void FVersionedNiagaraEmitterData::ForEachPlatformSet(const UNiagaraSystem& OwningSystem, const FGuid& EmitterHandleId, TAction Func)
{
	Func(Platforms);

	for (FNiagaraEmitterScalabilityOverride& Override : ScalabilityOverrides.Overrides)
	{
		Func(Override.Platforms);
	}

	for (UNiagaraRendererProperties* Renderer : RendererProperties)
	{
		if (Renderer)
		{
			Renderer->ForEachPlatformSet(Func);
		}
	}

	auto HandleScript = [&OwningSystem, &EmitterHandleId, Func](UNiagaraScript* Script)
		{
			if (Script == nullptr)
			{
				return;
			}

			TSharedPtr<const FNiagaraScriptRuntimeData> ScriptRuntimeData = OwningSystem.GetScriptRuntimeData(EmitterHandleId, Script->GetUsage(), Script->GetUsageId());
			if (ScriptRuntimeData.IsValid() == false)
			{
				return;
			}

			for (const FNiagaraScriptResolvedDataInterfaceInfo& ResolvedDataInterfaceInfo : ScriptRuntimeData->GetResolvedDataInterfaces())
			{
				if (UNiagaraDataInterfacePlatformSet* PlatformSetDI = Cast<UNiagaraDataInterfacePlatformSet>(ResolvedDataInterfaceInfo.ResolvedDataInterface))
				{
					Func(PlatformSetDI->Platforms);
				}
			}
		};

	ForEachScript(HandleScript);
}