// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Curves/CurveFloat.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionLayeredMove.h"
#include "DefaultMovementSet/LayeredMoves/RootMotionAttributeLayeredMove.h"
#include "DefaultMovementSet/MovementModifiers/JumpImpulseOverDurationModifier.h"
#include "DefaultMovementSet/MovementModifiers/JumpToModifier.h"
#include "DefaultMovementSet/MovementModifiers/LaunchModifier.h"
#include "DefaultMovementSet/MovementModifiers/MoveToModifier.h"
#include "DefaultMovementSet/MovementModifiers/MultiJumpModifier.h"
#include "DefaultMovementSet/MovementModifiers/RadialImpulseModifier.h"
#include "DefaultMovementSet/MovementModifiers/RootMotionAttributeModifier.h"
#include "DefaultMovementSet/MovementModifiers/TransformTrajectoryModifier.h"
#include "GameFramework/Actor.h"
#include "MoveLibrary/FloorQueryUtils.h"
#include "MoveLibrary/MoverBlackboard.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoverDataModelTypes.h"
#include "MoverTestMoveProposerFixture.h"
#include "MoverTestTypes.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::Mover::Test
{
	/** The move proposer fixture with the modifier logics ported from BasicLayeredMoves also registered. */
	struct FBasicModifierTestFixture : FMoveProposerTestFixture
	{
		explicit FBasicModifierTestFixture(const FRotator& InitialRotation = FRotator::ZeroRotator)
			: FMoveProposerTestFixture(InitialRotation)
		{
			if (Simulation)
			{
				Simulation->RegisterModifierLogicObject(NewObject<UJumpImpulseOverDurationModifierLogic>(GetTransientPackage()));
				Simulation->RegisterModifierLogicObject(NewObject<URadialImpulseModifierLogic>(GetTransientPackage()));
				Simulation->RegisterModifierLogicObject(NewObject<UMoveToModifierLogic>(GetTransientPackage()));
				Simulation->RegisterModifierLogicObject(NewObject<UMoveToDynamicModifierLogic>(GetTransientPackage()));
				Simulation->RegisterModifierLogicObject(NewObject<UJumpToModifierLogic>(GetTransientPackage()));
				Simulation->RegisterModifierLogicObject(NewObject<UTransformTrajectoryModifierLogic>(GetTransientPackage()));
				Simulation->RegisterModifierLogicObject(NewObject<ULaunchModifierLogic>(GetTransientPackage()));
				Simulation->RegisterModifierLogicObject(NewObject<UMultiJumpModifierLogic>(GetTransientPackage()));
				Simulation->RegisterModifierLogicObject(NewObject<URootMotionAttributeModifierLogic>(GetTransientPackage()));
			}
		}
	};

	/** Round-trips Data through NetSerialize and returns whether the copy compares equal to the original. */
	template<typename T>
	bool NetSerializesExactly(const T& Original)
	{
		TArray<uint8> Bytes;
		FObjectWriter Writer(Bytes);
		const_cast<T&>(Original).NetSerialize(Writer);

		T Loaded;
		FObjectReader Reader(Bytes);
		Loaded.NetSerialize(Reader);
		return !Reader.IsError() && Loaded == Original;
	}
}

namespace UE::Mover::Test
{
	/** Records whether the actor stands on a walkable floor, as the walking and falling modes do. */
	void SetOnWalkableFloor(UMoverSimulation& Simulation, bool bOnWalkableFloor)
	{
		UMoverBlackboard* Blackboard = Simulation.GetBlackboard_Mutable();
		check(Blackboard);
		FFloorCheckResult FloorResult;
		FloorResult.bBlockingHit = bOnWalkableFloor;
		FloorResult.bWalkableFloor = bOnWalkableFloor;
		Blackboard->Set(CommonBlackboard::LastFloorResult, FloorResult);
	}

	FTransformTrajectorySample MakeTrajectorySample(const FVector& Position, const FQuat& Facing, float TimeInSeconds)
	{
		FTransformTrajectorySample Sample;
		Sample.Position = Position;
		Sample.Facing = Facing;
		Sample.TimeInSeconds = TimeInSeconds;
		return Sample;
	}
}

using UE::Mover::Test::CoastModeName;
using UE::Mover::Test::FBasicModifierTestFixture;
using UE::Mover::Test::MakeTrajectorySample;
using UE::Mover::Test::SetOnWalkableFloor;
using UE::Mover::Test::NetSerializesExactly;

