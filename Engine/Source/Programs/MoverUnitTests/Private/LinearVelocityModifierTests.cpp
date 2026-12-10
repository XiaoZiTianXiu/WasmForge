// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/InstantMovementEffects/VelocityEffects.h"
#include "DefaultMovementSet/MovementModifiers/LinearVelocityModifier.h"
#include "MoverTestMoveProposerFixture.h"
#include "MoverTestTypes.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::Mover::Test
{
	/** The move proposer fixture with ULinearVelocityModifierLogic also registered. */
	struct FLinearVelocityTestFixture : FMoveProposerTestFixture
	{
		explicit FLinearVelocityTestFixture(const FRotator& InitialRotation = FRotator::ZeroRotator)
			: FMoveProposerTestFixture(InitialRotation)
		{
			if (Simulation)
			{
				Simulation->RegisterModifierLogicObject(NewObject<ULinearVelocityModifierLogic>(GetTransientPackage()));
			}
		}

		FMoverInstanceHandle QueueLinearVelocity(const FVector& Velocity, double DurationMs, EMoveMixMode MixMode = EMoveMixMode::AdditiveVelocity,
			ELinearVelocityModifierSpace VelocitySpace = ELinearVelocityModifierSpace::World) const
		{
			TSharedPtr<FLinearVelocityModifierData> Data = MakeShared<FLinearVelocityModifierData>();
			Data->Velocity = Velocity;
			Data->DurationMs = DurationMs;
			Data->MoveSettings.MixMode = MixMode;
			Data->VelocitySpace = VelocitySpace;
			return QueueModifier(ULinearVelocityModifierLogic::StaticClass(), Data);
		}

		/** Queues an override of Velocity lasting DurationMs, with the given finish velocity. */
		FMoverInstanceHandle QueueOverrideWithFinishVelocity(const FVector& Velocity, double DurationMs, const FMovementModifierFinishVelocitySettings& FinishVelocitySettings) const
		{
			TSharedPtr<FLinearVelocityModifierData> Data = MakeShared<FLinearVelocityModifierData>();
			Data->Velocity = Velocity;
			Data->DurationMs = DurationMs;
			Data->MoveSettings.MixMode = EMoveMixMode::OverrideVelocity;
			Data->MoveSettings.FinishVelocitySettings = FinishVelocitySettings;
			return QueueModifier(ULinearVelocityModifierLogic::StaticClass(), Data);
		}
	};
}

using UE::Mover::Test::CoastModeName;
using UE::Mover::Test::FLinearVelocityTestFixture;

TEST_CASE("Mover::LinearVelocityModifier::RelativeVelocitySpaces", "[Mover][InstancedMovementModifier][MoveProposer][LinearVelocity]")
{
	FLinearVelocityTestFixture Fixture(FRotator(0.0, 90.0, 0.0));
	REQUIRE(Fixture.Simulation != nullptr);

	// UTurnClockwiseMode turns the object without moving it, so the modifier is the only source of linear velocity.
	FModeChangeParams ModeChange;
	ModeChange.DesiredModeName = TurnClockwiseModeName;
	Fixture.TestObject->QueueModeChange(ModeChange);
	Fixture.TestObject->WantsToTurnPct = 1.0f;
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.TestObject->LastSyncState.MovementMode == TurnClockwiseModeName);

	const FVector LocalVelocity(100.0, 0.0, 0.0);

	SECTION("RelativeAtStart keeps the direction the object faced when the modifier started")
	{
		const FRotator OrientationAtStart = Fixture.LastOrientation();
		const FVector ExpectedVelocity = OrientationAtStart.RotateVector(LocalVelocity);

		const FMoverInstanceHandle Handle = Fixture.QueueLinearVelocity(LocalVelocity, -1.0, EMoveMixMode::AdditiveVelocity, ELinearVelocityModifierSpace::RelativeAtStart);
		REQUIRE(Handle.IsValid());
		Fixture.Liaison->Tick(0.1f);
		CHECK(Fixture.LastVelocity().Equals(ExpectedVelocity));

		// The activation now carries the world-space velocity, so replicated and restored copies don't convert it again.
		const FLinearVelocityModifierData* Data = Fixture.FindActiveData<FLinearVelocityModifierData>(Handle);
		REQUIRE(Data != nullptr);
		CHECK(Data->VelocitySpace == ELinearVelocityModifierSpace::World);
		CHECK(Data->Velocity.Equals(ExpectedVelocity));

		Fixture.Liaison->Tick(0.1f);
		REQUIRE_FALSE(Fixture.LastOrientation().Equals(OrientationAtStart));
		CHECK(Fixture.LastVelocity().Equals(ExpectedVelocity));
	}

	SECTION("AlwaysRelative turns with the object")
	{
		REQUIRE(Fixture.QueueLinearVelocity(LocalVelocity, -1.0, EMoveMixMode::AdditiveVelocity, ELinearVelocityModifierSpace::AlwaysRelative).IsValid());

		for (int32 TickIndex = 0; TickIndex < 3; ++TickIndex)
		{
			// The move is generated from the substep's starting state, so it uses the orientation from before the tick turns the object.
			const FRotator OrientationBefore = Fixture.LastOrientation();
			Fixture.Liaison->Tick(0.1f);
			REQUIRE_FALSE(Fixture.LastOrientation().Equals(OrientationBefore));
			CHECK(Fixture.LastVelocity().Equals(OrientationBefore.RotateVector(LocalVelocity)));
		}
	}
}

