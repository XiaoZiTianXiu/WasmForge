// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/BoxComponent.h"
#include "DefaultMovementSet/InstantMovementEffects/VelocityEffects.h"
#include "MoveLibrary/MovementMixer.h"
#include "MoverTestMoveProposerFixture.h"
#include "MoverTestTypes.h"

#include <catch2/catch_test_macros.hpp>

using UE::Mover::Test::FMoveProposerTestFixture;

TEST_CASE("Mover::ModifierMoveProposer::AdditiveVelocityMixesWithModeMove", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	FMoveProposerTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	// UMoveForwardMode moves along +X at 100 units per second.
	Fixture.TestObject->WantsToMovePct = 1.0f;
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));

	const FMoverInstanceHandle Handle = Fixture.QueueVelocity(FVector(0.0, 50.0, 0.0), 250.0);
	REQUIRE(Handle.IsValid());

	// The proposed velocity is added to the mode's on the tick the modifier starts, and the mode moves the object with the sum.
	const FVector LocationBefore = Fixture.LastLocation();
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(FVector(100.0, 50.0, 0.0)));
	CHECK(Fixture.LastLocation().Equals(LocationBefore + FVector(10.0, 5.0, 0.0)));

	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(FVector(100.0, 50.0, 0.0)));
	CHECK(Fixture.LastLocation().Equals(LocationBefore + FVector(30.0, 15.0, 0.0)));

	// 250 ms against 100 ms ticks: retired at the start of the fourth tick, so that tick moves with the mode's velocity alone.
	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(Fixture.IsActive(Handle));
	CHECK(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));
	CHECK(Fixture.LastLocation().Equals(LocationBefore + FVector(40.0, 15.0, 0.0)));
}

TEST_CASE("Mover::ModifierMoveProposer::AdditiveVelocitiesStack", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	FMoveProposerTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	Fixture.TestObject->WantsToMovePct = 0.0f;
	REQUIRE(Fixture.QueueVelocity(FVector(0.0, 50.0, 0.0), -1.0).IsValid());
	REQUIRE(Fixture.QueueVelocity(FVector(0.0, 0.0, 20.0), -1.0).IsValid());

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(FVector(0.0, 50.0, 20.0)));
}

TEST_CASE("Mover::ModifierMoveProposer::OverrideVelocityReplacesModeMove", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	FMoveProposerTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.TestObject->WantsToMovePct = 1.0f;

	SECTION("A single override replaces the mode's velocity")
	{
		REQUIRE(Fixture.QueueVelocity(FVector(0.0, 0.0, 30.0), -1.0, EMoveMixMode::OverrideVelocity).IsValid());
		Fixture.Liaison->Tick(0.1f);
		CHECK(Fixture.LastVelocity().Equals(FVector(0.0, 0.0, 30.0)));
	}

	SECTION("An override discards additive proposals, whatever their order")
	{
		REQUIRE(Fixture.QueueVelocity(FVector(0.0, 50.0, 0.0), -1.0).IsValid());
		REQUIRE(Fixture.QueueVelocity(FVector(0.0, 0.0, 30.0), -1.0, EMoveMixMode::OverrideVelocity).IsValid());
		REQUIRE(Fixture.QueueVelocity(FVector(0.0, 70.0, 0.0), -1.0).IsValid());
		Fixture.Liaison->Tick(0.1f);
		CHECK(Fixture.LastVelocity().Equals(FVector(0.0, 0.0, 30.0)));
	}

	SECTION("Of conflicting overrides, the highest priority wins")
	{
		REQUIRE(Fixture.QueueVelocity(FVector(0.0, 0.0, 30.0), -1.0, EMoveMixMode::OverrideVelocity, /*Priority*/ 2).IsValid());
		REQUIRE(Fixture.QueueVelocity(FVector(0.0, 0.0, 60.0), -1.0, EMoveMixMode::OverrideVelocity, /*Priority*/ 5).IsValid());
		REQUIRE(Fixture.QueueVelocity(FVector(0.0, 0.0, 90.0), -1.0, EMoveMixMode::OverrideVelocity, /*Priority*/ 1).IsValid());
		Fixture.Liaison->Tick(0.1f);
		CHECK(Fixture.LastVelocity().Equals(FVector(0.0, 0.0, 60.0)));
	}

	SECTION("Of conflicting overrides with equal priority, the earliest to start wins")
	{
		REQUIRE(Fixture.QueueVelocity(FVector(0.0, 0.0, 30.0), -1.0, EMoveMixMode::OverrideVelocity).IsValid());
		Fixture.Liaison->Tick(0.1f);
		REQUIRE(Fixture.LastVelocity().Equals(FVector(0.0, 0.0, 30.0)));

		REQUIRE(Fixture.QueueVelocity(FVector(0.0, 0.0, 60.0), -1.0, EMoveMixMode::OverrideVelocity).IsValid());
		Fixture.Liaison->Tick(0.1f);
		CHECK(Fixture.LastVelocity().Equals(FVector(0.0, 0.0, 30.0)));
	}
}