TEST_CASE("Mover::BasicMovementModifiers::JumpImpulseOverridesUpwardVelocityForItsDuration", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FBasicModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.TestObject->WantsToMovePct = 1.0f;

	FVector UpDirection = FVector::UpVector;

	SECTION("Along world up by default")
	{
	}

	SECTION("Along the simulation's up direction")
	{
		UpDirection = FVector(0.0, 1.0, 0.0);
		Fixture.Simulation->SetUpDirection(UpDirection);
	}

	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));

	TSharedPtr<FJumpImpulseOverDurationModifierData> Data = MakeShared<FJumpImpulseOverDurationModifierData>();
	CHECK(Data->MoveSettings.MixMode == EMoveMixMode::OverrideVelocity);
	CHECK(Data->DurationMs == 100.0);
	Data->UpwardsSpeed = 50.0f;
	Data->DurationMs = 250.0;
	const FMoverInstanceHandle Handle = Fixture.QueueModifier(UJumpImpulseOverDurationModifierLogic::StaticClass(), Data);
	REQUIRE(Handle.IsValid());

	// The velocity away from up is kept from the previous substep, and the upward speed replaces the rest.
	const FVector ExpectedVelocity = FVector(100.0, 0.0, 0.0) + UpDirection * 50.0;
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(ExpectedVelocity));
	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(ExpectedVelocity));

	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(Fixture.IsActive(Handle));
	CHECK(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));
}

TEST_CASE("Mover::BasicMovementModifiers::JumpImpulseDataNetSerializesExactly", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FJumpImpulseOverDurationModifierData Original;
	Original.UpwardsSpeed = 123.456789f;
	Original.MoveSettings.Priority = 4;
	Original.MoveSettings.FinishVelocitySettings.FinishVelocityMode = EMovementModifierFinishVelocityMode::ClampVelocity;
	Original.MoveSettings.FinishVelocitySettings.ClampVelocity = 12.5f;
	Original.StartSimTimeMs = 1500.0;
	Original.DurationMs = 250.0;
	CHECK(NetSerializesExactly(Original));
}

TEST_CASE("Mover::BasicMovementModifiers::RadialImpulsePushesOrPullsWithinItsRadius", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FBasicModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.TestObject->WantsToMovePct = 0.0f;
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.LastVelocity().IsNearlyZero());
	const FVector ActorLocation = Fixture.LastLocation();

	TSharedPtr<FRadialImpulseModifierData> Data = MakeShared<FRadialImpulseModifierData>();
	CHECK(Data->DurationMs == 0.0);
	CHECK(Data->MoveSettings.MixMode == EMoveMixMode::AdditiveVelocity);
	Data->Location = ActorLocation + FVector(100.0, 0.0, 0.0);
	Data->Radius = 200.0f;
	Data->Magnitude = 50.0f;
	FVector ExpectedVelocity;

	SECTION("Push")
	{
		ExpectedVelocity = FVector(-50.0, 0.0, 0.0);
	}

	SECTION("Pull")
	{
		Data->bIsPush = false;
		ExpectedVelocity = FVector(50.0, 0.0, 0.0);
	}

	SECTION("Out of range")
	{
		Data->Radius = 50.0f;
		ExpectedVelocity = FVector::ZeroVector;
	}

	SECTION("Without vertical velocity, keeping the magnitude")
	{
		Data->Location = ActorLocation + FVector(100.0, 0.0, 100.0);
		Data->bNoVerticalVelocity = true;
		ExpectedVelocity = FVector(-50.0, 0.0, 0.0);
	}

	SECTION("Along a fixed direction")
	{
		Data->bUseFixedWorldDirection = true;
		Data->FixedWorldDirection = FRotator(0.0, 90.0, 0.0);
		ExpectedVelocity = FVector(0.0, 50.0, 0.0);
	}

	const FMoverInstanceHandle Handle = Fixture.QueueModifier(URadialImpulseModifierLogic::StaticClass(), Data);
	REQUIRE(Handle.IsValid());
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(ExpectedVelocity));

	// A zero duration lasts one substep, as for the layered move.
	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(Fixture.IsActive(Handle));
	CHECK(Fixture.LastVelocity().IsNearlyZero());
}

TEST_CASE("Mover::BasicMovementModifiers::RadialImpulseDataNetSerializesExactly", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FRadialImpulseModifierData Original;
	Original.Location = FVector(1.234567, -2.345678, 3.456789);
	Original.Radius = 321.0f;
	Original.Magnitude = 45.6f;
	Original.bIsPush = false;
	Original.bNoVerticalVelocity = true;
	Original.MoveSettings.MixMode = EMoveMixMode::OverrideVelocity;

	SECTION("Without a fixed direction")
	{
	}

	SECTION("With a fixed direction")
	{
		Original.bUseFixedWorldDirection = true;
		Original.FixedWorldDirection = FRotator(10.0, 20.0, 30.0);
	}

	CHECK(NetSerializesExactly(Original));
}

