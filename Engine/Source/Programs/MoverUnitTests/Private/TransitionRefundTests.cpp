// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverTestBackendLiaison.h"
#include "MoverTestInstancedModifiers.h"
#include "MoverTestLayeredMoves.h"
#include "MoverTestModifiers.h"
#include "MoverTestObject.h"
#include "MoverTestTransitions.h"
#include "MoverTestTypes.h"
#include "MoveForwardMode.h"
#include "TurnClockwiseMode.h"
#include "LayeredMoveBase.h"
#include "LayeredMoveGroup.h"
#include "MovementModifier.h"
#include "MovementModifierLogic.h"
#include "DefaultMovementSet/LayeredMoves/LaunchMove.h"
#include "MoverTypes.h"
#include "MoverSimulation.h"
#include "MoverSimulationTypes.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

// A Transition triggering a mode change refunds the whole substep, and the substep is re-run with the new mode from the same sim
// time. Layered moves (UE-229896) and movement modifiers (UE-414839) that already count as finished at that time, because they
// were started in the refunded substep and last a single frame, must still be active for the re-run, so the frame behaves as it
// would have without the transition.
//
// These tests CHECK-and-guard rather than REQUIRE once the liaison is initialized, so a failure doesn't skip the teardown and
// leave the liaison bound for the rest of the test binary run.

namespace UE::Mover::Test::TransitionRefund
{
	constexpr float DeltaTime = 0.1f;
	constexpr double OneFrameMs = DeltaTime * 1000.0f;	// The step the liaison ticks, in float as it computes it

	/** Adds an unarmed test transition between two modes */
	UTestMovementModeTransition* AddTransition(UMoverTestObject& TestObj, FName FromModeName, FName ToModeName)
	{
		UBaseMovementMode* FromMode = TestObj.MovementModes.FindChecked(FromModeName);
		UTestMovementModeTransition* Transition = NewObject<UTestMovementModeTransition>(FromMode);
		Transition->TargetModeName = ToModeName;
		FromMode->Transitions.Add(Transition);
		return Transition;
	}

	/** A one-frame time step starting at BaseSimTimeMs, for driving a layered move or modifier group directly */
	FMoverTimeStep MakeTimeStep(double BaseSimTimeMs)
	{
		FMoverTimeStep TimeStep;
		TimeStep.ServerFrame = 0;
		TimeStep.BaseSimTimeMs = BaseSimTimeMs;
		TimeStep.StepMs = DeltaTime * 1000.0f;
		return TimeStep;
	}

	FVector GetSyncStateVelocity(const UMoverTestObject& TestObj)
	{
		const FMoverDefaultSyncState* SyncState = TestObj.LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
		return SyncState ? SyncState->GetVelocity_WorldSpace() : FVector(UE_BIG_NUMBER);
	}

	bool IsModifierActive(const FMovementModifierGroup& Group, const FMovementModifierBase* Modifier)
	{
		for (auto It = Group.GetActiveModifiersIterator(); It; ++It)
		{
			if (It->Get() == Modifier)
			{
				return true;
			}
		}
		return false;
	}
}

// ---------------------------------------------------------------------------------------------------------------------------
// Layered moves (UE-229896)

namespace UE::Mover::Test::TransitionRefund
{

	/** Result of one tick in which a layered move is queued, with or without a transition firing in the same frame */
	struct FFrameResult
	{
		FName ModeAfterFrame = NAME_None;
		FVector Displacement = FVector::ZeroVector;
		FVector VelocityAfterFrame = FVector::ZeroVector;
		int32 NumTransitionTriggers = 0;
		bool bHasSyncState = false;
	};

	/**
	 * Ticks once to reach the starting mode, then runs QueueMove and ticks one frame, arming the transition first if requested.
	 * Neither mode moves on its own (no move/turn input), so all linear movement in that frame comes from the layered move.
	 */
	FFrameResult RunFrame(UMoverTestObject& TestObj, UMoverTestBackendLiaison& Liaison, bool bFireTransition, TFunctionRef<void()> QueueMove)
	{
		FFrameResult Result;
		UTestMovementModeTransition* Transition = AddTransition(TestObj, MoveForwardModeName, TurnClockwiseModeName);

		Liaison.Tick(DeltaTime);
		const FVector LocationBefore = TestObj.GetLocation();

		Transition->bIsArmed = bFireTransition;
		QueueMove();
		Liaison.Tick(DeltaTime);

		// Disarm so the transition doesn't fire again if a caller ticks further
		Transition->bIsArmed = false;

		Result.ModeAfterFrame = TestObj.LastSyncState.MovementMode;
		Result.Displacement = TestObj.GetLocation() - LocationBefore;
		Result.NumTransitionTriggers = Transition->NumTriggers;
		if (const FMoverDefaultSyncState* SyncState = TestObj.LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>())
		{
			Result.bHasSyncState = true;
			Result.VelocityAfterFrame = SyncState->GetVelocity_WorldSpace();
		}
		return Result;
	}
}