TEST_CASE("Mover::ModifierMoveProposer::OnlyProposerLogicGeneratesMoves", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	UTestVelocityModifier* ProposerLogic = NewObject<UTestVelocityModifier>(GetTransientPackage());
	UTestSimpleModifier* PlainLogic = NewObject<UTestSimpleModifier>(GetTransientPackage());
	CHECK(ProposerLogic->Implements<UMoveProposer>());
	CHECK_FALSE(PlainLogic->Implements<UMoveProposer>());

	TSharedRef<FTestVelocityModifierData> ProposerData = MakeShared<FTestVelocityModifierData>();
	ProposerData->Velocity = FVector(1.0, 2.0, 3.0);
	ProposerData->MixMode = EMoveMixMode::OverrideVelocity;
	ProposerData->Priority = 7;
	const FMovementModifierInstance ProposerInstance(ProposerData, ProposerLogic);
	const FMovementModifierInstance PlainInstance(MakeShared<FTestSimpleModifierData>(), PlainLogic);

	FMoverSimContext SimContext;
	FMoverTimeStep TimeStep;
	FMoverTickStartData StartingState;
	const FInstancedMovementModifierGenerateMoveParams Params{ SimContext, TimeStep, StartingState };

	FProposedMove ProposedMove;
	uint8 Priority = 0;
	REQUIRE(ProposerInstance.GenerateMove(Params, ProposedMove, Priority));
	CHECK(ProposedMove.LinearVelocity.Equals(FVector(1.0, 2.0, 3.0)));
	CHECK(ProposedMove.MixMode == EMoveMixMode::OverrideVelocity);
	CHECK(Priority == 7);

	FProposedMove UntouchedMove;
	UntouchedMove.LinearVelocity = FVector(9.0, 9.0, 9.0);
	CHECK_FALSE(PlainInstance.GenerateMove(Params, UntouchedMove, Priority));
	CHECK(UntouchedMove.LinearVelocity.Equals(FVector(9.0, 9.0, 9.0)));
}

TEST_CASE("Mover::ModifierMoveProposer::PreferredModeOnlyOnFirstSubstep", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	FMoveProposerTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	UTestPreferredModeModifier* Logic = NewObject<UTestPreferredModeModifier>(GetTransientPackage());
	Logic->PreferredModeName = TurnClockwiseModeName;
	Fixture.Simulation->RegisterModifierLogicObject(Logic);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.TestObject->LastSyncState.MovementMode == MoveForwardModeName);

	const FMoverInstanceHandle Handle = Fixture.TestObject->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(UTestPreferredModeModifier::StaticClass()));
	REQUIRE(Handle.IsValid());

	// The modifier's first substep switches to its preferred mode.
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.TestObject->LastSyncState.MovementMode == TurnClockwiseModeName);

	// It keeps naming that mode, but later substeps don't honor it, so a change out of the mode sticks.
	Fixture.TestObject->QueueModeChange({ MoveForwardModeName, /*bShouldReenter*/ false });
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.TestObject->LastSyncState.MovementMode == MoveForwardModeName);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.TestObject->LastSyncState.MovementMode == MoveForwardModeName);

	REQUIRE(Fixture.IsActive(Handle));
	CHECK(Logic->GenerateMoveModeNames.Num() == 3);
}