TEST_CASE("Mover::BasicMovementModifiers::MoveToFollowsThePathOverItsDuration", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FBasicModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.TestObject->WantsToMovePct = 1.0f;
	Fixture.Liaison->Tick(0.1f);
	const FVector StartLocation = Fixture.LastLocation();

	TSharedPtr<FMoveToModifierData> Data = MakeShared<FMoveToModifierData>();
	CHECK(Data->DurationMs == 1000.0);
	CHECK(Data->MoveSettings.MixMode == EMoveMixMode::OverrideVelocity);
	Data->StartLocation = StartLocation;
	Data->TargetLocation = StartLocation + FVector(0.0, 100.0, 0.0);
	const FMoverInstanceHandle Handle = Fixture.QueueModifier(UMoveToModifierLogic::StaticClass(), Data);
	REQUIRE(Handle.IsValid());

	// Each substep aims at where the path is at its start, so the first substep, at the path's start, doesn't move. The override
	// replaces the mode's forward velocity.
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().IsNearlyZero());
	CHECK(Fixture.LastLocation().Equals(StartLocation));

	for (int32 TickIndex = 1; TickIndex < 10; ++TickIndex)
	{
		Fixture.Liaison->Tick(0.1f);
		CHECK(Fixture.LastVelocity().Equals(FVector(0.0, 100.0, 0.0)));
		CHECK(Fixture.LastLocation().Equals(StartLocation + FVector(0.0, 10.0 * TickIndex, 0.0)));
	}

	// Retired once its duration is up, and the mode takes over again.
	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(Fixture.IsActive(Handle));
	CHECK(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));
}

TEST_CASE("Mover::BasicMovementModifiers::MoveToCanRestrictSpeedToThePaths", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FBasicModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.TestObject->WantsToMovePct = 0.0f;
	Fixture.Liaison->Tick(0.1f);
	const FVector ActorLocation = Fixture.LastLocation();

	// The path starts far from the actor and covers 100 units in a second.
	TSharedPtr<FMoveToModifierData> Data = MakeShared<FMoveToModifierData>();
	Data->StartLocation = ActorLocation + FVector(500.0, 0.0, 0.0);
	Data->TargetLocation = ActorLocation + FVector(600.0, 0.0, 0.0);
	FVector ExpectedVelocity;

	SECTION("Unrestricted, it rushes to the path")
	{
		ExpectedVelocity = FVector(5000.0, 0.0, 0.0);
	}

	SECTION("Restricted, it moves at the path's speed")
	{
		Data->bRestrictSpeedToExpected = true;
		ExpectedVelocity = FVector(100.0, 0.0, 0.0);
	}

	REQUIRE(Fixture.QueueModifier(UMoveToModifierLogic::StaticClass(), Data).IsValid());
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(ExpectedVelocity));
}

TEST_CASE("Mover::BasicMovementModifiers::MoveToRestrictsSpeedAlongTheTimeMappedPath", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	// Holds at the start for the first half, then covers the whole path in the second.
	UCurveFloat* TimeMappingCurve = NewObject<UCurveFloat>(GetTransientPackage());
	TimeMappingCurve->FloatCurve.AddKey(0.0f, 0.0f);
	TimeMappingCurve->FloatCurve.AddKey(0.5f, 0.0f);
	TimeMappingCurve->FloatCurve.AddKey(1.0f, 1.0f);

	UMoveToModifierLogic* Logic = NewObject<UMoveToModifierLogic>(GetTransientPackage());
	TSharedRef<FMoveToModifierData> Data = MakeShared<FMoveToModifierData>();
	Data->StartLocation = FVector::ZeroVector;
	Data->TargetLocation = FVector(100.0, 0.0, 0.0);
	Data->TimeMappingCurve = TimeMappingCurve;
	Data->bRestrictSpeedToExpected = true;
	Data->StartSimTimeMs = 0.0;
	Data->DurationMs = 1000.0;
	const FMovementModifierInstance Instance(Data, Logic);

	// Far behind the path, so the speed limit applies.
	FMoverTickStartData StartingState;
	FMoverDefaultSyncState& SyncState = StartingState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	SyncState.SetTransforms_WorldSpace(FVector(-1000.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::ZeroVector, FVector::ZeroVector);

	FMoverSimContext SimContext;
	FMoverTimeStep TimeStep;
	TimeStep.BaseSimTimeMs = 600.0;
	TimeStep.StepMs = 100.0f;
	const FInstancedMovementModifierGenerateMoveParams Params{ SimContext, TimeStep, StartingState };

	FProposedMove ProposedMove;
	uint8 Priority = 0;
	REQUIRE(Instance.GenerateMove(Params, ProposedMove, Priority));

	// The mapped path goes from 0 to 20 units over the previous substep, so 200 units a second. Measured from the unmapped fraction
	// it would go from 50 back to 20.
	CHECK(ProposedMove.LinearVelocity.Equals(FVector(200.0, 0.0, 0.0)));
}

TEST_CASE("Mover::BasicMovementModifiers::MoveToDynamicFollowsItsLocationActor", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FBasicModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.TestObject->WantsToMovePct = 0.0f;
	Fixture.TestObject->SetLocation(FVector(-200.0, 0.0, 0.0));
	Fixture.Liaison->Tick(0.1f);
	const FVector StartLocation = Fixture.LastLocation();
	REQUIRE(StartLocation.Equals(FVector(-200.0, 0.0, 0.0)));

	// An actor without a root component is at the world origin.
	AActor* LocationActor = NewObject<AActor>(GetTransientPackage());
	LocationActor->AddToRoot();
	ON_SCOPE_EXIT
	{
		LocationActor->RemoveFromRoot();
		LocationActor->MarkAsGarbage();
	};
	REQUIRE(LocationActor->GetActorLocation().IsZero());

	TSharedPtr<FMoveToDynamicModifierData> Data = MakeShared<FMoveToDynamicModifierData>();
	Data->StartLocation = StartLocation;
	Data->TargetLocation = FVector(0.0, 5000.0, 0.0);
	Data->LocationActor = LocationActor;
	const FMoverInstanceHandle Handle = Fixture.QueueModifier(UMoveToDynamicModifierLogic::StaticClass(), Data);
	REQUIRE(Handle.IsValid());

	// The target follows the actor rather than the queued TargetLocation: 200 units in a second.
	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(FVector(200.0, 0.0, 0.0)));
	const FMoveToDynamicModifierData* ActiveData = Fixture.FindActiveData<FMoveToDynamicModifierData>(Handle);
	REQUIRE(ActiveData != nullptr);
	CHECK(ActiveData->TargetLocation.IsZero());
}