TEST_CASE("Mover::TransitionRefund::LayeredMove::SingleTickMoveContributesWhenTransitionFires", "[Mover][LayeredMove][Transition][UE-229896]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	// FTestContextAwareLayeredMove proposes an additive (10, 0, 0) velocity. A zero duration means it ticks one frame then expires.
	const FVector MoveVelocity(10.0f, 0.0f, 0.0f);
	const FVector ExpectedDisplacement = MoveVelocity * DeltaTime;

	const bool bFireTransition = GENERATE(false, true);
	CAPTURE(bFireTransition);

	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);
	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TSharedPtr<FTestContextAwareLayeredMove> Move = MakeShared<FTestContextAwareLayeredMove>();
	Move->DurationMs = 0.0f;
	TSharedPtr<FTestLayeredMoveCallLog> CallLog = Move->CallLog;

	const FFrameResult Result = RunFrame(*TestObj, *Liaison, bFireTransition, [TestObj, &Move]()
		{
			TestObj->QueueLayeredMove(FQueueLayeredMoveParams(Move));
		});

	CHECK(Result.NumTransitionTriggers == (bFireTransition ? 1 : 0));
	CHECK(Result.ModeAfterFrame == (bFireTransition ? TurnClockwiseModeName : MoveForwardModeName));
	CHECK(CallLog->ActivationCallCount == 1);

	// The move's contribution must survive the transition's refund: same displacement and velocity as the no-transition frame
	INFO("Displacement: " << TCHAR_TO_UTF8(*Result.Displacement.ToString()) << "  Velocity: " << TCHAR_TO_UTF8(*Result.VelocityAfterFrame.ToString()));
	CHECK(Result.bHasSyncState);
	CHECK(Result.Displacement.Equals(ExpectedDisplacement, KINDA_SMALL_NUMBER));
	CHECK(Result.VelocityAfterFrame.Equals(MoveVelocity, KINDA_SMALL_NUMBER));

	// It is still active in the frame's output, and only ends at the start of the next frame, as without a transition
	CHECK(TestObj->LastSyncState.LayeredMoves.FindActiveMove<FTestContextAwareLayeredMove>() != nullptr);
	CHECK(CallLog->DeactivationCallCount == 0);

	const int32 GenerateCallsBeforeNextFrame = CallLog->GenerateMoveCallCount;
	Liaison->Tick(DeltaTime);
	CHECK(CallLog->DeactivationCallCount == 1);
	CHECK(CallLog->GenerateMoveCallCount == GenerateCallsBeforeNextFrame);
	CHECK(TestObj->LastSyncState.LayeredMoves.FindActiveMove<FTestContextAwareLayeredMove>() == nullptr);

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::TransitionRefund::LayeredMove::TimedMoveLastFrameContributesWhenTransitionFires", "[Mover][LayeredMove][Transition][UE-229896]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	// A move lasting exactly one frame: its first frame is also its last active frame
	const FVector MoveVelocity(10.0f, 0.0f, 0.0f);
	const FVector ExpectedDisplacement = MoveVelocity * DeltaTime;

	const bool bFireTransition = GENERATE(false, true);
	CAPTURE(bFireTransition);

	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);
	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TSharedPtr<FTestContextAwareLayeredMove> Move = MakeShared<FTestContextAwareLayeredMove>();
	Move->DurationMs = DeltaTime * 1000.0f;
	TSharedPtr<FTestLayeredMoveCallLog> CallLog = Move->CallLog;

	const FFrameResult Result = RunFrame(*TestObj, *Liaison, bFireTransition, [TestObj, &Move]()
		{
			TestObj->QueueLayeredMove(FQueueLayeredMoveParams(Move));
		});

	CHECK(Result.NumTransitionTriggers == (bFireTransition ? 1 : 0));
	CHECK(Result.ModeAfterFrame == (bFireTransition ? TurnClockwiseModeName : MoveForwardModeName));
	INFO("Displacement: " << TCHAR_TO_UTF8(*Result.Displacement.ToString()) << "  Velocity: " << TCHAR_TO_UTF8(*Result.VelocityAfterFrame.ToString()));
	CHECK(Result.bHasSyncState);
	CHECK(Result.Displacement.Equals(ExpectedDisplacement, KINDA_SMALL_NUMBER));
	CHECK(Result.VelocityAfterFrame.Equals(MoveVelocity, KINDA_SMALL_NUMBER));

	// Expires at the start of the next frame
	Liaison->Tick(DeltaTime);
	CHECK(CallLog->DeactivationCallCount == 1);
	CHECK(TestObj->LastSyncState.LayeredMoves.FindActiveMove<FTestContextAwareLayeredMove>() == nullptr);

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::TransitionRefund::LayeredMove::SingleTickInstancedMoveContributesWhenTransitionFires", "[Mover][LayeredMove][Transition][UE-229896]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	// UTestLayeredMoveLogic proposes a (20, 0, 0) velocity. A zero duration means the instance ticks one frame then expires.
	const FVector MoveVelocity(20.0f, 0.0f, 0.0f);
	const FVector ExpectedDisplacement = MoveVelocity * DeltaTime;

	const bool bFireTransition = GENERATE(false, true);
	CAPTURE(bFireTransition);

	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);
	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	UMoverSimulation* Sim = TestObj->GetSimulation();
	CHECK(Sim != nullptr);
	if (Sim)
	{
		UTestLayeredMoveLogic* Logic = NewObject<UTestLayeredMoveLogic>(TestObj);
		Sim->RegisterMoveLogicObject(Logic);

		const FFrameResult Result = RunFrame(*TestObj, *Liaison, bFireTransition, [Sim]()
			{
				TSharedRef<FLayeredMoveInstancedData> Data = MakeShared<FLayeredMoveInstancedData>();
				Data->DurationMs = 0.0;
				Sim->QueueLayeredMoveInstance(MakeShared<FLayeredMoveInstance>(Data, UTestLayeredMoveLogic::StaticClass()));
			});

		CHECK(Result.NumTransitionTriggers == (bFireTransition ? 1 : 0));
		CHECK(Result.ModeAfterFrame == (bFireTransition ? TurnClockwiseModeName : MoveForwardModeName));
		CHECK(Logic->StartCallCount == 1);

		INFO("Displacement: " << TCHAR_TO_UTF8(*Result.Displacement.ToString()) << "  Velocity: " << TCHAR_TO_UTF8(*Result.VelocityAfterFrame.ToString()));
		CHECK(Result.bHasSyncState);
		CHECK(Result.Displacement.Equals(ExpectedDisplacement, KINDA_SMALL_NUMBER));
		CHECK(Result.VelocityAfterFrame.Equals(MoveVelocity, KINDA_SMALL_NUMBER));
		CHECK(TestObj->LastSyncState.LayeredMoveInstances.FindActiveMove<UTestLayeredMoveLogic>() != nullptr);

		// Ends at the start of the next frame without generating again
		const int32 GenerateCallsBeforeNextFrame = Logic->GenerateMoveCallCount;
		Liaison->Tick(DeltaTime);
		CHECK(Logic->GenerateMoveCallCount == GenerateCallsBeforeNextFrame);
		CHECK(TestObj->LastSyncState.LayeredMoveInstances.FindActiveMove<UTestLayeredMoveLogic>() == nullptr);
	}

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

// The group-level bRemoveFinishedMoves flag on both layered move groups, what must still happen while finished moves are kept,
// residual velocity timing, consecutive refunds, and moves that force a mode.

namespace UE::Mover::Test::TransitionRefund
{
	constexpr double StartSimTimeMs = 1000.0;

	/** Exposes FLayeredMoveGroup's protected arrays, to plant an invalid entry and a tag cancellation request */
	struct FLayeredMoveGroupAccess : public FLayeredMoveGroup
	{
		using FLayeredMoveGroup::ActiveLayeredMoves;
		using FLayeredMoveGroup::TagCancellationRequests;
	};

	/** Context-aware test move with one gameplay tag. Not reflected, so only used on a group driven directly. */
	struct FTaggedTestLayeredMove : public FTestContextAwareLayeredMove
	{
		FGameplayTag Tag;

		virtual bool HasGameplayTag(FGameplayTag TagToFind, bool bExactMatch) const override
		{
			return bExactMatch ? Tag.MatchesTagExact(TagToFind) : Tag.MatchesTag(TagToFind);
		}

		virtual FLayeredMoveBase* Clone() const override { return new FTaggedTestLayeredMove(*this); }
	};

	bool ContainsMove(const TArray<TSharedPtr<FLayeredMoveBase>>& Moves, const FLayeredMoveBase* Move)
	{
		return Moves.ContainsByPredicate([Move](const TSharedPtr<FLayeredMoveBase>& Entry) { return Entry.Get() == Move; });
	}
}