TEST_CASE("Mover::ModifierMoveProposer::ModeChangeQueuedWithModifierAppliesBeforeItsFirstMove", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	FMoveProposerTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	UTestPreferredModeModifier* Logic = NewObject<UTestPreferredModeModifier>(GetTransientPackage());
	Fixture.Simulation->RegisterModifierLogicObject(Logic);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.TestObject->LastSyncState.MovementMode == MoveForwardModeName);

	// Queued together between ticks, the alternative to a preferred mode: the mode change is applied before the substep in which
	// the modifier starts, so even its first move is generated in the new mode.
	Fixture.TestObject->QueueModeChange({ TurnClockwiseModeName, /*bShouldReenter*/ false });
	REQUIRE(Fixture.TestObject->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(UTestPreferredModeModifier::StaticClass())).IsValid());

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.TestObject->LastSyncState.MovementMode == TurnClockwiseModeName);
	REQUIRE(Logic->GenerateMoveModeNames.Num() == 1);
	CHECK(Logic->GenerateMoveModeNames[0] == TurnClockwiseModeName);
}

TEST_CASE("Mover::ModifierMoveProposer::AnimRootMotionOverrideKeepsVerticalVelocityInModesThatSkipIt", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	FMoveProposerTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.TestObject->WantsToMovePct = 1.0f;

	UTestOverrideAllModifier* Logic = NewObject<UTestOverrideAllModifier>(GetTransientPackage());
	Logic->Velocity = FVector(0.0, 30.0, 50.0);
	Fixture.Simulation->RegisterModifierLogicObject(Logic);

	UBaseMovementMode* ForwardMode = Fixture.TestObject->MovementModes.FindChecked(MoveForwardModeName);
	FVector ExpectedVelocity;

	SECTION("A root motion override in a mode that skips vertical root motion keeps the mode's vertical velocity")
	{
		// Like the falling modes.
		ForwardMode->GameplayTags.AddTag(Mover_SkipVerticalAnimRootMotion);
		Logic->bIsAnimRootMotion = true;
		ExpectedVelocity = FVector(0.0, 30.0, 0.0);
	}

	SECTION("A root motion override in a mode that doesn't skip it overrides everything")
	{
		Logic->bIsAnimRootMotion = true;
		ExpectedVelocity = FVector(0.0, 30.0, 50.0);
	}

	SECTION("An override that isn't root motion overrides everything, whatever the mode")
	{
		ForwardMode->GameplayTags.AddTag(Mover_SkipVerticalAnimRootMotion);
		ExpectedVelocity = FVector(0.0, 30.0, 50.0);
	}

	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));

	REQUIRE(Fixture.TestObject->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(UTestOverrideAllModifier::StaticClass())).IsValid());
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(ExpectedVelocity));
}

TEST_CASE("Mover::ModifierMoveProposer::InTickInstantEffectsAreScheduledForTheCurrentStepByDefault", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	FMoveProposerTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Simulation->ConsumeQueuedInstantMovementEffects();

	FMoverTimeStep TimeStep;
	TimeStep.BaseSimTimeMs = 700.0;
	bool bExpectFixedDt = false;

	SECTION("By frame when the step has one")
	{
		TimeStep.ServerFrame = 7;
		bExpectFixedDt = true;
	}

	SECTION("By time when it doesn't")
	{
		TimeStep.ServerFrame = INDEX_NONE;
	}

	Fixture.Simulation->QueueInstantMovementEffect_Internal(TimeStep, MakeShared<FMovementModifierFinishVelocityEffect>());

	const TArray<FScheduledInstantMovementEffect> Staged = Fixture.Simulation->ConsumeQueuedInstantMovementEffects();
	REQUIRE(Staged.Num() == 1);
	CHECK(Staged[0].SchedulingInfo.bIsFixedDt == bExpectFixedDt);
	CHECK(Staged[0].SchedulingInfo.ShouldExecuteAtTimeStep(TimeStep));
}

TEST_CASE("Mover::ModifierMoveProposer::FinishVelocityEffectAppliesTheSameOnAsyncSimulations", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	FMoverSyncState SyncState;
	FMoverDefaultSyncState& DefaultSyncState = SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	DefaultSyncState.SetTransforms_WorldSpace(FVector(1.0, 2.0, 3.0), FRotator::ZeroRotator, FVector(0.0, 50.0, 0.0), FVector::ZeroVector);

	FMovementModifierFinishVelocityEffect Effect;
	FApplyMovementEffectParams_Async Params;
	FMoverTickStartData StartingState;
	FMoverTimeStep TimeStep;
	Params.Simulation = nullptr;
	Params.StartState = &StartingState;
	Params.TimeStep = &TimeStep;

	// MaintainVelocity changes nothing, so it reports that it didn't apply.
	CHECK_FALSE(Effect.ApplyMovementEffect_Async(Params, SyncState));
	CHECK(DefaultSyncState.GetVelocity_WorldSpace().Equals(FVector(0.0, 50.0, 0.0)));

	Effect.Settings.FinishVelocityMode = EMovementModifierFinishVelocityMode::ClampVelocity;
	Effect.Settings.ClampVelocity = 20.0f;
	CHECK(Effect.ApplyMovementEffect_Async(Params, SyncState));
	CHECK(DefaultSyncState.GetVelocity_WorldSpace().Equals(FVector(0.0, 20.0, 0.0)));
	CHECK(DefaultSyncState.GetLocation_WorldSpace().Equals(FVector(1.0, 2.0, 3.0)));
}

