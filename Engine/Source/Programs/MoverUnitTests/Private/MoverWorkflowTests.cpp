// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverTestObject.h"
#include "MoverTestBackendLiaison.h"
#include "MoverTestTypes.h"
#include "MoverTestInstantEffects.h"
#include "MoverTestModifiers.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

TEST_CASE("Mover::Workflow::CreateAndDestroyTestObject", "[Mover][Workflow]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);
	// Verify it implements the interface
	IMoverObjectInterface* MoverObj = Cast<IMoverObjectInterface>(TestObj);
	REQUIRE(MoverObj != nullptr);


	// ── Transform round-trip ──
	const FVector TestLocation(100.0f, 200.0f, 300.0f);
	TestObj->SetLocation(TestLocation);
	CHECK(MoverObj->GetLocation() == TestLocation);

	const FRotator TestRotation(10.0f, 20.0f, 30.0f);
	TestObj->SetRotation(TestRotation);
	CHECK(MoverObj->GetRotation() == TestRotation);
	CHECK(MoverObj->GetQuat() == TestRotation.Quaternion());

	const FVector TestVelocity(500.0f, 0.0f, 100.0f);
	TestObj->SetVelocity(TestVelocity);
	CHECK(MoverObj->GetVelocity() == TestVelocity);

	const FVector TestAngularVelocityDegrees(0.0f, 90.0f, 0.0f);
	TestObj->SetAngularVelocity(TestAngularVelocityDegrees);
	CHECK(MoverObj->GetAngularVelocity() == TestAngularVelocityDegrees);

	// Mark for destruction
	TestObj->MarkAsGarbage();
	SUCCEED("MoverTestObject created, interface verified, and destroyed successfully");
}

TEST_CASE("Mover::Workflow::DispatchesMovementModeChangedEvent", "[Mover][Workflow]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	// The first tick activates the configured starting mode.
	Liaison->Tick(0.1f);
	TestObj->ReceivedPreviousModeNames.Empty();
	TestObj->ReceivedNewModeNames.Empty();

	// Advancing without a queued mode change must not emit a spurious event.
	Liaison->Tick(0.1f);
	CHECK(TestObj->ReceivedPreviousModeNames.IsEmpty());
	CHECK(TestObj->ReceivedNewModeNames.IsEmpty());

	FModeChangeParams ModeChange;
	ModeChange.DesiredModeName = TurnClockwiseModeName;
	TestObj->QueueModeChange(ModeChange);
	Liaison->Tick(0.1f);

	REQUIRE(TestObj->ReceivedPreviousModeNames.Num() == 1);
	REQUIRE(TestObj->ReceivedNewModeNames.Num() == 1);
	CHECK(TestObj->ReceivedPreviousModeNames[0] == MoveForwardModeName);
	CHECK(TestObj->ReceivedNewModeNames[0] == TurnClockwiseModeName);

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::MoveForwardTick", "[Mover][Workflow]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	// Create liaison and attach it to the test object
	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	const float DeltaTime = 0.1f;					// 100 ms
	const float Speed = 100.0f;						// cm/s (default from UMoveForwardMode)
	const float ExpectedDisplacement = Speed * DeltaTime;	// 10.0 cm

	// Set a known starting transform on the test object
	const FVector InitialLocation(100.0f, 200.0f, 0.0f);
	TestObj->SetLocation(InitialLocation);
	TestObj->SetRotation(FRotator::ZeroRotator);	// forward = +X
	TestObj->SetVelocity(FVector::ZeroVector);

	// Full-speed forward input
	TestObj->WantsToMovePct = 1.0f;

	// Execute one tick through the liaison
	Liaison->Tick(DeltaTime);

	// Verify the output on the test object's LastSyncState
	CHECK(TestObj->LastSyncState.MovementMode == MoveForwardModeName);
	const FMoverDefaultSyncState* OutputSync = TestObj->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	REQUIRE(OutputSync != nullptr);

	const FVector ExpectedLocation = InitialLocation + FVector(ExpectedDisplacement, 0.0f, 0.0f);
	constexpr float Tolerance = KINDA_SMALL_NUMBER;

	CHECK(OutputSync->GetLocation_WorldSpace().Equals(ExpectedLocation, Tolerance));
	CHECK(OutputSync->GetVelocity_WorldSpace().Equals(FVector(Speed, 0.0f, 0.0f), Tolerance));
	CHECK(OutputSync->GetOrientation_WorldSpace() == FRotator::ZeroRotator);

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
	SUCCEED("MoveForward mode ticked via liaison and produced correct forward displacement");
}