TEST_CASE("Mover::TransitionRefund::LayeredMove::GroupRemovesFinishedMovesOnlyWhenAsked", "[Mover][LayeredMove][UE-229896]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	enum class EFlush : int32 { KeepFinished, RemoveFinished, DefaultArgument, Async };
	const EFlush Flush = GENERATE(EFlush::KeepFinished, EFlush::RemoveFinished, EFlush::DefaultArgument, EFlush::Async);
	// A single-tick move flushed again at its start time, and a timed move flushed exactly at its end time. Keeping finished moves
	// only spares the first: one started earlier can only be finished at the re-run time if it was ended or finished itself already.
	const float DurationMs = GENERATE(0.0f, 100.0f);
	const bool bStartedAtFlushTime = (DurationMs == 0.0f);
	const int32 FlushKind = static_cast<int32>(Flush);
	CAPTURE(FlushKind, DurationMs);

	const FMoverSimContext SimContext;
	const FVector FinishVelocity(0.0f, 5.0f, 0.0f);

	FLayeredMoveGroup Group;
	TSharedPtr<FTestContextAwareLayeredMove> Move = MakeShared<FTestContextAwareLayeredMove>();
	Move->DurationMs = DurationMs;
	Move->FinishVelocitySettings.FinishVelocityMode = ELayeredMoveFinishVelocityMode::SetVelocity;
	Move->FinishVelocitySettings.SetVelocity = FinishVelocity;
	TSharedPtr<FTestLayeredMoveCallLog> CallLog = Move->CallLog;
	Group.QueueLayeredMove(Move);

	TArray<TSharedPtr<FLayeredMoveBase>> Active = Group.GenerateActiveMoves(SimContext, MakeTimeStep(StartSimTimeMs), nullptr);
	REQUIRE(Active.Num() == 1);
	CHECK(Active[0].Get() == Move.Get());
	CHECK(CallLog->ActivationCallCount == 1);
	CHECK(Move->StartSimTimeMs == StartSimTimeMs);
	CHECK_FALSE(Group.bApplyResidualVelocity);

	// The time the group is flushed at next, where the move tests as finished
	const double FinishedTimeMs = StartSimTimeMs + DurationMs;
	REQUIRE(Move->IsFinished(FinishedTimeMs));
	const FMoverTimeStep FinishedTimeStep = MakeTimeStep(FinishedTimeMs);

	switch (Flush)
	{
	case EFlush::KeepFinished:		Active = Group.GenerateActiveMoves(SimContext, FinishedTimeStep, nullptr, /* bRemoveFinishedMoves = */ false); break;
	case EFlush::RemoveFinished:	Active = Group.GenerateActiveMoves(SimContext, FinishedTimeStep, nullptr, /* bRemoveFinishedMoves = */ true); break;
	case EFlush::DefaultArgument:	Active = Group.GenerateActiveMoves(SimContext, FinishedTimeStep, nullptr); break;
	case EFlush::Async:				Active = Group.GenerateActiveMoves_Async(FinishedTimeStep, nullptr); break;
	}

	if (Flush == EFlush::KeepFinished && bStartedAtFlushTime)
	{
		// Kept untouched and still returned for generation: not ended, not restarted, no residual velocity gathered
		CHECK(Active.Num() == 1);
		CHECK(ContainsMove(Active, Move.Get()));
		CHECK(Group.FindActiveMove<FTestContextAwareLayeredMove>() == Move.Get());
		CHECK(CallLog->ActivationCallCount == 1);
		CHECK(CallLog->DeactivationCallCount == 0);
		CHECK(Move->StartSimTimeMs == StartSimTimeMs);
		CHECK_FALSE(Group.bApplyResidualVelocity);
		CHECK(Group.ResidualVelocity.IsZero());

		// The next regular flush ends it, and only then is its residual velocity gathered
		const double NextTimeMs = FinishedTimeMs + DeltaTime * 1000.0f;
		Active = Group.GenerateActiveMoves(SimContext, MakeTimeStep(NextTimeMs), nullptr);
		CHECK(Active.IsEmpty());
		CHECK(Group.FindActiveMove<FTestContextAwareLayeredMove>() == nullptr);
		CHECK(CallLog->DeactivationCallCount == 1);
		CHECK(CallLog->LastDeactivationTimeMs == NextTimeMs);
		CHECK(Group.bApplyResidualVelocity);
		CHECK(Group.ResidualVelocity.Equals(FinishVelocity));
	}
	else
	{
		// The default and async flushes still end finished moves right away, as does keeping them for one started earlier
		CHECK(Active.IsEmpty());
		CHECK(Group.FindActiveMove<FTestContextAwareLayeredMove>() == nullptr);
		CHECK(Group.bApplyResidualVelocity);
		CHECK(Group.ResidualVelocity.Equals(FinishVelocity));
		if (Flush != EFlush::Async)
		{
			CHECK(CallLog->DeactivationCallCount == 1);
			CHECK(CallLog->LastDeactivationTimeMs == FinishedTimeMs);
		}
	}
}

TEST_CASE("Mover::TransitionRefund::LayeredMove::GroupKeepingFinishedMovesStillDropsInvalidAndCancelledMovesAndStartsQueuedOnes", "[Mover][LayeredMove][UE-229896]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	const FMoverSimContext SimContext;
	const FGameplayTag CancelTag = Mover_IsInAir;
	REQUIRE(CancelTag.IsValid());
	const FVector CancelledFinishVelocity(0.0f, 0.0f, 7.0f);

	FLayeredMoveGroupAccess Group;

	// Started together: a single-tick move, and a tagged move without a time limit
	TSharedPtr<FTestContextAwareLayeredMove> FinishedMove = MakeShared<FTestContextAwareLayeredMove>();
	FinishedMove->DurationMs = 0.0f;
	TSharedPtr<FTaggedTestLayeredMove> TaggedMove = MakeShared<FTaggedTestLayeredMove>();
	TaggedMove->Tag = CancelTag;
	TaggedMove->FinishVelocitySettings.FinishVelocityMode = ELayeredMoveFinishVelocityMode::SetVelocity;
	TaggedMove->FinishVelocitySettings.SetVelocity = CancelledFinishVelocity;
	Group.QueueLayeredMove(FinishedMove);
	Group.QueueLayeredMove(TaggedMove);
	Group.GenerateActiveMoves(SimContext, MakeTimeStep(StartSimTimeMs), nullptr);
	REQUIRE(Group.ActiveLayeredMoves.Num() == 2);

	// Before the re-run: an invalid entry, a cancellation request matching the tagged move, and a newly queued move
	Group.ActiveLayeredMoves.Add(nullptr);
	Group.TagCancellationRequests.Add(TPair<FGameplayTag, bool>(CancelTag, /* bRequireExactMatch = */ true));
	TSharedPtr<FTestContextAwareLayeredMove> QueuedMove = MakeShared<FTestContextAwareLayeredMove>();
	QueuedMove->DurationMs = 0.0f;
	Group.QueueLayeredMove(QueuedMove);

	const TArray<TSharedPtr<FLayeredMoveBase>> Active = Group.GenerateActiveMoves(SimContext, MakeTimeStep(StartSimTimeMs), nullptr, /* bRemoveFinishedMoves = */ false);

	// Only the finished move is spared: the invalid entry is dropped, the cancellation is processed, and the queued move starts
	CHECK(Active.Num() == 2);
	CHECK(ContainsMove(Active, FinishedMove.Get()));
	CHECK(ContainsMove(Active, QueuedMove.Get()));
	CHECK_FALSE(ContainsMove(Active, TaggedMove.Get()));
	CHECK_FALSE(ContainsMove(Active, nullptr));
	CHECK(Group.ActiveLayeredMoves.Num() == 2);

	CHECK(FinishedMove->CallLog->DeactivationCallCount == 0);
	CHECK(TaggedMove->CallLog->DeactivationCallCount == 1);
	CHECK(QueuedMove->CallLog->ActivationCallCount == 1);
	CHECK(QueuedMove->StartSimTimeMs == StartSimTimeMs);
	CHECK(Group.TagCancellationRequests.IsEmpty());

	// A cancelled move still leaves its residual velocity; the kept finished move has none
	CHECK(Group.bApplyResidualVelocity);
	CHECK(Group.ResidualVelocity.Equals(CancelledFinishVelocity));
}