TEST_CASE("Mover::ModifierMoveProposer::FinishVelocitySettingsCompareOnlyTheValueTheModeUses", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	FMovementModifierFinishVelocitySettings A;
	FMovementModifierFinishVelocitySettings B;
	A.FinishVelocityMode = B.FinishVelocityMode = EMovementModifierFinishVelocityMode::ClampVelocity;
	A.ClampVelocity = B.ClampVelocity = 20.0f;

	// SetVelocity isn't replicated in this mode, so a replicated copy can't be told apart by it.
	A.SetVelocity = FVector(1.0, 2.0, 3.0);
	CHECK(A == B);

	B.ClampVelocity = 25.0f;
	CHECK_FALSE(A == B);
}

TEST_CASE("Mover::ModifierMoveProposer::BaseLogicReadsItsDataFromADerivedDataType", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	FMoveProposerTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Simulation->RegisterModifierLogicObject(NewObject<UTestScaledVelocityModifier>(GetTransientPackage()));
	Fixture.TestObject->WantsToMovePct = 0.0f;

	// UTestVelocityModifier::GenerateMove reads FTestVelocityModifierData from the activation's FTestScaledVelocityModifierData.
	TSharedPtr<FTestScaledVelocityModifierData> Data = MakeShared<FTestScaledVelocityModifierData>();
	Data->Velocity = FVector(0.0, 20.0, 0.0);
	Data->Scale = 3.0;
	REQUIRE(Fixture.QueueModifier(UTestScaledVelocityModifier::StaticClass(), Data).IsValid());

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().Equals(FVector(0.0, 60.0, 0.0)));
}

TEST_CASE("Mover::ModifierMoveProposer::EffectsQueuedByModifierCallbacksApplyBeforeMovesAreGenerated", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	FMoveProposerTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Simulation->RegisterModifierLogicObject(NewObject<UTestStartingVelocityModifier>(GetTransientPackage()));

	// Moving along +X at 100 units per second, then coasting so that velocity persists.
	Fixture.TestObject->WantsToMovePct = 1.0f;
	Fixture.Liaison->Tick(0.1f);
	Fixture.StartCoasting();
	REQUIRE(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));

	TSharedPtr<FTestStartingVelocityModifierData> Stopper = MakeShared<FTestStartingVelocityModifierData>();
	Stopper->bSetVelocityOnDeactivation = true;
	Stopper->DurationMs = 100.0;
	REQUIRE(Fixture.QueueModifier(UTestStartingVelocityModifier::StaticClass(), Stopper).IsValid());

	TSharedPtr<FTestStartingVelocityModifierData> Keeper = MakeShared<FTestStartingVelocityModifierData>();
	Keeper->bProposeStartingVelocity = true;
	REQUIRE(Fixture.QueueModifier(UTestStartingVelocityModifier::StaticClass(), Keeper).IsValid());

	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));

	// The stopper ends at the start of this tick, and the velocity effect its deactivation queues applies before the keeper proposes
	// the starting velocity, so the keeper's override keeps the object stopped instead of restoring the old velocity.
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().IsNearlyZero());
}