TEST_CASE("Mover::Workflow::MoveForwardHalfSpeed", "[Mover][Workflow]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	const float DeltaTime = 0.1f;
	const float Speed = 100.0f;
	constexpr float InputScale = 0.5f;
	const float ExpectedDisplacement = Speed * InputScale * DeltaTime;	// 5.0 cm

	const FVector InitialLocation(0.0f, 0.0f, 0.0f);
	TestObj->SetLocation(InitialLocation);
	TestObj->SetRotation(FRotator::ZeroRotator);
	TestObj->SetVelocity(FVector::ZeroVector);

	TestObj->WantsToMovePct = InputScale;

	Liaison->Tick(DeltaTime);

	CHECK(TestObj->LastSyncState.MovementMode == MoveForwardModeName);
	const FMoverDefaultSyncState* OutputSync = TestObj->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	REQUIRE(OutputSync != nullptr);

	const FVector ExpectedLocation = InitialLocation + FVector(ExpectedDisplacement, 0.0f, 0.0f);
	constexpr float Tolerance = KINDA_SMALL_NUMBER;

	CHECK(OutputSync->GetLocation_WorldSpace().Equals(ExpectedLocation, Tolerance));
	CHECK(OutputSync->GetVelocity_WorldSpace().Equals(FVector(Speed * InputScale, 0.0f, 0.0f), Tolerance));

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
	SUCCEED("MoveForward half-speed input via liaison produced correct scaled displacement and velocity");
}

TEST_CASE("Mover::Workflow::MoveForwardThenTurn", "[Mover][Workflow]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	constexpr float DeltaTime = 0.1f;
	constexpr float Speed = 100.0f;
	constexpr float TurnRate = 180.0f;

	// ── Phase 1: Move forward for one tick ──
	TestObj->SetLocation(FVector::ZeroVector);
	TestObj->SetRotation(FRotator::ZeroRotator);
	TestObj->SetVelocity(FVector::ZeroVector);
	TestObj->WantsToMovePct = 1.0f;

	Liaison->Tick(DeltaTime);

	CHECK(TestObj->LastSyncState.MovementMode == MoveForwardModeName);

	const FMoverDefaultSyncState* Sync1 = TestObj->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	REQUIRE(Sync1 != nullptr);
	CHECK(Sync1->GetLocation_WorldSpace().Equals(FVector(Speed * DeltaTime, 0.0f, 0.0f), KINDA_SMALL_NUMBER));
	CHECK(Sync1->GetOrientation_WorldSpace() == FRotator::ZeroRotator);

	// ── Phase 2: Queue transition to TurnClockwise ──
	FModeChangeParams ModeChange;
	ModeChange.DesiredModeName = TurnClockwiseModeName;
	TestObj->QueueModeChange(ModeChange);

	TestObj->WantsToMovePct = 0.0f;
	TestObj->WantsToTurnPct = 0.0f;

	// Tick. The transition consumes the queued mode, activates TurnClockwise,
	Liaison->Tick(DeltaTime);
	CHECK(TestObj->LastSyncState.MovementMode == TurnClockwiseModeName);

	// ── Phase 3: Accumulate rotation over several ticks ──
	TestObj->WantsToTurnPct = 1.0f;
	constexpr int32 NumRotateTicks = 5;
	for (int32 i = 0; i < NumRotateTicks; ++i)
	{
		Liaison->Tick(DeltaTime);
	}

	// After the transition, TurnClockwise has run for NumRotateTicks frames.
	const FMoverDefaultSyncState* Sync2 = TestObj->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	REQUIRE(Sync2 != nullptr);

	const float ExpectedRotationDeg = NumRotateTicks * DeltaTime * TurnRate;	// 5 * 0.1 * 180 = 90 deg
	constexpr float Tolerance = 1.0f;
	CHECK_FALSE(Sync2->GetOrientation_WorldSpace() == FRotator::ZeroRotator);
	CHECK(Sync2->GetOrientation_WorldSpace().Yaw == Catch::Approx(ExpectedRotationDeg).margin(Tolerance));

	// Location should not have moved further during the turn
	CHECK(Sync2->GetLocation_WorldSpace().Equals(FVector(Speed * DeltaTime, 0.0f, 0.0f), KINDA_SMALL_NUMBER));

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
	SUCCEED("Moved forward, transitioned to TurnClockwise mode, and accumulated rotation");
}