TEST_CASE("Mover::TransitionRefund::LayeredMove::InstanceGroupRemovesFinishedMovesOnlyWhenAsked", "[Mover][LayeredMove][UE-229896]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	const bool bRemoveFinishedMoves = GENERATE(false, true);
	// A single-tick move flushed again at its start time, and a timed move flushed exactly at its end time. Keeping finished moves
	// only spares the first, as on the legacy group.
	const double DurationMs = GENERATE(0.0, 100.0);
	const bool bKeptFinished = !bRemoveFinishedMoves && DurationMs == 0.0;
	CAPTURE(bRemoveFinishedMoves, DurationMs);

	UTestLayeredMoveLogic* Logic = NewObject<UTestLayeredMoveLogic>();
	REQUIRE(Logic != nullptr);

	FLayeredMoveInstanceGroup Group;
	TSharedRef<FLayeredMoveInstancedData> Data = MakeShared<FLayeredMoveInstancedData>();
	Data->DurationMs = DurationMs;
	TSharedPtr<FLayeredMoveInstance> Move = MakeShared<FLayeredMoveInstance>(Data, Logic);
	Group.QueueLayeredMove(Move);

	Group.FlushMoveArrays(MakeTimeStep(StartSimTimeMs), nullptr);
	CHECK(Logic->StartCallCount == 1);
	CHECK(Group.FindActiveMove<UTestLayeredMoveLogic>() == Move.Get());

	const double FinishedTimeMs = StartSimTimeMs + DurationMs;
	REQUIRE(Move->IsFinished(MakeTimeStep(FinishedTimeMs), nullptr));

	// Queued in the meantime, with no time limit: starts whichever way the group is flushed
	TSharedRef<FLayeredMoveInstancedData> OtherData = MakeShared<FLayeredMoveInstancedData>();
	OtherData->DurationMs = -1.0;
	TSharedPtr<FLayeredMoveInstance> OtherMove = MakeShared<FLayeredMoveInstance>(OtherData, Logic);
	Group.QueueLayeredMove(OtherMove);

	Group.FlushMoveArrays(MakeTimeStep(FinishedTimeMs), nullptr, /* bIsAsync = */ false, bRemoveFinishedMoves);
	CHECK(Logic->StartCallCount == 2);

	// FindActiveMove returns the first active move of the class: the finished one while it's kept, otherwise the other one
	CHECK(Group.FindActiveMove<UTestLayeredMoveLogic>() == (bKeptFinished ? Move.Get() : OtherMove.Get()));

	// A later regular flush ends it either way, and leaves the other move running
	Group.FlushMoveArrays(MakeTimeStep(FinishedTimeMs + DeltaTime * 1000.0f), nullptr);
	CHECK(Group.FindActiveMove<UTestLayeredMoveLogic>() == OtherMove.Get());
	CHECK(Logic->StartCallCount == 2);

	Logic->MarkAsGarbage();
}