TEST_CASE("Mover::BasicMovementModifiers::MoveToDataNetSerializesExactly", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FMoveToDynamicModifierData Original;
	Original.StartLocation = FVector(1.234567, -2.345678, 3.456789);
	Original.TargetLocation = FVector(-9.876543, 8.765432, -7.654321);
	Original.bRestrictSpeedToExpected = true;
	Original.MoveSettings.Priority = 9;
	Original.DurationMs = 1234.5;
	CHECK(NetSerializesExactly(Original));
}

TEST_CASE("Mover::BasicMovementModifiers::JumpToCoversItsDistanceAndHeightOverItsDuration", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FBasicModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.TestObject->WantsToMovePct = 0.0f;
	Fixture.Liaison->Tick(0.1f);
	const FVector StartLocation = Fixture.LastLocation();

	TSharedPtr<FJumpToModifierData> Data = MakeShared<FJumpToModifierData>();
	CHECK(Data->DurationMs == 1000.0);
	CHECK(Data->MoveSettings.MixMode == EMoveMixMode::OverrideVelocity);
	Data->JumpDistance = 100.0f;
	Data->JumpHeight = 40.0f;
	Data->bUseActorRotation = false;
	Data->JumpRotation = FRotator(0.0, 90.0, 0.0);
	int32 NumTicks = 10;

	SECTION("One second")
	{
	}

	SECTION("Two seconds")
	{
		Data->DurationMs = 2000.0;
		NumTicks = 20;
	}

	const FMoverInstanceHandle Handle = Fixture.QueueModifier(UJumpToModifierLogic::StaticClass(), Data);
	REQUIRE(Handle.IsValid());

	// Halfway, the actor is at the peak; at the end it has covered the distance and is back at its starting height.
	for (int32 TickIndex = 0; TickIndex < NumTicks / 2; ++TickIndex)
	{
		Fixture.Liaison->Tick(0.1f);
	}
	CHECK(Fixture.LastLocation().Equals(StartLocation + FVector(0.0, 50.0, 40.0), 0.01));

	for (int32 TickIndex = NumTicks / 2; TickIndex < NumTicks; ++TickIndex)
	{
		Fixture.Liaison->Tick(0.1f);
	}
	CHECK(Fixture.IsActive(Handle));
	CHECK(Fixture.LastLocation().Equals(StartLocation + FVector(0.0, 100.0, 0.0), 0.01));

	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(Fixture.IsActive(Handle));
}

TEST_CASE("Mover::BasicMovementModifiers::JumpToDataNetSerializesExactly", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FJumpToModifierData Original;
	Original.JumpDistance = 123.456f;
	Original.JumpHeight = 78.9f;
	Original.DurationMs = 750.0;

	SECTION("Facing the actor's way")
	{
	}

	SECTION("Along a given rotation")
	{
		Original.bUseActorRotation = false;
		Original.JumpRotation = FRotator(1.0, 2.0, 3.0);
	}

	CHECK(NetSerializesExactly(Original));
}

