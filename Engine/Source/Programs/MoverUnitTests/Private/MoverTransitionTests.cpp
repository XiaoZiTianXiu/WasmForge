// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverTestObject.h"
#include "MoverTestBackendLiaison.h"
#include "MoverTestTransitions.h"
#include "MoverTestTypes.h"
#include "MoveForwardMode.h"
#include "TurnClockwiseMode.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

namespace
{
	constexpr float TransitionTestDeltaTime = 0.1f;

	/** Adds a test transition, unarmed, to a test object's mode */
	UTestMovementModeTransition* AddModeTransition(UMoverTestObject& TestObj, FName FromModeName, FName ToModeName)
	{
		UBaseMovementMode* FromMode = TestObj.MovementModes.FindChecked(FromModeName);
		UTestMovementModeTransition* Transition = NewObject<UTestMovementModeTransition>(FromMode);
		Transition->TargetModeName = ToModeName;
		FromMode->Transitions.Add(Transition);
		return Transition;
	}

	/** Adds a test transition, unarmed, to a test object's global transitions */
	UTestMovementModeTransition* AddGlobalTransition(UMoverTestObject& TestObj, FName ToModeName)
	{
		UTestMovementModeTransition* Transition = NewObject<UTestMovementModeTransition>(&TestObj);
		Transition->TargetModeName = ToModeName;
		TestObj.Transitions.Add(Transition);
		return Transition;
	}

	/** Ticks once so the starting mode is active, then clears the events that produced */
	void TickToStartingMode(UMoverTestObject& TestObj, UMoverTestBackendLiaison& Liaison)
	{
		Liaison.Tick(TransitionTestDeltaTime);
		TestObj.ReceivedPreviousModeNames.Empty();
		TestObj.ReceivedNewModeNames.Empty();
	}
}