TEST_CASE("Mover::TransitionRefund::LayeredMove::SingleTickMoveResidualVelocityAppliesWhenItEnds", "[Mover][LayeredMove][Transition][UE-229896]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	// A single-tick move that sets a residual velocity when it ends. Without a transition it moves at its own velocity for one
	// frame and leaves the residual velocity for the next; a transition in its frame must not move the residual into that frame.
	const FVector MoveVelocity(10.0f, 0.0f, 0.0f);
	const FVector FinishVelocity(0.0f, 5.0f, 0.0f);

	const bool bFireTransition = GENERATE(false, true);
	CAPTURE(bFireTransition);

	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);
	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TSharedPtr<FTestContextAwareLayeredMove> Move = MakeShared<FTestContextAwareLayeredMove>();
	Move->DurationMs = 0.0f;
	Move->FinishVelocitySettings.FinishVelocityMode = ELayeredMoveFinishVelocityMode::SetVelocity;
	Move->FinishVelocitySettings.SetVelocity = FinishVelocity;
	TSharedPtr<FTestLayeredMoveCallLog> CallLog = Move->CallLog;

	const FFrameResult Result = RunFrame(*TestObj, *Liaison, bFireTransition, [TestObj, &Move]()
		{
			TestObj->QueueLayeredMove(FQueueLayeredMoveParams(Move));
		});

	const FName ExpectedMode = bFireTransition ? TurnClockwiseModeName : MoveForwardModeName;
	CHECK(Result.NumTransitionTriggers == (bFireTransition ? 1 : 0));
	CHECK(Result.ModeAfterFrame == ExpectedMode);

	// The move's own frame: its velocity, not the residual
	INFO("Move frame displacement: " << TCHAR_TO_UTF8(*Result.Displacement.ToString()) << "  Velocity: " << TCHAR_TO_UTF8(*Result.VelocityAfterFrame.ToString()));
	CHECK(Result.bHasSyncState);
	CHECK(Result.Displacement.Equals(MoveVelocity * DeltaTime, KINDA_SMALL_NUMBER));
	CHECK(Result.VelocityAfterFrame.Equals(MoveVelocity, KINDA_SMALL_NUMBER));
	CHECK(CallLog->DeactivationCallCount == 0);

	// Next frame: it ends at the start, and its residual velocity drives that frame
	FVector LocationBefore = TestObj->GetLocation();
	Liaison->Tick(DeltaTime);
	const FVector ResidualFrameDisplacement = TestObj->GetLocation() - LocationBefore;
	const FVector ResidualFrameVelocity = GetSyncStateVelocity(*TestObj);
	INFO("Residual frame displacement: " << TCHAR_TO_UTF8(*ResidualFrameDisplacement.ToString()) << "  Velocity: " << TCHAR_TO_UTF8(*ResidualFrameVelocity.ToString()));
	CHECK(CallLog->DeactivationCallCount == 1);
	CHECK(TestObj->LastSyncState.MovementMode == ExpectedMode);
	CHECK(ResidualFrameDisplacement.Equals(FinishVelocity * DeltaTime, KINDA_SMALL_NUMBER));
	CHECK(ResidualFrameVelocity.Equals(FinishVelocity, KINDA_SMALL_NUMBER));

	// ...and only that frame
	LocationBefore = TestObj->GetLocation();
	Liaison->Tick(DeltaTime);
	CHECK((TestObj->GetLocation() - LocationBefore).IsNearlyZero(KINDA_SMALL_NUMBER));
	CHECK(GetSyncStateVelocity(*TestObj).IsNearlyZero(KINDA_SMALL_NUMBER));

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::TransitionRefund::LayeredMove::SingleTickMovesContributeOnceAfterConsecutiveTransitionRefunds", "[Mover][LayeredMove][Transition][UE-229896]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	// Two transitions in one frame, MoveForward -> TurnClockwise -> MoveForward, each refunding the whole substep, so the third
	// substep re-runs from the frame's start time. The first transition is first-substep-only so it doesn't fire again there.
	// A single-tick move of each kind must still contribute to that third substep, exactly once.
	const FVector ExpectedVelocity(30.0f, 0.0f, 0.0f);	// FTestContextAwareLayeredMove (10) + UTestLayeredMoveLogic (20), both additive

	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);
	UTestMovementModeTransition* ForwardToTurn = AddTransition(*TestObj, MoveForwardModeName, TurnClockwiseModeName);
	ForwardToTurn->bFirstSubStepOnly = true;
	UTestMovementModeTransition* TurnToForward = AddTransition(*TestObj, TurnClockwiseModeName, MoveForwardModeName);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	UMoverSimulation* Sim = TestObj->GetSimulation();
	CHECK(Sim != nullptr);
	if (Sim)
	{
		UTestLayeredMoveLogic* Logic = NewObject<UTestLayeredMoveLogic>(TestObj);
		Sim->RegisterMoveLogicObject(Logic);

		Liaison->Tick(DeltaTime);
		CHECK(TestObj->LastSyncState.MovementMode == MoveForwardModeName);
		const FVector LocationBefore = TestObj->GetLocation();

		TSharedPtr<FTestContextAwareLayeredMove> Move = MakeShared<FTestContextAwareLayeredMove>();
		Move->DurationMs = 0.0f;
		TSharedPtr<FTestLayeredMoveCallLog> CallLog = Move->CallLog;
		TestObj->QueueLayeredMove(FQueueLayeredMoveParams(Move));

		TSharedRef<FLayeredMoveInstancedData> Data = MakeShared<FLayeredMoveInstancedData>();
		Data->DurationMs = 0.0;
		Sim->QueueLayeredMoveInstance(MakeShared<FLayeredMoveInstance>(Data, UTestLayeredMoveLogic::StaticClass()));

		ForwardToTurn->bIsArmed = true;
		TurnToForward->bIsArmed = true;
		Liaison->Tick(DeltaTime);
		ForwardToTurn->bIsArmed = false;
		TurnToForward->bIsArmed = false;

		CHECK(ForwardToTurn->NumTriggers == 1);
		CHECK(TurnToForward->NumTriggers == 1);
		CHECK(TestObj->LastSyncState.MovementMode == MoveForwardModeName);

		const FVector Displacement = TestObj->GetLocation() - LocationBefore;
		const FVector Velocity = GetSyncStateVelocity(*TestObj);
		INFO("Displacement: " << TCHAR_TO_UTF8(*Displacement.ToString()) << "  Velocity: " << TCHAR_TO_UTF8(*Velocity.ToString()));
		CHECK(Displacement.Equals(ExpectedVelocity * DeltaTime, KINDA_SMALL_NUMBER));
		CHECK(Velocity.Equals(ExpectedVelocity, KINDA_SMALL_NUMBER));
		CHECK(CallLog->ActivationCallCount == 1);
		CHECK(CallLog->DeactivationCallCount == 0);
		CHECK(Logic->StartCallCount == 1);

		// Both end at the start of the next frame, without contributing to it
		const FVector LocationBeforeNextFrame = TestObj->GetLocation();
		Liaison->Tick(DeltaTime);
		CHECK(CallLog->DeactivationCallCount == 1);
		CHECK(TestObj->LastSyncState.LayeredMoves.FindActiveMove<FTestContextAwareLayeredMove>() == nullptr);
		CHECK(TestObj->LastSyncState.LayeredMoveInstances.FindActiveMove<UTestLayeredMoveLogic>() == nullptr);
		CHECK((TestObj->GetLocation() - LocationBeforeNextFrame).IsNearlyZero(KINDA_SMALL_NUMBER));
	}

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::TransitionRefund::LayeredMove::LaunchMoveForcingModeContributesOnceWhenTransitionLeavesThatMode", "[Mover][LayeredMove][Transition][UE-229896]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	// FLayeredMove_Launch is a shipping single-tick move that proposes a preferred mode (its ForceMovementMode). Here it forces the
	// mode the frame starts in, and the transition then leaves that mode. The re-run substep must not re-apply the forced mode,
	// or the two keep undoing each other until the refund limit and the frame doesn't move at all.
	const FVector LaunchVelocity(10.0f, 0.0f, 0.0f);

	const bool bFireTransition = GENERATE(false, true);
	// Single-tick (the launch default), and lasting the whole frame
	const float DurationMs = GENERATE(0.0f, DeltaTime * 1000.0f);
	CAPTURE(bFireTransition, DurationMs);

	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);
	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TSharedPtr<FLayeredMove_Launch> Launch = MakeShared<FLayeredMove_Launch>();
	Launch->DurationMs = DurationMs;
	Launch->LaunchVelocity = LaunchVelocity;
	Launch->ForceMovementMode = MoveForwardModeName;

	const FFrameResult Result = RunFrame(*TestObj, *Liaison, bFireTransition, [TestObj, &Launch]()
		{
			TestObj->QueueLayeredMove(FQueueLayeredMoveParams(Launch));
		});

	CHECK(Result.NumTransitionTriggers == (bFireTransition ? 1 : 0));
	CHECK(Result.ModeAfterFrame == (bFireTransition ? TurnClockwiseModeName : MoveForwardModeName));
	INFO("Displacement: " << TCHAR_TO_UTF8(*Result.Displacement.ToString()) << "  Velocity: " << TCHAR_TO_UTF8(*Result.VelocityAfterFrame.ToString()));
	CHECK(Result.bHasSyncState);
	CHECK(Result.Displacement.Equals(LaunchVelocity * DeltaTime, KINDA_SMALL_NUMBER));
	CHECK(Result.VelocityAfterFrame.Equals(LaunchVelocity, KINDA_SMALL_NUMBER));

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::TransitionRefund::LayeredMove::InstancedLaunchMoveForcingModeContributesOnceWhenTransitionLeavesThatMode", "[Mover][LayeredMove][Transition][UE-229896]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	// Instanced counterpart of the FLayeredMove_Launch case: ULaunchMoveLogic proposes its ForceMovementMode on every tick, so the
	// re-run substep must ignore it as well, or it keeps undoing the transition until the refund limit.
	const FVector LaunchVelocity(10.0f, 0.0f, 0.0f);

	const bool bFireTransition = GENERATE(false, true);
	// Single-tick (the launch default), and lasting the whole frame
	const double DurationMs = GENERATE(0.0, DeltaTime * 1000.0);
	CAPTURE(bFireTransition, DurationMs);

	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);
	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	UMoverSimulation* Sim = TestObj->GetSimulation();
	CHECK(Sim != nullptr);
	if (Sim)
	{
		Sim->RegisterMoveLogicObject(NewObject<ULaunchMoveLogic>(TestObj));

		const FFrameResult Result = RunFrame(*TestObj, *Liaison, bFireTransition, [Sim, &LaunchVelocity, DurationMs]()
			{
				TSharedRef<FLaunchMoveData> Data = MakeShared<FLaunchMoveData>();
				Data->DurationMs = DurationMs;
				Data->LaunchVelocity = LaunchVelocity;
				Data->ForceMovementMode = MoveForwardModeName;
				Sim->QueueLayeredMoveInstance(MakeShared<FLayeredMoveInstance>(Data, ULaunchMoveLogic::StaticClass()));
			});

		CHECK(Result.NumTransitionTriggers == (bFireTransition ? 1 : 0));
		CHECK(Result.ModeAfterFrame == (bFireTransition ? TurnClockwiseModeName : MoveForwardModeName));
		INFO("Displacement: " << TCHAR_TO_UTF8(*Result.Displacement.ToString()) << "  Velocity: " << TCHAR_TO_UTF8(*Result.VelocityAfterFrame.ToString()));
		CHECK(Result.bHasSyncState);
		CHECK(Result.Displacement.Equals(LaunchVelocity * DeltaTime, KINDA_SMALL_NUMBER));
		CHECK(Result.VelocityAfterFrame.Equals(LaunchVelocity, KINDA_SMALL_NUMBER));
	}

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::TransitionRefund::LayeredMove::GroupKeepingFinishedMovesEndsMoveStartedEarlierThatFinishedItself", "[Mover][LayeredMove][UE-229896]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	// A move started in an earlier frame, without a time limit, ends itself during the refunded substep by zeroing its duration
	// (as FLayeredMove_MultiJump does). It's finished at the re-run's time, so it must be ended then rather than kept running.
	const FMoverSimContext SimContext;
	const FVector FinishVelocity(0.0f, 5.0f, 0.0f);
	const double RerunTimeMs = StartSimTimeMs + DeltaTime * 1000.0f;

	FLayeredMoveGroup Group;
	TSharedPtr<FTestContextAwareLayeredMove> Move = MakeShared<FTestContextAwareLayeredMove>();
	Move->DurationMs = -1.0f;
	Move->FinishVelocitySettings.FinishVelocityMode = ELayeredMoveFinishVelocityMode::SetVelocity;
	Move->FinishVelocitySettings.SetVelocity = FinishVelocity;
	Group.QueueLayeredMove(Move);

	Group.GenerateActiveMoves(SimContext, MakeTimeStep(StartSimTimeMs), nullptr);
	REQUIRE(Group.GenerateActiveMoves(SimContext, MakeTimeStep(RerunTimeMs), nullptr).Num() == 1);

	Move->DurationMs = 0.0f;
	REQUIRE(Move->IsFinished(RerunTimeMs));

	const TArray<TSharedPtr<FLayeredMoveBase>> Active = Group.GenerateActiveMoves(SimContext, MakeTimeStep(RerunTimeMs), nullptr, /* bRemoveFinishedMoves = */ false);
	CHECK(Active.IsEmpty());
	CHECK(Group.FindActiveMove<FTestContextAwareLayeredMove>() == nullptr);
	CHECK(Move->CallLog->DeactivationCallCount == 1);
	CHECK(Move->CallLog->LastDeactivationTimeMs == RerunTimeMs);
	CHECK(Group.bApplyResidualVelocity);
	CHECK(Group.ResidualVelocity.Equals(FinishVelocity));
}

