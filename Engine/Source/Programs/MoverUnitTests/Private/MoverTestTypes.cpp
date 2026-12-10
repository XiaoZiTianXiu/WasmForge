// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverTestTypes.h"

const FName MoveForwardModeName = TEXT("MoveForward");
const FName TurnClockwiseModeName = TEXT("TurnClockwise");

FMoverDataStructBase* FTestMoveInputs::Clone() const
{
	FTestMoveInputs* CopyPtr = new FTestMoveInputs(*this);
	return CopyPtr;
}

bool FTestMoveInputs::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	const bool bBaseSerializeSuccess = Super::NetSerialize(Ar, Map, bOutSuccess);

	Ar << WantsToMovePct;
	Ar << WantsToTurnPct;

	bOutSuccess = bBaseSerializeSuccess && bOutSuccess;
	return bOutSuccess;
}

void FTestMoveInputs::ToString(FAnsiStringBuilderBase& Out) const
{
	Super::ToString(Out);
	Out.Appendf("WantsToMovePct: %.3f, WantsToTurnPct: %.3f\n", WantsToMovePct, WantsToTurnPct);
}

bool FTestMoveInputs::ShouldReconcile(const FMoverDataStructBase& AuthorityState) const
{
	const FTestMoveInputs& TypedAuthority = static_cast<const FTestMoveInputs&>(AuthorityState);
	return *this != TypedAuthority;
}

void FTestMoveInputs::Interpolate(const FMoverDataStructBase& From, const FMoverDataStructBase& To, float Pct)
{
	const FTestMoveInputs& TypedFrom = static_cast<const FTestMoveInputs&>(From);
	const FTestMoveInputs& TypedTo = static_cast<const FTestMoveInputs&>(To);

	WantsToMovePct = FMath::Lerp(TypedFrom.WantsToMovePct, TypedTo.WantsToMovePct, Pct);
	WantsToTurnPct = FMath::Lerp(TypedFrom.WantsToTurnPct, TypedTo.WantsToTurnPct, Pct);
}

void FTestMoveInputs::Merge(const FMoverDataStructBase& From)
{
	const FTestMoveInputs& TypedFrom = static_cast<const FTestMoveInputs&>(From);
	if (FMath::Abs(TypedFrom.WantsToMovePct) > FMath::Abs(WantsToMovePct))
	{
		WantsToMovePct = TypedFrom.WantsToMovePct;
	}
	if (FMath::Abs(TypedFrom.WantsToTurnPct) > FMath::Abs(WantsToTurnPct))
	{
		WantsToTurnPct = TypedFrom.WantsToTurnPct;
	}
}

void FTestMoveInputs::Decay(float DecayAmount)
{
	WantsToMovePct *= (1.0f - DecayAmount);
	WantsToTurnPct *= (1.0f - DecayAmount);
}