TEST_CASE("Mover::Workflow::InstantMovementEffectParams", "[Mover][Workflow]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TSharedPtr<FTestContextAwareInstantEffect> Effect = MakeShared<FTestContextAwareInstantEffect>();
	Effect->ModeToForce = TurnClockwiseModeName;
	TSharedPtr<FTestContextAwareInstantEffect> EffectLog = Effect;
	TestObj->QueueInstantMovementEffect(FQueueInstantMovementEffectParams(Effect));

	Liaison->Tick(0.1f);

	CHECK(EffectLog->ApplyCallCount == 1);
	CHECK(EffectLog->bSawSimulationContext);
	CHECK(TestObj->LastSyncState.MovementMode == TurnClockwiseModeName);

	TSharedPtr<FTestLegacyInstantEffect> LegacyEffect = MakeShared<FTestLegacyInstantEffect>();
	TSharedPtr<FTestLegacyInstantEffect> LegacyEffectLog = LegacyEffect;
	TestObj->QueueInstantMovementEffect(FQueueInstantMovementEffectParams(LegacyEffect));
	Liaison->Tick(0.1f);
	// The standalone harness has no UMoverComponent; this verifies the deprecated overload was dispatched.
	CHECK(LegacyEffectLog->ApplyCallCount == 1);

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::MovementModifierPreMovementParams", "[Mover][Workflow]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TSharedPtr<FTestContextAwareModifier> ContextAwareModifier = MakeShared<FTestContextAwareModifier>();
	TSharedPtr<FTestLegacyModifier> LegacyModifier = MakeShared<FTestLegacyModifier>();
	TSharedPtr<FTestModifierCallLog> ContextCallLog = ContextAwareModifier->CallLog;
	TSharedPtr<FTestModifierCallLog> LegacyCallLog = LegacyModifier->CallLog;
	TestObj->QueueModifier(FQueueModifierParams(ContextAwareModifier));
	TestObj->QueueModifier(FQueueModifierParams(LegacyModifier));

	constexpr float DeltaTime = 0.1f;
	constexpr float StepMilliseconds = DeltaTime * 1000.0f;
	constexpr int32 NumTicks = 3;
	for (int32 TickIndex = 0; TickIndex < NumTicks; ++TickIndex)
	{
		Liaison->Tick(DeltaTime);
	}

	CHECK(ContextCallLog->ActivationCallCount == 1);
	CHECK(LegacyCallLog->ActivationCallCount == 1);
	REQUIRE(ContextCallLog->PreMovementCallCount == NumTicks);
	CHECK(ContextCallLog->ContextSimulationCallCount == NumTicks);
	CHECK(ContextCallLog->ServerFrames == TArray<int32>({ 0, 1, 2 }));
	REQUIRE(ContextCallLog->StepMilliseconds.Num() == NumTicks);
	for (float StepMillisecondsReceived : ContextCallLog->StepMilliseconds)
	{
		CHECK(StepMillisecondsReceived == Catch::Approx(StepMilliseconds));
	}
	CHECK(LegacyCallLog->PreMovementCallCount == NumTicks);
	CHECK(ContextCallLog->PostMovementCallCount == NumTicks);
	CHECK(ContextCallLog->PostContextSimulationCallCount == NumTicks);
	CHECK(ContextCallLog->PostServerFrames == TArray<int32>({ 0, 1, 2 }));
	CHECK(ContextCallLog->PostStepMilliseconds.Num() == NumTicks);
	for (float StepMillisecondsReceived : ContextCallLog->PostStepMilliseconds)
	{
		CHECK(StepMillisecondsReceived == Catch::Approx(StepMilliseconds));
	}
	CHECK(LegacyCallLog->PostMovementCallCount == NumTicks);

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
	SUCCEED("Movement modifier params and legacy forwarding survived multiple ticks");
}