TEST_CASE("Mover::ModifierMoveProposer::FinishVelocityEffectKeepsTheWorldIntentOnARotatedBase", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	UBoxComponent* Base = NewObject<UBoxComponent>(GetTransientPackage());
	REQUIRE(Base != nullptr);

	FMoverSyncState SyncState;
	FMoverDefaultSyncState& DefaultSyncState = SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	DefaultSyncState.SetTransforms_WorldSpace(FVector(100.0, 0.0, 0.0), FRotator::ZeroRotator, FVector(0.0, 50.0, 0.0), FVector::ZeroVector, Base);
	DefaultSyncState.MoveDirectionIntent = FVector(1.0, 0.0, 0.0);
	REQUIRE(DefaultSyncState.GetMovementBase() == Base);
	REQUIRE(DefaultSyncState.GetIntent_WorldSpace().Equals(FVector(1.0, 0.0, 0.0)));

	// The base turns after the capture. Applying the effect re-captures it, which must not turn the intent with it.
	Base->SetWorldRotation(FRotator(0.0, 90.0, 0.0));

	FMovementModifierFinishVelocityEffect Effect;
	Effect.Settings.FinishVelocityMode = EMovementModifierFinishVelocityMode::SetVelocity;
	Effect.Settings.SetVelocity = FVector::ZeroVector;

	FApplyMovementEffectParams_Async Params;
	FMoverTickStartData StartingState;
	FMoverTimeStep TimeStep;
	Params.Simulation = nullptr;
	Params.StartState = &StartingState;
	Params.TimeStep = &TimeStep;

	REQUIRE(Effect.ApplyMovementEffect_Async(Params, SyncState));
	REQUIRE(DefaultSyncState.GetCapturedMovementBaseQuat().Equals(FRotator(0.0, 90.0, 0.0).Quaternion()));
	CHECK(DefaultSyncState.GetVelocity_WorldSpace().IsNearlyZero());
	CHECK(DefaultSyncState.GetIntent_WorldSpace().Equals(FVector(1.0, 0.0, 0.0)));
}

TEST_CASE("Mover::ModifierMoveProposer::QueuedDataCopiedFromARunningActivationStartsAfresh", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	FMoveProposerTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.TestObject->WantsToMovePct = 0.0f;

	const FMoverInstanceHandle FirstHandle = Fixture.QueueVelocity(FVector(0.0, 50.0, 0.0), -1.0);
	REQUIRE(FirstHandle.IsValid());
	for (int32 TickIndex = 0; TickIndex < 5; ++TickIndex)
	{
		Fixture.Liaison->Tick(0.1f);
	}

	// A copy of the running activation's data, as Get Active Modifier Data returns, carries that activation's start time.
	const FTestVelocityModifierData* RunningData = Fixture.FindActiveData<FTestVelocityModifierData>(FirstHandle);
	REQUIRE(RunningData != nullptr);
	const double RunningStartSimTimeMs = RunningData->StartSimTimeMs;
	TSharedPtr<FTestVelocityModifierData> Copy = MakeShared<FTestVelocityModifierData>(*RunningData);
	Copy->DurationMs = 150.0;
	REQUIRE(Copy->StartSimTimeMs >= 0.0);

	const FMoverInstanceHandle CopyHandle = Fixture.QueueModifier(UTestVelocityModifier::StaticClass(), Copy);
	REQUIRE(CopyHandle.IsValid());
	Fixture.Liaison->Tick(0.1f);
	const FTestVelocityModifierData* CopyData = Fixture.FindActiveData<FTestVelocityModifierData>(CopyHandle);
	REQUIRE(CopyData != nullptr);
	CHECK(CopyData->StartSimTimeMs > RunningStartSimTimeMs);

	// Started a tick ago with 150 ms to run, so it's still active; with the copied start time it would have expired.
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.IsActive(CopyHandle));
}

TEST_CASE("Mover::ModifierMoveProposer::EffectsQueuedFromPostMovementWaitInTheRolledBackQueue", "[Mover][InstancedMovementModifier][MoveProposer]")
{
	FMoveProposerTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Simulation->RegisterModifierLogicObject(NewObject<UTestStartingVelocityModifier>(GetTransientPackage()));

	Fixture.TestObject->WantsToMovePct = 1.0f;
	Fixture.Liaison->Tick(0.1f);
	Fixture.StartCoasting();
	REQUIRE(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));

	TSharedPtr<FTestStartingVelocityModifierData> Data = MakeShared<FTestStartingVelocityModifierData>();
	Data->bSetVelocityOnPostMovement = true;
	REQUIRE(Fixture.QueueModifier(UTestStartingVelocityModifier::StaticClass(), Data).IsValid());

	// The effect queued after the tick's last movement leaves the simulation's queue, which a rollback doesn't touch, for the state
	// machine's, which drops effects issued after the frame it rolls back to.
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Simulation->ConsumeQueuedInstantMovementEffects().IsEmpty());
	CHECK(Fixture.LastVelocity().Equals(FVector(100.0, 0.0, 0.0)));

	// It still applies on the next tick.
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastVelocity().IsNearlyZero());
}