// ---------------------------------------------------------------------------------------------------------------------------
// Movement modifiers (UE-414839)
//
// Every frame here ends in MoveForward, so the movement that is kept always comes from that mode:
//	- None:      no transition, one substep
//	- Reentry:   MoveForward re-enters itself in the first substep, which is refunded; two substeps
//	- RoundTrip: MoveForward -> TurnClockwise -> MoveForward, both refunding the whole substep; three substeps
// Any modifier active for the whole frame gets OnPreMovement / OnPostMovement once per substep, refunded or not. Modifiers lasting
// exactly one frame are the control: they are active for every substep of the frame whether or not the defect exists.

namespace UE::Mover::Test::TransitionRefund
{
	constexpr float BaseSpeed = 100.0f;	// UMoveForwardMode's default
	constexpr float SpeedBonus = 50.0f;

	enum class ETransition : int32 { None, Reentry, RoundTrip };

	int32 GetNumSubsteps(ETransition Transition)
	{
		switch (Transition)
		{
		case ETransition::Reentry:		return 2;
		case ETransition::RoundTrip:	return 3;
		default:						return 1;
		}
	}

	/** A rooted test object moving forward at full input, driven by a test liaison, with the test modifier logic registered. */
	struct FModifierRerunFixture
	{
		explicit FModifierRerunFixture(ETransition InTransition)
			: Transition(InTransition)
		{
			TestObject = NewObject<UMoverTestObject>();
			TestObject->AddToRoot();
			TestObject->WantsToMovePct = 1.0f;

			// Unarmed until the frame under test. First-substep-only, so neither fires again in the re-run substeps.
			if (Transition == ETransition::Reentry)
			{
				UTestMovementModeTransition* Reenter = AddTransition(*TestObject, MoveForwardModeName, MoveForwardModeName);
				Reenter->bAllowModeReentry = true;
				Reenter->bFirstSubStepOnly = true;
				Transitions.Add(Reenter);
			}
			else if (Transition == ETransition::RoundTrip)
			{
				UTestMovementModeTransition* ForwardToTurn = AddTransition(*TestObject, MoveForwardModeName, TurnClockwiseModeName);
				ForwardToTurn->bFirstSubStepOnly = true;
				Transitions.Add(ForwardToTurn);
				Transitions.Add(AddTransition(*TestObject, TurnClockwiseModeName, MoveForwardModeName));
			}

			Liaison = NewObject<UMoverTestBackendLiaison>();
			Liaison->AddToRoot();
			Liaison->Initialize(TestObject);

			Simulation = TestObject->GetSimulation();
			SimpleLogic = NewObject<UTestSimpleModifier>(GetTransientPackage());
			if (Simulation)
			{
				Simulation->RegisterModifierLogicObject(SimpleLogic);
				Simulation->RegisterModifierLogicObject(NewObject<UTestSpeedModifier>(GetTransientPackage()));
			}
		}

		~FModifierRerunFixture()
		{
			Liaison->Uninitialize();
			Liaison->RemoveFromRoot();
			Liaison->MarkAsGarbage();
			TestObject->RemoveFromRoot();
			TestObject->MarkAsGarbage();
		}