TEST_CASE("Mover::Workflow::MovementModifierCancellation", "[Mover][Workflow]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TSharedPtr<FTestContextAwareModifier> QueuedModifier = MakeShared<FTestContextAwareModifier>();
	TSharedPtr<FTestModifierCallLog> QueuedCallLog = QueuedModifier->CallLog;
	const FMovementModifierHandle QueuedHandle = TestObj->QueueModifier(FQueueModifierParams(QueuedModifier));
	REQUIRE(QueuedHandle.IsValid());

	// Cancellation before the next tick removes the modifier from the queue, so it must never enter its
	// lifecycle at all: FlushModifierArrays activates queued modifiers directly, so assert that no activation
	// or deactivation occurred rather than relying on the movement callbacks alone.
	TestObj->CancelModifier(QueuedHandle);
	TestObj->CancelModifier(FMovementModifierHandle());
	Liaison->Tick(0.1f);
	CHECK(QueuedCallLog->ActivationCallCount == 0);
	CHECK(QueuedCallLog->DeactivationCallCount == 0);
	CHECK(QueuedCallLog->PreMovementCallCount == 0);
	CHECK(QueuedCallLog->PostMovementCallCount == 0);

	TSharedPtr<FTestLegacyModifier> ActiveModifier = MakeShared<FTestLegacyModifier>();
	TSharedPtr<FTestModifierCallLog> ActiveCallLog = ActiveModifier->CallLog;
	const FMovementModifierHandle ActiveHandle = TestObj->QueueModifier(FQueueModifierParams(ActiveModifier));
	REQUIRE(ActiveHandle.IsValid());

	Liaison->Tick(0.1f);
	CHECK(ActiveCallLog->ActivationCallCount == 1);
	CHECK(ActiveCallLog->PreMovementCallCount == 1);

	// Cancellation of an active modifier stops future movement callbacks during the tick. The modifier remains in the
	// active list until it can be removed during a subsequent tick.
	TestObj->CancelModifier(ActiveHandle);
	Liaison->Tick(0.1f);
	Liaison->Tick(0.1f);
	CHECK(ActiveCallLog->PreMovementCallCount == 1);
	CHECK(ActiveCallLog->DeactivationCallCount == 1);

	TSharedPtr<FTestContextAwareModifier> SubsequentModifier = MakeShared<FTestContextAwareModifier>();
	TSharedPtr<FTestModifierCallLog> SubsequentCallLog = SubsequentModifier->CallLog;
	TestObj->QueueModifier(FQueueModifierParams(SubsequentModifier));
	Liaison->Tick(0.1f);
	CHECK(SubsequentCallLog->ActivationCallCount == 1);
	CHECK(SubsequentCallLog->PreMovementCallCount == 1);

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
	SUCCEED("Movement modifier cancellation removed queued and active modifiers without stopping later ticks");
}

