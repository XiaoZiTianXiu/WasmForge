// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraDataChannelAccessContext.h"

#include "Components/SceneComponent.h"
#include "NiagaraComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NiagaraDataChannelAccessContext)

FNDCSpawnedSystemRef::FNDCSpawnedSystemRef(UNiagaraComponent* Component)
	: SpawnedSystem(Component)
{
}

FVector FNDCAccessContext::GetLocation()const
{
	return OwningComponent && !bOverrideLocation ? OwningComponent->GetComponentLocation() : Location;
}

FVector FNiagaraDataChannelSearchParameters::GetLocation()const
{
	return OwningComponent && !bOverrideLocation ? OwningComponent->GetComponentLocation() : Location;
}