TEST_CASE("Mover::LinearVelocityModifier::DataNetSerializesExactly", "[Mover][InstancedMovementModifier][MoveProposer][LinearVelocity]")
{
	FLinearVelocityModifierData Original;
	Original.Velocity = FVector(12.345678, -0.000123, 98765.4321);
	Original.VelocitySpace = ELinearVelocityModifierSpace::AlwaysRelative;
	Original.MoveSettings.MixMode = EMoveMixMode::OverrideAll;
	Original.MoveSettings.Priority = 3;
	Original.MoveSettings.FinishVelocitySettings.FinishVelocityMode = EMovementModifierFinishVelocityMode::SetVelocity;
	Original.MoveSettings.FinishVelocitySettings.SetVelocity = FVector(-3.210987, 0.000456, 7654.321);
	Original.StartSimTimeMs = 1500.0;
	Original.DurationMs = 250.0;

	TArray<uint8> Bytes;
	FObjectWriter Writer(Bytes);
	Original.NetSerialize(Writer);

	FLinearVelocityModifierData Loaded;
	FObjectReader Reader(Bytes);
	Loaded.NetSerialize(Reader);
	REQUIRE_FALSE(Reader.IsError());

	// Equality is exact, so anything lossy here would make every replicated copy look like a misprediction.
	CHECK(Loaded == Original);
}

TEST_CASE("Mover::LinearVelocityModifier::FinishVelocityAppliesBeforeTheModeMovesOnTheSubstepItEnds", "[Mover][InstancedMovementModifier][MoveProposer][LinearVelocity]")
{
	FLinearVelocityTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.StartCoasting();
	REQUIRE(Fixture.TestObject->LastSyncState.MovementMode == CoastModeName);
	REQUIRE(Fixture.LastVelocity().IsZero());

	FMovementModifierFinishVelocitySettings FinishVelocity;
	FVector ExpectedVelocity;

	SECTION("MaintainVelocity leaves the last velocity")
	{
		ExpectedVelocity = FVector(0.0, 50.0, 0.0);
	}

	SECTION("SetVelocity replaces it")
	{
		FinishVelocity.FinishVelocityMode = EMovementModifierFinishVelocityMode::SetVelocity;
		FinishVelocity.SetVelocity = FVector(10.0, 0.0, 0.0);
		ExpectedVelocity = FVector(10.0, 0.0, 0.0);
	}

	SECTION("ClampVelocity limits its magnitude")
	{
		FinishVelocity.FinishVelocityMode = EMovementModifierFinishVelocityMode::ClampVelocity;
		FinishVelocity.ClampVelocity = 20.0f;
		ExpectedVelocity = FVector(0.0, 20.0, 0.0);
	}

	const FMoverInstanceHandle Handle = Fixture.QueueOverrideWithFinishVelocity(FVector(0.0, 50.0, 0.0), 250.0, FinishVelocity);
	REQUIRE(Handle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.FindActiveData<FLinearVelocityModifierData>(Handle) != nullptr);
	REQUIRE(Fixture.LastVelocity().Equals(FVector(0.0, 50.0, 0.0)));

	// Retired at the start of the fourth tick. The finish velocity is applied before the mode's move, so the mode both moves with it
	// and carries it on.
	const FVector LocationBefore = Fixture.LastLocation();
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.FindActiveData<FLinearVelocityModifierData>(Handle) == nullptr);
	CHECK(Fixture.LastVelocity().Equals(ExpectedVelocity));
	CHECK(Fixture.LastLocation().Equals(LocationBefore + ExpectedVelocity * 0.1));

	// Applied once: the next tick carries on from it.
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(ExpectedVelocity));
}