TEST_CASE("Mover::Workflow::TurnClockwiseWhilePitched", "[Mover][Workflow]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	constexpr float DeltaTime = 0.1f;
	constexpr float TurnRate = 180.0f;					// deg/s, default from UTurnClockwiseMode
	constexpr float InitialPitch = 30.0f;
	constexpr int32 NumTurnTicks = 5;
	constexpr float ExpectedTurnDeg = NumTurnTicks * DeltaTime * TurnRate;	// 5 * 0.1 * 180 = 90 deg

	// Pitching the object up tilts its up axis InitialPitch degrees away from world +Z, which is what
	// makes a turn about that axis distinguishable from a world-space yaw.
	const FRotator InitialRotation(InitialPitch, 0.0f, 0.0f);
	const FQuat InitialQuat = InitialRotation.Quaternion();
	const FVector InitialUpAxis = InitialQuat.GetUpVector();

	const FVector InitialLocation = FVector::ZeroVector;
	TestObj->SetLocation(InitialLocation);
	TestObj->SetRotation(InitialRotation);
	TestObj->SetVelocity(FVector::ZeroVector);

	// No linear input in this test, so any location change would be a defect.
	TestObj->WantsToMovePct = 0.0f;
	TestObj->WantsToTurnPct = 0.0f;

	// Transition out of the default MoveForward mode. This tick consumes the queued mode and turn
	// input is still zero, so no rotation should accumulate yet.
	FModeChangeParams ModeChange;
	ModeChange.DesiredModeName = TurnClockwiseModeName;
	TestObj->QueueModeChange(ModeChange);

	Liaison->Tick(DeltaTime);
	REQUIRE(TestObj->LastSyncState.MovementMode == TurnClockwiseModeName);

	const FMoverDefaultSyncState* SyncAfterTransition = TestObj->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	REQUIRE(SyncAfterTransition != nullptr);
	CHECK(SyncAfterTransition->GetOrientation_WorldSpace().Equals(InitialRotation, KINDA_SMALL_NUMBER));

	// Turn at full rate about the pitched up axis.
	TestObj->WantsToTurnPct = 1.0f;
	for (int32 TickIndex = 0; TickIndex < NumTurnTicks; ++TickIndex)
	{
		Liaison->Tick(DeltaTime);
	}

	const FMoverDefaultSyncState* OutputSync = TestObj->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	REQUIRE(OutputSync != nullptr);

	const FRotator FinalRotation = OutputSync->GetOrientation_WorldSpace();
	const FQuat FinalQuat = FinalRotation.Quaternion();

	// The turn is a body-frame rotation, so the expected result is the starting orientation composed
	// with a rotation about its own local up axis.
	const FQuat ExpectedQuat = InitialQuat * FQuat(FVector::UpVector, FMath::DegreesToRadians(ExpectedTurnDeg));
	CHECK(FinalQuat.Equals(ExpectedQuat, KINDA_SMALL_NUMBER));

	// Rotating about the up axis cannot move the up axis. A world +Z yaw would swing it sideways.
	CHECK(FinalQuat.GetUpVector().Equals(InitialUpAxis, KINDA_SMALL_NUMBER));

	// Inspect the accumulated world-space rotation directly: ExpectedTurnDeg about the pitched up
	// axis, which sits InitialPitch degrees off world +Z.
	FQuat AccumulatedTurn = FinalQuat * InitialQuat.Inverse();
	AccumulatedTurn.Normalize();

	CHECK(FMath::RadiansToDegrees(AccumulatedTurn.GetAngle()) == Catch::Approx(ExpectedTurnDeg).margin(0.1f));
	CHECK(AccumulatedTurn.GetRotationAxis().Equals(InitialUpAxis, KINDA_SMALL_NUMBER));
	CHECK(FVector::DotProduct(AccumulatedTurn.GetRotationAxis(), FVector::UpVector)
		== Catch::Approx(FMath::Cos(FMath::DegreesToRadians(InitialPitch))).margin(KINDA_SMALL_NUMBER));

	// Turning a pitched object about its own up axis trades pitch for roll. A world +Z implementation
	// would instead leave Pitch at InitialPitch with Roll at zero.
	CHECK(FinalRotation.Pitch == Catch::Approx(0.0f).margin(0.1f));
	CHECK(FinalRotation.Yaw == Catch::Approx(ExpectedTurnDeg).margin(0.1f));
	CHECK(FinalRotation.Roll == Catch::Approx(InitialPitch).margin(0.1f));

	CHECK(OutputSync->GetLocation_WorldSpace().Equals(InitialLocation, KINDA_SMALL_NUMBER));

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
	SUCCEED("Turned clockwise about the object's pitched up axis rather than world +Z");
}
