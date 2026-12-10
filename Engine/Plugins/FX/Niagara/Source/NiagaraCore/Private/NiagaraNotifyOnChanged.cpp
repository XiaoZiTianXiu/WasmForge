// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraNotifyOnChanged.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraNotifyOnChanged)

#if WITH_EDITOR

void UNiagaraNotifyOnChanged::PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	OnChangedDelegate.Broadcast();
}

UNiagaraNotifyOnChanged::FOnChanged& UNiagaraNotifyOnChanged::OnChanged()
{
	return OnChangedDelegate;
}

#endif // WITH_EDITOR