TEST_CASE("Mover::BasicMovementModifiers::TransformTrajectoryFollowsThePathForItsLength", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FBasicModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.TestObject->WantsToMovePct = 1.0f;
	Fixture.Liaison->Tick(0.1f);
	const FVector StartLocation = Fixture.LastLocation();

	TSharedPtr<FTransformTrajectoryModifierData> Data = MakeShared<FTransformTrajectoryModifierData>();
	CHECK(Data->DurationMs < 0.0);
	CHECK(Data->MoveSettings.MixMode == EMoveMixMode::OverrideAll);
	Data->Trajectory.Samples.Add(MakeTrajectorySample(StartLocation, FQuat::Identity, 0.0f));
	Data->Trajectory.Samples.Add(MakeTrajectorySample(StartLocation + FVector(0.0, 50.0, 0.0), FQuat::Identity, 0.5f));
	const FMoverInstanceHandle Handle = Fixture.QueueModifier(UTransformTrajectoryModifierLogic::StaticClass(), Data);
	REQUIRE(Handle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(FVector(0.0, 100.0, 0.0)));
	CHECK(Fixture.LastLocation().Equals(StartLocation + FVector(0.0, 10.0, 0.0)));

	// The activation adopted the trajectory's length as its duration.
	const FTransformTrajectoryModifierData* ActiveData = Fixture.FindActiveData<FTransformTrajectoryModifierData>(Handle);
	REQUIRE(ActiveData != nullptr);
	CHECK(ActiveData->DurationMs == 500.0);

	for (int32 TickIndex = 1; TickIndex < 5; ++TickIndex)
	{
		Fixture.Liaison->Tick(0.1f);
	}
	CHECK(Fixture.LastLocation().Equals(StartLocation + FVector(0.0, 50.0, 0.0)));

	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(Fixture.IsActive(Handle));
	CHECK(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));
}

TEST_CASE("Mover::BasicMovementModifiers::TransformTrajectoryCanCorrectDrift", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FBasicModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.TestObject->WantsToMovePct = 0.0f;
	Fixture.Liaison->Tick(0.1f);
	const FVector ActorLocation = Fixture.LastLocation();

	// The path runs 20 units to the side of the actor.
	TSharedPtr<FTransformTrajectoryModifierData> Data = MakeShared<FTransformTrajectoryModifierData>();
	Data->Trajectory.Samples.Add(MakeTrajectorySample(ActorLocation + FVector(0.0, 0.0, 20.0), FQuat::Identity, 0.0f));
	Data->Trajectory.Samples.Add(MakeTrajectorySample(ActorLocation + FVector(100.0, 0.0, 20.0), FQuat::Identity, 1.0f));
	FVector ExpectedVelocity;

	SECTION("Correcting drift, it heads for the path")
	{
		ExpectedVelocity = FVector(100.0, 0.0, 200.0);
	}

	SECTION("Without correction, it moves parallel to it")
	{
		Data->bCorrectDrift = false;
		ExpectedVelocity = FVector(100.0, 0.0, 0.0);
	}

	REQUIRE(Fixture.QueueModifier(UTransformTrajectoryModifierLogic::StaticClass(), Data).IsValid());
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(ExpectedVelocity));
}

TEST_CASE("Mover::BasicMovementModifiers::TransformTrajectoryAngularVelocityIsInTheActorsFrame", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	// Pitched nose up, then rolling about the actor's own forward axis: away from upright, a world-space delta would turn it wrongly.
	const FQuat StartFacing = FRotator(90.0, 0.0, 0.0).Quaternion();
	const FQuat EndFacing = StartFacing * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(90.0));

	UTransformTrajectoryModifierLogic* Logic = NewObject<UTransformTrajectoryModifierLogic>(GetTransientPackage());
	TSharedRef<FTransformTrajectoryModifierData> Data = MakeShared<FTransformTrajectoryModifierData>();
	Data->Trajectory.Samples.Add(MakeTrajectorySample(FVector::ZeroVector, StartFacing, 0.0f));
	Data->Trajectory.Samples.Add(MakeTrajectorySample(FVector::ZeroVector, EndFacing, 1.0f));
	Data->StartSimTimeMs = 0.0;
	Data->DurationMs = 1000.0;
	const FMovementModifierInstance Instance(Data, Logic);

	FMoverTickStartData StartingState;
	FMoverDefaultSyncState& SyncState = StartingState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	SyncState.SetTransforms_WorldSpace(FVector::ZeroVector, StartFacing.Rotator(), FVector::ZeroVector, FVector::ZeroVector);

	FMoverSimContext SimContext;
	FMoverTimeStep TimeStep;
	TimeStep.BaseSimTimeMs = 0.0;
	TimeStep.StepMs = 100.0f;
	const FInstancedMovementModifierGenerateMoveParams Params{ SimContext, TimeStep, StartingState };

	FProposedMove ProposedMove;
	uint8 Priority = 0;
	REQUIRE(Instance.GenerateMove(Params, ProposedMove, Priority));

	// Mover's applier turns the actor to where the trajectory has it at the end of the substep.
	const FQuat ExpectedFacing = Data->Trajectory.GetSampleAtTime(0.1f, /*bExtrapolate*/ false).Facing;
	const FQuat AppliedFacing = UMovementUtils::ApplyAngularVelocityToQuat(SyncState.GetOrientation_WorldSpace().Quaternion(), ProposedMove.AngularVelocityDegrees, 0.1f);
	CHECK(AppliedFacing.Equals(ExpectedFacing, 1.e-4));
}

