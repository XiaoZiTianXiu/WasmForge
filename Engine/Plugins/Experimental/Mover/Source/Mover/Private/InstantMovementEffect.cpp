// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InstantMovementEffect.h"
#include "MoverSimulationTypes.h"
#include "Components/PrimitiveComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InstantMovementEffect)

#include "MoverComponent.h"

bool FInstantMovementEffect::ApplyMovementEffect(FApplyInstantMovementEffectParams& ApplyEffectParams)
{
	FApplyMovementEffectParams LegacyParams;
	LegacyParams.MoverComp = Cast<UMoverComponent>(ApplyEffectParams.SimContext.SimulationOwner);
	LegacyParams.UpdatedComponent = LegacyParams.MoverComp ? LegacyParams.MoverComp->GetUpdatedComponent() : nullptr;
	LegacyParams.UpdatedPrimitive = Cast<UPrimitiveComponent>(LegacyParams.UpdatedComponent);
	LegacyParams.StartState = &ApplyEffectParams.StartState;
	LegacyParams.TimeStep = &ApplyEffectParams.TimeStep;

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	const bool bApplied = ApplyMovementEffect(LegacyParams, ApplyEffectParams.OutputState);
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	ApplyEffectParams.OutputEvents = MoveTemp(LegacyParams.OutputEvents);
	return bApplied;
}

FInstantMovementEffect* FInstantMovementEffect::Clone() const
{
	// If child classes don't override this, saved moves will not work
	checkf(false, TEXT("FInstantMovementEffect::Clone() being called erroneously from %s. A FInstantMovementEffect should never be queued directly and Clone should always be overridden in child structs!"), *GetNameSafe(GetScriptStruct()));
	return nullptr;
}

void FInstantMovementEffect::NetSerialize(FArchive& Ar)
{
	
}

UScriptStruct* FInstantMovementEffect::GetScriptStruct() const
{
	return FInstantMovementEffect::StaticStruct();
}

FString FInstantMovementEffect::ToSimpleString() const
{
	return GetScriptStruct()->GetName();
}
