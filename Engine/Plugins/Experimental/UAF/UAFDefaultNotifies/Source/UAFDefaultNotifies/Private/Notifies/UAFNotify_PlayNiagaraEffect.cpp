// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Notifies/UAFNotify_PlayNiagaraEffect.h"

#include "Handlers/UAFPlayNiagaraEffectHandler.h"
#include "NiagaraSystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFNotify_PlayNiagaraEffect)

UUAFNotify_PlayNiagaraEffect::UUAFNotify_PlayNiagaraEffect(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Handler = GetMutableDefault<UUAFPlayNiagaraEffectHandler>();

#if WITH_EDITORONLY_DATA
	NotifyColor = FColor(150, 200, 110, 255);
#endif
}

FString UUAFNotify_PlayNiagaraEffect::GetNotifyName_Implementation() const
{
	if (Template != nullptr)
	{
		return Template->GetName();
	}
	return Super::GetNotifyName_Implementation();
}