TEST_CASE("Mover::BasicMovementModifiers::TransformTrajectoryStopsSamplingAtAShorterDuration", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	// A second-long path covering 100 units, cut short to a quarter second.
	UTransformTrajectoryModifierLogic* Logic = NewObject<UTransformTrajectoryModifierLogic>(GetTransientPackage());
	TSharedRef<FTransformTrajectoryModifierData> Data = MakeShared<FTransformTrajectoryModifierData>();
	Data->Trajectory.Samples.Add(MakeTrajectorySample(FVector::ZeroVector, FQuat::Identity, 0.0f));
	Data->Trajectory.Samples.Add(MakeTrajectorySample(FVector(100.0, 0.0, 0.0), FQuat::Identity, 1.0f));
	Data->bCorrectDrift = false;
	Data->StartSimTimeMs = 0.0;
	Data->DurationMs = 250.0;
	const FMovementModifierInstance Instance(Data, Logic);

	FMoverTickStartData StartingState;
	FMoverDefaultSyncState& SyncState = StartingState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	SyncState.SetTransforms_WorldSpace(FVector(20.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::ZeroVector, FVector::ZeroVector);

	// The last substep, from 200 ms, runs past the duration. It covers the path up to 250 ms, at 25 units, rather than to 300 ms.
	FMoverSimContext SimContext;
	FMoverTimeStep TimeStep;
	TimeStep.BaseSimTimeMs = 200.0;
	TimeStep.StepMs = 100.0f;
	const FInstancedMovementModifierGenerateMoveParams Params{ SimContext, TimeStep, StartingState };

	FProposedMove ProposedMove;
	uint8 Priority = 0;
	REQUIRE(Instance.GenerateMove(Params, ProposedMove, Priority));
	CHECK(ProposedMove.LinearVelocity.Equals(FVector(50.0, 0.0, 0.0)));
}

TEST_CASE("Mover::BasicMovementModifiers::TransformTrajectoryDataNetSerializesExactly", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FTransformTrajectoryModifierData Original;
	Original.Trajectory.Samples.Add(MakeTrajectorySample(FVector(1.234567, 2.345678, 3.456789), FRotator(10.0, 20.0, 30.0).Quaternion(), 0.0f));
	Original.Trajectory.Samples.Add(MakeTrajectorySample(FVector(-4.567891, 5.678912, -6.789123), FRotator(-40.0, 50.0, -60.0).Quaternion(), 0.75f));
	Original.bCorrectDrift = false;
	Original.DurationMs = 750.0;
	CHECK(NetSerializesExactly(Original));

	FTransformTrajectoryModifierData Different = Original;
	Different.Trajectory.Samples[1].TimeInSeconds = 0.8f;
	CHECK_FALSE(Different == Original);

	FTransformTrajectoryModifierData DifferentSettings = Original;
	DifferentSettings.MoveSettings.Priority = Original.MoveSettings.Priority + 1;
	CHECK_FALSE(DifferentSettings == Original);
}

TEST_CASE("Mover::BasicMovementModifiers::LaunchAppliesItsVelocityAfterForcingTheMode", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FBasicModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.TestObject->WantsToMovePct = 1.0f;
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.TestObject->LastSyncState.MovementMode == MoveForwardModeName);

	TSharedPtr<FLaunchModifierData> Data = MakeShared<FLaunchModifierData>();
	CHECK(Data->DurationMs == 0.0);
	CHECK(Data->MoveSettings.MixMode == EMoveMixMode::OverrideVelocity);
	Data->LaunchVelocity = FVector(0.0, 0.0, 300.0);
	Data->ForceMovementMode = CoastModeName;
	const FMoverInstanceHandle Handle = Fixture.QueueModifier(ULaunchModifierLogic::StaticClass(), Data);
	REQUIRE(Handle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.TestObject->LastSyncState.MovementMode == CoastModeName);
	CHECK(Fixture.LastVelocity().Equals(FVector(0.0, 0.0, 300.0)));

	// It lasts one substep, and coasting carries the velocity on.
	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(Fixture.IsActive(Handle));
	CHECK(Fixture.LastVelocity().Equals(FVector(0.0, 0.0, 300.0)));
}