		/** Ticks the frame under test, with this fixture's transitions armed for it only, and returns its displacement. */
		FVector TickFrameUnderTest()
		{
			const FVector LocationBefore = TestObject->GetLocation();
			for (UTestMovementModeTransition* Each : Transitions)
			{
				Each->bIsArmed = true;
			}
			Liaison->Tick(DeltaTime);
			for (UTestMovementModeTransition* Each : Transitions)
			{
				Each->bIsArmed = false;
			}
			return TestObject->GetLocation() - LocationBefore;
		}

		/** Whether every transition fired exactly once, in the frame under test */
		bool AllTransitionsTriggeredOnce() const
		{
			return Transitions.ContainsByPredicate([](const UTestMovementModeTransition* Each) { return Each->NumTriggers != 1; }) == false;
		}

		FVector LastVelocity() const
		{
			const FMoverDefaultSyncState* SyncState = TestObject->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
			return SyncState ? SyncState->GetVelocity_WorldSpace() : FVector(UE_BIG_NUMBER);
		}

		/** Number of active legacy modifiers of the given type in the last output sync state */
		int32 NumActiveLegacyModifiers(const UScriptStruct* ModifierType) const
		{
			int32 Count = 0;
			for (auto It = TestObject->LastSyncState.MovementModifiers.GetActiveModifiersIterator(); It; ++It)
			{
				if (It->IsValid() && (*It)->GetScriptStruct() == ModifierType)
				{
					++Count;
				}
			}
			return Count;
		}

		ETransition Transition;
		TArray<UTestMovementModeTransition*> Transitions;
		UMoverTestObject* TestObject = nullptr;
		UMoverTestBackendLiaison* Liaison = nullptr;
		UMoverSimulation* Simulation = nullptr;
		UTestSimpleModifier* SimpleLogic = nullptr;
	};
}

TEST_CASE("Mover::TransitionRefund::MovementModifier::LegacyModifierStaysActiveForRerunSubstep", "[Mover][MovementModifier][Transition][UE-414839]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	const ETransition Transition = GENERATE(ETransition::None, ETransition::Reentry, ETransition::RoundTrip);
	// Which of the two legacy test modifier types is the zero-duration one; the other lasts exactly one frame (the control).
	// Different types, so both can be active together, and both the params and the deprecated callback paths are covered.
	const bool bZeroDurationIsContextAware = GENERATE(true, false);
	const int32 TransitionKind = static_cast<int32>(Transition);
	CAPTURE(TransitionKind, bZeroDurationIsContextAware);
	const int32 NumSubsteps = GetNumSubsteps(Transition);

	FModifierRerunFixture Fixture(Transition);
	CHECK(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(DeltaTime);
	CHECK(Fixture.TestObject->LastSyncState.MovementMode == MoveForwardModeName);

	TSharedPtr<FTestContextAwareModifier> ContextAware = MakeShared<FTestContextAwareModifier>();
	TSharedPtr<FTestLegacyModifier> Legacy = MakeShared<FTestLegacyModifier>();
	ContextAware->DurationMs = bZeroDurationIsContextAware ? 0.0f : static_cast<float>(OneFrameMs);
	Legacy->DurationMs = bZeroDurationIsContextAware ? static_cast<float>(OneFrameMs) : 0.0f;
	const UScriptStruct* ZeroDurationType = bZeroDurationIsContextAware ? FTestContextAwareModifier::StaticStruct() : FTestLegacyModifier::StaticStruct();
	const UScriptStruct* OneFrameType = bZeroDurationIsContextAware ? FTestLegacyModifier::StaticStruct() : FTestContextAwareModifier::StaticStruct();
	const TSharedPtr<FTestModifierCallLog> ZeroDurationLog = bZeroDurationIsContextAware ? ContextAware->CallLog : Legacy->CallLog;
	const TSharedPtr<FTestModifierCallLog> OneFrameLog = bZeroDurationIsContextAware ? Legacy->CallLog : ContextAware->CallLog;
	Fixture.TestObject->QueueModifier(FQueueModifierParams(ContextAware));
	Fixture.TestObject->QueueModifier(FQueueModifierParams(Legacy));

	Fixture.TickFrameUnderTest();
	CHECK(Fixture.AllTransitionsTriggeredOnce());
	CHECK(Fixture.TestObject->LastSyncState.MovementMode == MoveForwardModeName);

	// Control: active for every substep of the frame, whether or not the defect exists
	CHECK(OneFrameLog->ActivationCallCount == 1);
	CHECK(OneFrameLog->PreMovementCallCount == NumSubsteps);
	CHECK(OneFrameLog->PostMovementCallCount == NumSubsteps);
	CHECK(OneFrameLog->DeactivationCallCount == 0);
	CHECK(Fixture.NumActiveLegacyModifiers(OneFrameType) == 1);

	// The zero-duration modifier must be too: the re-run substeps happen at the time it started, and it isn't ended mid-frame
	CHECK(ZeroDurationLog->ActivationCallCount == 1);
	CHECK(ZeroDurationLog->PreMovementCallCount == NumSubsteps);
	CHECK(ZeroDurationLog->PostMovementCallCount == NumSubsteps);
	CHECK(ZeroDurationLog->DeactivationCallCount == 0);
	CHECK(Fixture.NumActiveLegacyModifiers(ZeroDurationType) == 1);

	// Both end at the start of the next frame, without ticking in it
	Fixture.Liaison->Tick(DeltaTime);
	for (const TSharedPtr<FTestModifierCallLog>& Log : { OneFrameLog, ZeroDurationLog })
	{
		CHECK(Log->DeactivationCallCount == 1);
		CHECK(Log->PreMovementCallCount == NumSubsteps);
		CHECK(Log->PostMovementCallCount == NumSubsteps);
	}
	CHECK(Fixture.NumActiveLegacyModifiers(OneFrameType) == 0);
	CHECK(Fixture.NumActiveLegacyModifiers(ZeroDurationType) == 0);
}

TEST_CASE("Mover::TransitionRefund::MovementModifier::InstancedModifierEffectAppliesToRerunSubstep", "[Mover][InstancedMovementModifier][Transition][UE-414839]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	const ETransition Transition = GENERATE(ETransition::None, ETransition::Reentry, ETransition::RoundTrip);
	// Zero duration (ticks once), and the control lasting exactly one frame
	const double DurationMs = GENERATE(0.0, OneFrameMs);
	const int32 TransitionKind = static_cast<int32>(Transition);
	CAPTURE(TransitionKind, DurationMs);

	const FVector BoostedVelocity(BaseSpeed + SpeedBonus, 0.0f, 0.0f);
	const FVector BaseVelocity(BaseSpeed, 0.0f, 0.0f);

	FModifierRerunFixture Fixture(Transition);
	CHECK(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(DeltaTime);
	CHECK(Fixture.TestObject->LastSyncState.MovementMode == MoveForwardModeName);
	CHECK(Fixture.LastVelocity().Equals(BaseVelocity, KINDA_SMALL_NUMBER));

	// UMoveForwardMode reads the bonus from the active modifiers in its substep's starting state
	TSharedPtr<FTestSpeedModifierData> Data = MakeShared<FTestSpeedModifierData>();
	Data->DurationMs = DurationMs;
	Data->MaxSpeedBonus = SpeedBonus;
	const FMoverInstanceHandle Handle = Fixture.TestObject->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(UTestSpeedModifier::StaticClass(), Data));
	CHECK(Handle.IsValid());

	const FVector Displacement = Fixture.TickFrameUnderTest();
	CHECK(Fixture.AllTransitionsTriggeredOnce());
	CHECK(Fixture.TestObject->LastSyncState.MovementMode == MoveForwardModeName);

	// Same movement as the frame without a transition: the bonus applies to the substep that is kept
	INFO("Displacement: " << TCHAR_TO_UTF8(*Displacement.ToString()) << "  Velocity: " << TCHAR_TO_UTF8(*Fixture.LastVelocity().ToString()));
	CHECK(Displacement.Equals(BoostedVelocity * DeltaTime, KINDA_SMALL_NUMBER));
	CHECK(Fixture.LastVelocity().Equals(BoostedVelocity, KINDA_SMALL_NUMBER));
	CHECK(Fixture.TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle) != nullptr);

	// Ended at the start of the next frame, which moves at the base speed
	const FVector LocationBeforeNextFrame = Fixture.TestObject->GetLocation();
	Fixture.Liaison->Tick(DeltaTime);
	const FVector NextDisplacement = Fixture.TestObject->GetLocation() - LocationBeforeNextFrame;
	CHECK(Fixture.TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle) == nullptr);
	CHECK(NextDisplacement.Equals(BaseVelocity * DeltaTime, KINDA_SMALL_NUMBER));
}