TEST_CASE("Mover::LinearVelocityModifier::FinishVelocityAppliesWhenCancelled", "[Mover][InstancedMovementModifier][MoveProposer][LinearVelocity]")
{
	FLinearVelocityTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.StartCoasting();
	REQUIRE(Fixture.TestObject->LastSyncState.MovementMode == CoastModeName);

	FMovementModifierFinishVelocitySettings FinishVelocity;
	FinishVelocity.FinishVelocityMode = EMovementModifierFinishVelocityMode::SetVelocity;
	FinishVelocity.SetVelocity = FVector(0.0, 0.0, 15.0);

	const FMoverInstanceHandle Handle = Fixture.QueueOverrideWithFinishVelocity(FVector(0.0, 50.0, 0.0), -1.0, FinishVelocity);
	REQUIRE(Handle.IsValid());
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.LastVelocity().Equals(FVector(0.0, 50.0, 0.0)));

	Fixture.TestObject->CancelInstancedMovementModifier(Handle);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.FindActiveData<FLinearVelocityModifierData>(Handle) == nullptr);
	CHECK(Fixture.LastVelocity().Equals(FVector(0.0, 0.0, 15.0)));
}

TEST_CASE("Mover::LinearVelocityModifier::FinishVelocityIsNotQueuedForAppliedState", "[Mover][InstancedMovementModifier][MoveProposer][LinearVelocity]")
{
	FLinearVelocityTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	FMovementModifierFinishVelocitySettings FinishVelocity;
	FinishVelocity.FinishVelocityMode = EMovementModifierFinishVelocityMode::SetVelocity;

	REQUIRE(Fixture.QueueOverrideWithFinishVelocity(FVector(0.0, 50.0, 0.0), -1.0, FinishVelocity).IsValid());
	Fixture.Liaison->Tick(0.1f);
	const FMovementModifierInstanceGroup Previous = Fixture.TestObject->LastSyncState.InstancedMovementModifiers;
	REQUIRE(Previous.GetActiveModifiers().Num() == 1);
	Fixture.Simulation->ConsumeQueuedInstantMovementEffects();

	// As when a rollback restores authority state without the activation: the finish velocity is part of that state already.
	FMoverSimContext SimContext;
	SimContext.Simulation = Fixture.Simulation;
	FMoverTimeStep TimeStep;
	TimeStep.ServerFrame = 1;
	TimeStep.BaseSimTimeMs = 100.0;
	FMovementModifierInstanceGroup::ApplyActivationChanges(Previous, FMovementModifierInstanceGroup(), Fixture.Simulation->CopyRegisteredModifierLogicObjects(),
		SimContext, TimeStep, Fixture.TestObject->LastSyncState, Fixture.TestObject->LastAuxState);

	CHECK(Fixture.Simulation->ConsumeQueuedInstantMovementEffects().IsEmpty());
}

TEST_CASE("Mover::LinearVelocityModifier::FinishVelocityIsQueuedThroughTheSimulationsInTickPath", "[Mover][InstancedMovementModifier][MoveProposer][LinearVelocity]")
{
	FLinearVelocityTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	FMovementModifierFinishVelocitySettings FinishVelocity;
	FinishVelocity.FinishVelocityMode = EMovementModifierFinishVelocityMode::SetVelocity;
	FinishVelocity.SetVelocity = FVector(0.0, 0.0, 15.0);

	const FMoverInstanceHandle Handle = Fixture.QueueOverrideWithFinishVelocity(FVector(0.0, 50.0, 0.0), -1.0, FinishVelocity);
	REQUIRE(Handle.IsValid());
	Fixture.Liaison->Tick(0.1f);
	FMovementModifierInstanceGroup Group = Fixture.TestObject->LastSyncState.InstancedMovementModifiers;
	REQUIRE(Group.FindActiveModifier(Handle) != nullptr);

	// Cancelled under a simulation that routes in-tick effects elsewhere, as ChaosMover does: going through the game thread staging
	// queue instead would apply the effect frames late there, as input.
	UTestInTickEffectRecordingSimulation* RecordingSimulation = NewObject<UTestInTickEffectRecordingSimulation>();
	RecordingSimulation->AddToRoot();
	ON_SCOPE_EXIT
	{
		RecordingSimulation->RemoveFromRoot();
		RecordingSimulation->MarkAsGarbage();
	};
	FMoverSimContext SimContext;
	SimContext.Simulation = RecordingSimulation;
	FMoverTimeStep TimeStep;
	TimeStep.ServerFrame = 2;
	TimeStep.BaseSimTimeMs = 200.0;
	FMoverTickStartData StartingState;
	StartingState.SyncState = Fixture.TestObject->LastSyncState;
	StartingState.AuxState = Fixture.TestObject->LastAuxState;
	const FMoverInstanceHandle HandlesToCancel[] = { Handle };
	CHECK(Group.CancelModifiers(HandlesToCancel, SimContext, TimeStep, StartingState, StartingState.SyncState, StartingState.AuxState) == 1);

	REQUIRE(RecordingSimulation->InTickEffects.Num() == 1);
	REQUIRE(RecordingSimulation->InTickEffects[0].IsValid());
	CHECK(RecordingSimulation->InTickEffects[0]->GetScriptStruct() == FMovementModifierFinishVelocityEffect::StaticStruct());
	CHECK(RecordingSimulation->ConsumeQueuedInstantMovementEffects().IsEmpty());
}