TEST_CASE("Mover::BasicMovementModifiers::LaunchDataNetSerializesExactly", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FLaunchModifierData Original;
	Original.LaunchVelocity = FVector(12.345678, -0.000123, 987.654321);

	SECTION("Without a forced mode")
	{
	}

	SECTION("With a forced mode")
	{
		Original.ForceMovementMode = TEXT("Falling");
	}

	CHECK(NetSerializesExactly(Original));
}

TEST_CASE("Mover::BasicMovementModifiers::MultiJumpJumpsInTheAirUntilItRunsOut", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FBasicModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	REQUIRE(Fixture.Simulation->GetBlackboard_Mutable() != nullptr);
	SetOnWalkableFloor(*Fixture.Simulation, false);
	Fixture.TestObject->WantsToMovePct = 1.0f;
	Fixture.Liaison->Tick(0.1f);

	TSharedPtr<FMultiJumpModifierData> Data = MakeShared<FMultiJumpModifierData>();
	CHECK(Data->DurationMs < 0.0);
	CHECK(Data->MoveSettings.MixMode == EMoveMixMode::OverrideVelocity);
	Data->MaximumInAirJumps = 2;
	Data->UpwardsSpeed = 300.0f;
	const FMoverInstanceHandle Handle = Fixture.QueueModifier(UMultiJumpModifierLogic::StaticClass(), Data);
	REQUIRE(Handle.IsValid());

	// A jump keeps the velocity away from up and replaces the rest.
	Fixture.TestObject->bWantsToJump = true;
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 300.0)));
	const FMultiJumpModifierData* ActiveData = Fixture.FindActiveData<FMultiJumpModifierData>(Handle);
	REQUIRE(ActiveData != nullptr);
	CHECK(ActiveData->JumpsInAirRemaining == 1);

	// Without the input it proposes nothing.
	Fixture.TestObject->bWantsToJump = false;
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));
	CHECK(Fixture.IsActive(Handle));

	// The last in-air jump ends it.
	Fixture.TestObject->bWantsToJump = true;
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 300.0)));
	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(Fixture.IsActive(Handle));
	CHECK(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));
}

TEST_CASE("Mover::BasicMovementModifiers::MultiJumpFromTheFloorIsntAnInAirJumpAndLandingEndsIt", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FBasicModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	REQUIRE(Fixture.Simulation->GetBlackboard_Mutable() != nullptr);
	SetOnWalkableFloor(*Fixture.Simulation, true);
	Fixture.Liaison->Tick(0.1f);

	TSharedPtr<FMultiJumpModifierData> Data = MakeShared<FMultiJumpModifierData>();
	Data->MaximumInAirJumps = 1;
	Data->UpwardsSpeed = 300.0f;
	const FMoverInstanceHandle Handle = Fixture.QueueModifier(UMultiJumpModifierLogic::StaticClass(), Data);
	REQUIRE(Handle.IsValid());

	Fixture.TestObject->bWantsToJump = true;
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(FVector(0.0, 0.0, 300.0)));
	const FMultiJumpModifierData* ActiveData = Fixture.FindActiveData<FMultiJumpModifierData>(Handle);
	REQUIRE(ActiveData != nullptr);
	CHECK(ActiveData->JumpsInAirRemaining == 1);

	// In the air, then landing.
	Fixture.TestObject->bWantsToJump = false;
	SetOnWalkableFloor(*Fixture.Simulation, false);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.IsActive(Handle));

	SetOnWalkableFloor(*Fixture.Simulation, true);
	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(Fixture.IsActive(Handle));
}

