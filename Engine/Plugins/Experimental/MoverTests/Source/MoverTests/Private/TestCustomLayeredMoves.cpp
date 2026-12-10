// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestCustomLayeredMoves.h"
#include "MoverSimulationTypes.h"
#include "MoverComponent.h"
#include "MoverLog.h"

FTestCustomLayeredMove::FTestCustomLayeredMove()
{
	DurationMs = 0.f;
	MixMode = EMoveMixMode::OverrideVelocity;
}

bool FTestCustomLayeredMove::GenerateMove(const FLayeredMoveGenerateMoveParams& Params, FProposedMove& OutProposedMove)
{
	OutProposedMove.MixMode = MixMode;
	OutProposedMove.LinearVelocity = LaunchVelocity;
	OutProposedMove.PreferredMode = ForceMovementMode;

	return true;
}

void FTestCustomLayeredMove::OnActivated(const FLayeredMoveOnActivatedParams& Params)
{
	UE_LOGF(LogMover, Log, "Custom test layered move started!");
}

void FTestCustomLayeredMove::OnDeactivated(const FLayeredMoveOnDeactivatedParams& Params)
{
	UE_LOGF(LogMover, Log, "Custom test layered move ended!");
}

FLayeredMoveBase* FTestCustomLayeredMove::Clone() const
{
	FTestCustomLayeredMove* CopyPtr = new FTestCustomLayeredMove(*this);
	return CopyPtr;
}

void FTestCustomLayeredMove::NetSerialize(FArchive& Ar)
{
	Super::NetSerialize(Ar);

	SerializePackedVector<10, 16>(LaunchVelocity, Ar);

	bool bUsingForcedMovementMode = !ForceMovementMode.IsNone();

	Ar.SerializeBits(&bUsingForcedMovementMode, 1);

	if (bUsingForcedMovementMode)
	{
		Ar << ForceMovementMode;
	}

}

UScriptStruct* FTestCustomLayeredMove::GetScriptStruct() const
{
	return FTestCustomLayeredMove::StaticStruct();
}

FString FTestCustomLayeredMove::ToSimpleString() const
{
	return FString::Printf(TEXT("Custom Test Move"));
}

void FTestCustomLayeredMove::AddReferencedObjects(class FReferenceCollector& Collector)
{
	Super::AddReferencedObjects(Collector);
}