TEST_CASE("Mover::TransitionRefund::MovementModifier::InstancedModifierStaysActiveForRerunSubstep", "[Mover][InstancedMovementModifier][Transition][UE-414839]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	const ETransition Transition = GENERATE(ETransition::None, ETransition::Reentry, ETransition::RoundTrip);
	const double DurationMs = GENERATE(0.0, OneFrameMs);
	const int32 TransitionKind = static_cast<int32>(Transition);
	CAPTURE(TransitionKind, DurationMs);
	const int32 NumSubsteps = GetNumSubsteps(Transition);

	FModifierRerunFixture Fixture(Transition);
	CHECK(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(DeltaTime);
	const TSharedPtr<FTestInstancedModifierCallLog> Log = Fixture.SimpleLogic->CallLog;

	TSharedPtr<FTestSimpleModifierData> Data = MakeShared<FTestSimpleModifierData>();
	Data->DurationMs = DurationMs;
	const FMoverInstanceHandle Handle = Fixture.TestObject->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(UTestSimpleModifier::StaticClass(), Data));
	CHECK(Handle.IsValid());

	Fixture.TickFrameUnderTest();
	CHECK(Fixture.AllTransitionsTriggeredOnce());

	// Started once, ticked in every substep of the frame, and still active in its output
	CHECK(Log->ActivationCount == 1);
	CHECK(Log->PreMovementCount == NumSubsteps);
	CHECK(Log->PostMovementCount == NumSubsteps);
	CHECK(Log->DeactivationCount == 0);
	const FMovementModifierInstance* Active = Fixture.TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle);
	CHECK(Active != nullptr);
	if (Active && Active->GetData())
	{
		// The activation's own data carries every substep's OnPreMovement into the frame's output
		CHECK(static_cast<const FTestSimpleModifierData*>(Active->GetData())->PreMovementTickCount == NumSubsteps);
	}

	// Ends at the start of the next frame, without ticking in it
	Fixture.Liaison->Tick(DeltaTime);
	CHECK(Log->DeactivationCount == 1);
	CHECK(Log->PreMovementCount == NumSubsteps);
	CHECK(Log->PostMovementCount == NumSubsteps);
	CHECK(Fixture.TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle) == nullptr);
}

TEST_CASE("Mover::TransitionRefund::MovementModifier::LegacyGroupRerunFlushKeepsActiveModifiersAndStartsQueuedOnes", "[Mover][MovementModifier][UE-414839]")
{
	using namespace UE::Mover::Test::TransitionRefund;

	// Driven directly, as the state machine does around a fully refunded substep. The re-run's flush removes no active modifier,
	// even one cancelled since the substep first ran: that ends with the next flush that removes finished modifiers.
	const bool bRemoveFinishedModifiers = GENERATE(false, true);
	CAPTURE(bRemoveFinishedModifiers);

	constexpr double EarlierTimeMs = 1000.0;
	constexpr double RerunTimeMs = EarlierTimeMs + OneFrameMs;
	const FMoverSimContext SimContext;
	const FMoverSyncState SyncState;
	const FMoverAuxStateContext AuxState;

	FMovementModifierGroup Group;

	// Started earlier, without a time limit
	TSharedPtr<FTestLegacyModifier> Earlier = MakeShared<FTestLegacyModifier>();
	Earlier->GenerateHandle();
	Group.QueueMovementModifier(Earlier);
	Group.GenerateActiveModifiers(SimContext, MakeTimeStep(EarlierTimeMs), SyncState, AuxState);
	REQUIRE(IsModifierActive(Group, Earlier.Get()));

	// Cancelled before the re-run, e.g. by the transition that refunded the substep. Queued modifiers still start in the re-run.
	Group.CancelModifierFromHandle(Earlier->GetHandle());
	CHECK(Earlier->IsFinished(RerunTimeMs));
	TSharedPtr<FTestContextAwareModifier> ZeroDuration = MakeShared<FTestContextAwareModifier>();
	ZeroDuration->DurationMs = 0.0f;
	Group.QueueMovementModifier(ZeroDuration);
	const TArray<TSharedPtr<FMovementModifierBase>> Active = Group.GenerateActiveModifiers(SimContext, MakeTimeStep(RerunTimeMs), SyncState, AuxState, bRemoveFinishedModifiers);

	CHECK(IsModifierActive(Group, Earlier.Get()) == !bRemoveFinishedModifiers);
	CHECK(Earlier->CallLog->DeactivationCallCount == (bRemoveFinishedModifiers ? 1 : 0));
	CHECK(IsModifierActive(Group, ZeroDuration.Get()));
	CHECK(ZeroDuration->CallLog->ActivationCallCount == 1);
	CHECK(Active.Num() == (bRemoveFinishedModifiers ? 1 : 2));

	// The next regular flush ends both, through the default argument
	Group.GenerateActiveModifiers(SimContext, MakeTimeStep(RerunTimeMs + OneFrameMs), SyncState, AuxState);
	CHECK_FALSE(IsModifierActive(Group, Earlier.Get()));
	CHECK_FALSE(IsModifierActive(Group, ZeroDuration.Get()));
	CHECK(Earlier->CallLog->DeactivationCallCount == 1);
	CHECK(ZeroDuration->CallLog->DeactivationCallCount == 1);
	CHECK(Earlier->CallLog->ActivationCallCount == 1);
}