TEST_CASE("Mover::BasicMovementModifiers::MultiJumpSpendsOneJumpPerPressThroughRerunsAndSubsteps", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	UMultiJumpModifierLogic* Logic = NewObject<UMultiJumpModifierLogic>(GetTransientPackage());
	TSharedRef<FMultiJumpModifierData> Data = MakeShared<FMultiJumpModifierData>();
	Data->MaximumInAirJumps = 2;
	Data->UpwardsSpeed = 300.0f;
	Data->StartSimTimeMs = 0.0;
	const FMovementModifierInstance Instance(Data, Logic);

	// In the air (no blackboard, so no floor), with the jump pressed for the whole frame.
	FMoverTickStartData StartingState;
	FMoverDefaultSyncState& SyncState = StartingState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	SyncState.SetTransforms_WorldSpace(FVector::ZeroVector, FRotator::ZeroRotator, FVector(100.0, 0.0, 0.0), FVector::ZeroVector);
	StartingState.InputCmd.InputCollection.FindOrAddMutableDataByType<FCharacterDefaultInputs>().bIsJumpJustPressed = true;

	FMoverSimContext SimContext;
	FMoverTimeStep TimeStep;
	TimeStep.ServerFrame = 0;
	TimeStep.BaseSimTimeMs = 0.0;
	TimeStep.StepMs = 50.0f;
	uint8 Priority = 0;

	// The first substep, at sim time zero, jumps.
	FProposedMove FirstMove;
	REQUIRE(Instance.GenerateMove({ SimContext, TimeStep, StartingState }, FirstMove, Priority));
	CHECK(FirstMove.LinearVelocity.Equals(FVector(100.0, 0.0, 300.0)));
	CHECK(Data->JumpsInAirRemaining == 1);

	// A fully refunded re-run of it proposes the same jump without spending another, or handing the spent one back.
	FProposedMove RerunMove;
	REQUIRE(Instance.GenerateMove({ SimContext, TimeStep, StartingState }, RerunMove, Priority));
	CHECK(RerunMove.LinearVelocity.Equals(FirstMove.LinearVelocity));
	CHECK(Data->JumpsInAirRemaining == 1);

	// The frame's next substep sees the same press and spends nothing.
	TimeStep.BaseSimTimeMs = 50.0;
	FProposedMove LaterSubstepMove;
	CHECK_FALSE(Instance.GenerateMove({ SimContext, TimeStep, StartingState }, LaterSubstepMove, Priority));
	CHECK(Data->JumpsInAirRemaining == 1);

	// A press in the next frame spends the last jump and ends the activation.
	TimeStep.ServerFrame = 1;
	TimeStep.BaseSimTimeMs = 100.0;
	FProposedMove NextFrameMove;
	CHECK(Instance.GenerateMove({ SimContext, TimeStep, StartingState }, NextFrameMove, Priority));
	CHECK(Data->JumpsInAirRemaining == 0);
	CHECK(Data->DurationMs == 0.0);
}

TEST_CASE("Mover::BasicMovementModifiers::MultiJumpDataNetSerializesExactly", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FMultiJumpModifierData Original;
	Original.MaximumInAirJumps = 3;
	Original.UpwardsSpeed = 654.321f;
	Original.JumpsInAirRemaining = 2;
	Original.TimeOfLastJumpMs = 1234.5;
	Original.FrameOfLastJump = 42;
	CHECK(NetSerializesExactly(Original));

	FMultiJumpModifierData DifferentFrame = Original;
	DifferentFrame.FrameOfLastJump = 43;
	CHECK_FALSE(DifferentFrame == Original);
}

TEST_CASE("Mover::BasicMovementModifiers::RootMotionAttributeEndsItselfWithoutAMoverComponent", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FBasicModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.TestObject->WantsToMovePct = 1.0f;
	Fixture.Liaison->Tick(0.1f);

	TSharedPtr<FRootMotionAttributeModifierData> Data = MakeShared<FRootMotionAttributeModifierData>();
	CHECK(Data->DurationMs < 0.0);
	CHECK(Data->MoveSettings.MixMode == EMoveMixMode::OverrideAll);
	const FMoverInstanceHandle Handle = Fixture.QueueModifier(URootMotionAttributeModifierLogic::StaticClass(), Data);
	REQUIRE(Handle.IsValid());

	// The test object isn't a UMoverComponent, so there's no mesh to read: it proposes nothing and ends rather than lasting forever.
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));
	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(Fixture.IsActive(Handle));
}

TEST_CASE("Mover::BasicMovementModifiers::RootMotionAttributeReportsTheMeshAttributeTag", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	const URootMotionAttributeModifierLogic* Logic = GetDefault<URootMotionAttributeModifierLogic>();
	const FRootMotionAttributeModifierData Data;
	CHECK(Logic->HasGameplayTag(Data, Mover_AnimRootMotion_MeshAttribute, /*bExactMatch*/ true));
	CHECK(Logic->HasGameplayTag(Data, Mover_AnimRootMotion, /*bExactMatch*/ false));
	CHECK_FALSE(Logic->HasGameplayTag(Data, Mover_AnimRootMotion_Montage, /*bExactMatch*/ false));
}

TEST_CASE("Mover::BasicMovementModifiers::RootMotionAttributeDataLeavesTheResimCacheLocal", "[Mover][InstancedMovementModifier][MoveProposer][BasicModifiers]")
{
	FRootMotionAttributeModifierData Original;
	Original.bConstrainWorldRotToMovementPlane = false;
	Original.bDidAttrHaveRootMotionForResim = true;
	Original.LocalRootMotionForResim.SetTranslation(FVector(1.0, 2.0, 3.0));
	CHECK(NetSerializesExactly(Original));

	// The cache isn't compared, so machines that sampled different meshes don't disagree over it.
	FRootMotionAttributeModifierData Other = Original;
	Other.bDidAttrHaveRootMotionForResim = false;
	Other.LocalRootMotionForResim = FTransform::Identity;
	CHECK(Other == Original);

	Other.bConstrainWorldRotToMovementPlane = true;
	CHECK_FALSE(Other == Original);
}