TEST_CASE("Mover::Workflow::ModeTransitionSwitchesModeAndHandsOverRemainingTime", "[Mover][Workflow][Transition]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UTestMovementModeTransition* Transition = AddModeTransition(*TestObj, MoveForwardModeName, TurnClockwiseModeName);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TestObj->WantsToMovePct = 1.0f;
	TestObj->WantsToTurnPct = 1.0f;

	// While unarmed, the transition is evaluated once per tick but never triggers
	TickToStartingMode(*TestObj, *Liaison);
	CHECK(TestObj->LastSyncState.MovementMode == MoveForwardModeName);
	CHECK(Transition->NumEvaluations == 1);
	CHECK(Transition->NumTriggers == 0);

	const FVector LocationBeforeTransition = TestObj->GetLocation();
	const FRotator RotationBeforeTransition = TestObj->GetRotation();

	Transition->bIsArmed = true;
	Liaison->Tick(TransitionTestDeltaTime);

	CHECK(TestObj->LastSyncState.MovementMode == TurnClockwiseModeName);
	CHECK(Transition->NumTriggers == 1);

	REQUIRE(TestObj->ReceivedPreviousModeNames.Num() == 1);
	REQUIRE(TestObj->ReceivedNewModeNames.Num() == 1);
	CHECK(TestObj->ReceivedPreviousModeNames[0] == MoveForwardModeName);
	CHECK(TestObj->ReceivedNewModeNames[0] == TurnClockwiseModeName);

	// Triggering replaces MoveForward's simulation tick, so it doesn't move. TurnClockwise then simulates the whole step.
	const FMoverDefaultSyncState* SyncState = TestObj->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	REQUIRE(SyncState != nullptr);
	CHECK(SyncState->GetLocation_WorldSpace().Equals(LocationBeforeTransition, KINDA_SMALL_NUMBER));

	const float TurnRate = GetDefault<UTurnClockwiseMode>()->TurnRate;
	const float ExpectedYaw = RotationBeforeTransition.Yaw + TurnRate * TransitionTestDeltaTime;
	CHECK(SyncState->GetOrientation_WorldSpace().Yaw == Catch::Approx(ExpectedYaw).margin(0.01f));

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::UnarmedTransitionsNeverTrigger", "[Mover][Workflow][Transition]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	// Several transitions registered on the active mode, globally, and on an inactive mode, none of them armed
	UTestMovementModeTransition* ForwardTransitionA = AddModeTransition(*TestObj, MoveForwardModeName, TurnClockwiseModeName);
	UTestMovementModeTransition* ForwardTransitionB = AddModeTransition(*TestObj, MoveForwardModeName, TurnClockwiseModeName);
	UTestMovementModeTransition* GlobalTransition = AddGlobalTransition(*TestObj, TurnClockwiseModeName);
	UTestMovementModeTransition* TurnTransition = AddModeTransition(*TestObj, TurnClockwiseModeName, MoveForwardModeName);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TestObj->WantsToMovePct = 1.0f;
	TickToStartingMode(*TestObj, *Liaison);

	const FVector LocationBeforeTicks = TestObj->GetLocation();

	constexpr int32 NumTicks = 3;
	for (int32 TickIndex = 0; TickIndex < NumTicks; ++TickIndex)
	{
		Liaison->Tick(TransitionTestDeltaTime);
		CHECK(TestObj->LastSyncState.MovementMode == MoveForwardModeName);
	}

	CHECK(TestObj->ReceivedNewModeNames.IsEmpty());

	// Everything that applies to the active mode is evaluated once per tick, including the starting tick, but nothing triggers
	CHECK(ForwardTransitionA->NumEvaluations == NumTicks + 1);
	CHECK(ForwardTransitionB->NumEvaluations == NumTicks + 1);
	CHECK(GlobalTransition->NumEvaluations == NumTicks + 1);
	CHECK(ForwardTransitionA->NumTriggers == 0);
	CHECK(ForwardTransitionB->NumTriggers == 0);
	CHECK(GlobalTransition->NumTriggers == 0);

	// Transitions on an inactive mode aren't evaluated at all
	CHECK(TurnTransition->NumEvaluations == 0);
	CHECK(TurnTransition->NumTriggers == 0);

	// MoveForward simulated every step in full
	const float Speed = GetDefault<UMoveForwardMode>()->Speed;
	const FVector ExpectedLocation = LocationBeforeTicks + TestObj->GetRotation().Vector() * Speed * TransitionTestDeltaTime * NumTicks;
	CHECK(TestObj->GetLocation().Equals(ExpectedLocation, KINDA_SMALL_NUMBER));

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::FirstEligibleModeTransitionWins", "[Mover][Workflow][Transition]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);

	SECTION("Both transitions eligible")
	{
		UTestMovementModeTransition* FirstTransition = AddModeTransition(*TestObj, MoveForwardModeName, TurnClockwiseModeName);
		UTestMovementModeTransition* SecondTransition = AddModeTransition(*TestObj, MoveForwardModeName, TurnClockwiseModeName);

		Liaison->Initialize(TestObj);
		TickToStartingMode(*TestObj, *Liaison);
		const int32 SecondEvaluationsBefore = SecondTransition->NumEvaluations;

		FirstTransition->bIsArmed = true;
		SecondTransition->bIsArmed = true;
		Liaison->Tick(TransitionTestDeltaTime);

		CHECK(TestObj->LastSyncState.MovementMode == TurnClockwiseModeName);
		CHECK(FirstTransition->NumTriggers == 1);

		// Evaluation stops at the first transition that triggers, so the second isn't evaluated or triggered
		CHECK(SecondTransition->NumEvaluations == SecondEvaluationsBefore);
		CHECK(SecondTransition->NumTriggers == 0);
	}

	SECTION("First transition armed but not eligible")
	{
		// Targeting the current mode without bAllowModeReentry doesn't count, so evaluation moves on to the next transition
		UTestMovementModeTransition* FirstTransition = AddModeTransition(*TestObj, MoveForwardModeName, MoveForwardModeName);
		UTestMovementModeTransition* SecondTransition = AddModeTransition(*TestObj, MoveForwardModeName, TurnClockwiseModeName);

		Liaison->Initialize(TestObj);
		TickToStartingMode(*TestObj, *Liaison);

		FirstTransition->bIsArmed = true;
		SecondTransition->bIsArmed = true;
		Liaison->Tick(TransitionTestDeltaTime);

		CHECK(TestObj->LastSyncState.MovementMode == TurnClockwiseModeName);
		CHECK(FirstTransition->NumTriggers == 0);
		CHECK(SecondTransition->NumTriggers == 1);
	}

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::FirstEligibleGlobalTransitionWins", "[Mover][Workflow][Transition]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UTestMovementModeTransition* FirstTransition = AddGlobalTransition(*TestObj, TurnClockwiseModeName);
	UTestMovementModeTransition* SecondTransition = AddGlobalTransition(*TestObj, TurnClockwiseModeName);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TickToStartingMode(*TestObj, *Liaison);

	FirstTransition->bIsArmed = true;
	SecondTransition->bIsArmed = true;
	Liaison->Tick(TransitionTestDeltaTime);

	CHECK(TestObj->LastSyncState.MovementMode == TurnClockwiseModeName);
	CHECK(FirstTransition->NumTriggers == 1);

	// The second one is skipped while the first triggers, then targets the current mode for the rest of the step, so it never triggers
	CHECK(SecondTransition->NumTriggers == 0);

	REQUIRE(TestObj->ReceivedNewModeNames.Num() == 1);
	CHECK(TestObj->ReceivedNewModeNames[0] == TurnClockwiseModeName);

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::GlobalTransitionSwitchesMode", "[Mover][Workflow][Transition]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UTestMovementModeTransition* GlobalTransition = AddGlobalTransition(*TestObj, TurnClockwiseModeName);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TickToStartingMode(*TestObj, *Liaison);
	CHECK(TestObj->LastSyncState.MovementMode == MoveForwardModeName);
	CHECK(GlobalTransition->NumEvaluations == 1);
	CHECK(GlobalTransition->NumTriggers == 0);

	GlobalTransition->bIsArmed = true;
	Liaison->Tick(TransitionTestDeltaTime);

	CHECK(TestObj->LastSyncState.MovementMode == TurnClockwiseModeName);

	// It's evaluated again in TurnClockwise for the rest of the step, but targeting the current mode doesn't trigger it again
	CHECK(GlobalTransition->NumTriggers == 1);

	REQUIRE(TestObj->ReceivedNewModeNames.Num() == 1);
	CHECK(TestObj->ReceivedNewModeNames[0] == TurnClockwiseModeName);

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::ModeTransitionTakesPrecedenceOverGlobalTransition", "[Mover][Workflow][Transition]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UTestMovementModeTransition* ModeTransition = AddModeTransition(*TestObj, MoveForwardModeName, TurnClockwiseModeName);
	UTestMovementModeTransition* GlobalTransition = AddGlobalTransition(*TestObj, TurnClockwiseModeName);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TickToStartingMode(*TestObj, *Liaison);

	ModeTransition->bIsArmed = true;
	GlobalTransition->bIsArmed = true;
	Liaison->Tick(TransitionTestDeltaTime);

	CHECK(TestObj->LastSyncState.MovementMode == TurnClockwiseModeName);
	CHECK(ModeTransition->NumTriggers == 1);
	CHECK(GlobalTransition->NumTriggers == 0);

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::TransitionToCurrentModeRequiresAllowModeReentry", "[Mover][Workflow][Transition]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UTestMovementModeTransition* Transition = AddModeTransition(*TestObj, MoveForwardModeName, MoveForwardModeName);
	Transition->bAllowModeReentry = false;

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TestObj->WantsToMovePct = 1.0f;
	TickToStartingMode(*TestObj, *Liaison);

	const FVector LocationBeforeTick = TestObj->GetLocation();

	Transition->bIsArmed = true;
	Liaison->Tick(TransitionTestDeltaTime);

	CHECK(TestObj->LastSyncState.MovementMode == MoveForwardModeName);
	CHECK(Transition->NumTriggers == 0);
	CHECK(TestObj->ReceivedNewModeNames.IsEmpty());

	// The transition was ignored, so MoveForward simulated the whole step
	const float Speed = GetDefault<UMoveForwardMode>()->Speed;
	const FVector ExpectedLocation = LocationBeforeTick + TestObj->GetRotation().Vector() * Speed * TransitionTestDeltaTime;
	CHECK(TestObj->GetLocation().Equals(ExpectedLocation, KINDA_SMALL_NUMBER));

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::TransitionWithAllowModeReentryTriggersWithoutReenteringMode", "[Mover][Workflow][Transition]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	// First-substep-only so it doesn't trigger again in every remaining substep
	UTestMovementModeTransition* Transition = AddModeTransition(*TestObj, MoveForwardModeName, MoveForwardModeName);
	Transition->bAllowModeReentry = true;
	Transition->bFirstSubStepOnly = true;

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TestObj->WantsToMovePct = 1.0f;
	TickToStartingMode(*TestObj, *Liaison);

	const FVector LocationBeforeTick = TestObj->GetLocation();

	Transition->bIsArmed = true;
	Liaison->Tick(TransitionTestDeltaTime);

	CHECK(TestObj->LastSyncState.MovementMode == MoveForwardModeName);
	CHECK(Transition->NumTriggers == 1);

	// Triggering doesn't exit and reenter the mode, so no mode-changed event is emitted
	CHECK(TestObj->ReceivedNewModeNames.IsEmpty());

	// The step was given back to MoveForward, which simulated all of it
	const float Speed = GetDefault<UMoveForwardMode>()->Speed;
	const FVector ExpectedLocation = LocationBeforeTick + TestObj->GetRotation().Vector() * Speed * TransitionTestDeltaTime;
	CHECK(TestObj->GetLocation().Equals(ExpectedLocation, KINDA_SMALL_NUMBER));

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::FirstSubStepOnlyTransitionIsSkippedInLaterSubsteps", "[Mover][Workflow][Transition]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UTestMovementModeTransition* ForwardToTurn = AddModeTransition(*TestObj, MoveForwardModeName, TurnClockwiseModeName);
	UTestMovementModeTransition* TurnToForward = AddModeTransition(*TestObj, TurnClockwiseModeName, MoveForwardModeName);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);

	TestObj->WantsToTurnPct = 1.0f;

	// MoveForward switches to TurnClockwise in the first substep and gives back the whole step, so TurnClockwise runs a second substep
	// with all of it. Its turn shows that second substep happened.
	const float TurnRate = GetDefault<UTurnClockwiseMode>()->TurnRate;
	auto CheckTurnClockwiseSimulatedSecondSubstep = [TestObj, TurnRate](const FRotator& RotationBeforeTick)
	{
		CHECK(TestObj->LastSyncState.MovementMode == TurnClockwiseModeName);
		CHECK(TestObj->GetRotation().Yaw == Catch::Approx(RotationBeforeTick.Yaw + TurnRate * TransitionTestDeltaTime).margin(0.01f));
	};

	SECTION("First-substep-only transition is skipped")
	{
		TurnToForward->bFirstSubStepOnly = true;

		Liaison->Initialize(TestObj);
		TickToStartingMode(*TestObj, *Liaison);
		const FRotator RotationBeforeTick = TestObj->GetRotation();

		ForwardToTurn->bIsArmed = true;
		TurnToForward->bIsArmed = true;
		Liaison->Tick(TransitionTestDeltaTime);

		CHECK(ForwardToTurn->NumTriggers == 1);
		CheckTurnClockwiseSimulatedSecondSubstep(RotationBeforeTick);

		// Even armed, it isn't considered in the second substep, so the tick ends in TurnClockwise rather than switching back
		CHECK(TurnToForward->NumEvaluations == 0);
		CHECK(TurnToForward->NumTriggers == 0);
	}

	SECTION("Control: a regular transition is evaluated in the second substep")
	{
		// Left unarmed, since an armed regular transition would switch straight back and forth until the refund limit
		TurnToForward->bFirstSubStepOnly = false;

		Liaison->Initialize(TestObj);
		TickToStartingMode(*TestObj, *Liaison);
		const FRotator RotationBeforeTick = TestObj->GetRotation();

		ForwardToTurn->bIsArmed = true;
		Liaison->Tick(TransitionTestDeltaTime);

		CHECK(ForwardToTurn->NumTriggers == 1);
		CheckTurnClockwiseSimulatedSecondSubstep(RotationBeforeTick);

		// The same transition is evaluated once without the flag, so bFirstSubStepOnly is what skips it in the other section
		CHECK(TurnToForward->NumEvaluations == 1);
		CHECK(TurnToForward->NumTriggers == 0);
	}

	Liaison->Uninitialize();
	TestObj->MarkAsGarbage();
}
