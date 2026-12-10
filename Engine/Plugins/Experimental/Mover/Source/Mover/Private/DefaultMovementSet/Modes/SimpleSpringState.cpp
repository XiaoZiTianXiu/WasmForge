// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SimpleSpringState.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SimpleSpringState)

UScriptStruct* FSimpleSpringState::GetScriptStruct() const
{ 
	return StaticStruct(); 
}

FMoverDataStructBase* FSimpleSpringState::Clone() const
{ 
	return new FSimpleSpringState(*this); 
}

bool FSimpleSpringState::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	bool bSuccess = Super::NetSerialize(Ar, Map, bOutSuccess);

	// Could be quantized to save bandwidth
	Ar << CurrentAccel;

	return bSuccess;
}

void FSimpleSpringState::ToString(FAnsiStringBuilderBase& Out) const
{
	Super::ToString(Out);

	Out.Appendf("Accel=%s\n", *CurrentAccel.ToCompactString());
}

bool FSimpleSpringState::ShouldReconcile(const FMoverDataStructBase& AuthorityState) const
{
	const FSimpleSpringState* AuthoritySpringState = static_cast<const FSimpleSpringState*>(&AuthorityState);

	return !(CurrentAccel - AuthoritySpringState->CurrentAccel).IsNearlyZero();
		
}


void FSimpleSpringState::Interpolate(const FMoverDataStructBase& From, const FMoverDataStructBase& To, float Pct)
{
	const FSimpleSpringState* FromState = static_cast<const FSimpleSpringState*>(&From);
	const FSimpleSpringState* ToState   = static_cast<const FSimpleSpringState*>(&To);

	CurrentAccel           = FMath::Lerp(FromState->CurrentAccel, ToState->CurrentAccel, Pct);
}
