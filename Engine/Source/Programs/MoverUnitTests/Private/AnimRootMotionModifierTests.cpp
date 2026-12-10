// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimMontage.h"
#include "Misc/ScopeExit.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionConsumerLayeredMove.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionLayeredMove.h"
#include "DefaultMovementSet/MoverMontageSimulationTypes.h"
#include "DefaultMovementSet/MovementModifiers/AnimRootMotionModifier.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulation.h"
#include "MoverSimulationTypes.h"
#include "MoverTestBackendLiaison.h"
#include "MoverTestObject.h"
#include "MoverTypes.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/UObjectGlobals.h"

#include <catch2/catch_test_macros.hpp>

// The basic and consumer logics sample root motion from a montage playing on a Mover component's skeletal mesh, which this program can't
// host (no world, no component). These tests cover what doesn't need one; the sampling is covered in PIE. The sim-driven logic needs no
// component, so its generation runs here, against a transient montage with no length and no root motion.

namespace UE::Mover::Test
{
	FAnimRootMotionModifierData MakeAnimRootMotionData(UAnimMontage* Montage)
	{
		FAnimRootMotionModifierData Data;
		Data.MontageState.Montage = Montage;
		Data.MontageState.StartingMontagePosition = 0.123456f;
		Data.MontageState.PlayRate = 1.25f;
		Data.MontageState.CurrentPosition = 0.654321f;
		Data.MontageState.BlendOutTimeSeconds = 0.2f;
		Data.MontageState.bEnableAutoBlendOut = false;
		Data.MoveSettings.MixMode = EMoveMixMode::OverrideAllExceptVerticalVelocity;
		Data.StartSimTimeMs = 1500.0;
		Data.DurationMs = 833.0;
		return Data;
	}

	FAnimRootMotionSimDrivenModifierData MakeSimDrivenData(UAnimMontage* Montage)
	{
		FAnimRootMotionSimDrivenModifierData Data;
		static_cast<FAnimRootMotionModifierData&>(Data) = MakeAnimRootMotionData(Montage);
		Data.StartMoverTime.FrameCount = 90;
		Data.StartMoverTime.TimeMs = Data.StartSimTimeMs;
		Data.Progress.bShouldBlendOut = true;
		Data.Progress.BlendOutServerFrame = 120;
		return Data;
	}

	/** A test object with a liaison driving it, released when the fixture goes out of scope. */
	struct FAnimRootMotionTestFixture
	{
		FAnimRootMotionTestFixture()
		{
			TestObject = NewObject<UMoverTestObject>();
			TestObject->AddToRoot();
			Liaison = NewObject<UMoverTestBackendLiaison>();
			Liaison->AddToRoot();
			Liaison->Initialize(TestObject);
		}

		~FAnimRootMotionTestFixture()
		{
			Liaison->Uninitialize();
			Liaison->RemoveFromRoot();
			Liaison->MarkAsGarbage();
			TestObject->RemoveFromRoot();
			TestObject->MarkAsGarbage();
		}

		UMoverTestObject* TestObject = nullptr;
		UMoverTestBackendLiaison* Liaison = nullptr;
	};
}

TEST_CASE("Mover::AnimRootMotionModifier::DataNetSerializesExactly", "[Mover][InstancedMovementModifier][AnimRootMotion]")
{
	UAnimMontage* Montage = NewObject<UAnimMontage>(GetTransientPackage());
	const FAnimRootMotionModifierData Original = UE::Mover::Test::MakeAnimRootMotionData(Montage);

	TArray<uint8> Bytes;
	FObjectWriter Writer(Bytes);
	FAnimRootMotionModifierData(Original).NetSerialize(Writer);

	FAnimRootMotionModifierData Loaded;
	FObjectReader Reader(Bytes);
	Loaded.NetSerialize(Reader);
	REQUIRE_FALSE(Reader.IsError());

	// Equality is exact, so anything lossy here would make every replicated copy look like a misprediction.
	CHECK(Loaded == Original);
	CHECK(Loaded.MontageState.Montage == Montage);
	CHECK(Loaded.MontageState.CurrentPosition == Original.MontageState.CurrentPosition);
}

TEST_CASE("Mover::AnimRootMotionModifier::EqualityIgnoresOnlyCurrentPosition", "[Mover][InstancedMovementModifier][AnimRootMotion]")
{
	UAnimMontage* Montage = NewObject<UAnimMontage>(GetTransientPackage());
	const FAnimRootMotionModifierData Original = UE::Mover::Test::MakeAnimRootMotionData(Montage);

	// Derived each substep from the start time and the other fields
	FAnimRootMotionModifierData Advanced = Original;
	Advanced.MontageState.CurrentPosition += 0.5f;
	CHECK(Advanced == Original);

	FAnimRootMotionModifierData OtherMontage = Original;
	OtherMontage.MontageState.Montage = NewObject<UAnimMontage>(GetTransientPackage());
	CHECK(OtherMontage != Original);

	FAnimRootMotionModifierData OtherStart = Original;
	OtherStart.MontageState.StartingMontagePosition += 0.1f;
	CHECK(OtherStart != Original);

	FAnimRootMotionModifierData OtherRate = Original;
	OtherRate.MontageState.PlayRate = 1.0f;
	CHECK(OtherRate != Original);

	FAnimRootMotionModifierData OtherBlendOut = Original;
	OtherBlendOut.MontageState.BlendOutTimeSeconds = 0.0f;
	CHECK(OtherBlendOut != Original);

	FAnimRootMotionModifierData OtherAutoBlendOut = Original;
	OtherAutoBlendOut.MontageState.bEnableAutoBlendOut = true;
	CHECK(OtherAutoBlendOut != Original);

	FAnimRootMotionModifierData OtherMixMode = Original;
	OtherMixMode.MoveSettings.MixMode = EMoveMixMode::OverrideAll;
	CHECK(OtherMixMode != Original);

	// Ending the activation early zeroes its duration, which must count as a difference
	FAnimRootMotionModifierData Ended = Original;
	Ended.DurationMs = 0.0;
	CHECK(Ended != Original);
}

TEST_CASE("Mover::AnimRootMotionModifier::ReportsMontageRootMotionTags", "[Mover][InstancedMovementModifier][AnimRootMotion]")
{
	const UAnimRootMotionModifierLogic* Logic = GetDefault<UAnimRootMotionModifierLogic>();
	const FAnimRootMotionModifierData Data;

	// PlayMoverMontage cancels by the montage tag, and the anim root motion vertical exception matches the parent tag.
	CHECK(Logic->HasGameplayTag(Data, Mover_AnimRootMotion_Montage, /*bExactMatch*/ true));
	CHECK(Logic->HasGameplayTag(Data, Mover_AnimRootMotion, /*bExactMatch*/ false));
	CHECK_FALSE(Logic->HasGameplayTag(Data, Mover_AnimRootMotion, /*bExactMatch*/ true));
	CHECK_FALSE(Logic->HasGameplayTag(Data, Mover_IsFlying, /*bExactMatch*/ false));
}

TEST_CASE("Mover::AnimRootMotionModifier::EndsItselfWithoutAMoverComponent", "[Mover][InstancedMovementModifier][AnimRootMotion]")
{
	UMoverTestObject* TestObject = NewObject<UMoverTestObject>();
	TestObject->AddToRoot();
	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	Liaison->AddToRoot();
	Liaison->Initialize(TestObject);
	ON_SCOPE_EXIT
	{
		Liaison->Uninitialize();
		Liaison->RemoveFromRoot();
		Liaison->MarkAsGarbage();
		TestObject->RemoveFromRoot();
		TestObject->MarkAsGarbage();
	};

	UMoverSimulation* Simulation = TestObject->GetSimulation();
	REQUIRE(Simulation != nullptr);
	Simulation->RegisterModifierLogicObject(NewObject<UAnimRootMotionModifierLogic>(GetTransientPackage()));

	// UMoveForwardMode moves along +X at 100 units per second.
	TestObject->WantsToMovePct = 1.0f;
	Liaison->Tick(0.1f);

	TSharedPtr<FAnimRootMotionModifierData> Data = MakeShared<FAnimRootMotionModifierData>(
		UE::Mover::Test::MakeAnimRootMotionData(NewObject<UAnimMontage>(GetTransientPackage())));
	Data->MoveSettings.MixMode = EMoveMixMode::OverrideAll;
	Data->DurationMs = 10000.0;
	Data->StartSimTimeMs = FAnimRootMotionModifierData().StartSimTimeMs;	// Unset, so the activation starts at the current sim time
	const FMoverInstanceHandle Handle = TestObject->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(UAnimRootMotionModifierLogic::StaticClass(), Data));
	REQUIRE(Handle.IsValid());

	// The root motion can't be sampled, so nothing is proposed (an override would otherwise replace the mode's move) and the
	// activation zeroes its duration.
	Liaison->Tick(0.1f);
	const FMovementModifierInstance* Modifier = TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle);
	REQUIRE(Modifier != nullptr);
	CHECK(Modifier->GetData()->DurationMs == 0.0);
	const FMoverDefaultSyncState* SyncState = TestObject->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	REQUIRE(SyncState != nullptr);
	CHECK(SyncState->GetVelocity_WorldSpace().Equals(FVector(100.0, 0.0, 0.0)));

	// Retired at the next substep rather than lasting its full duration
	Liaison->Tick(0.1f);
	CHECK(TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle) == nullptr);
}

TEST_CASE("Mover::AnimRootMotionModifier::ProvidesMontageStateForEveryVariant", "[Mover][InstancedMovementModifier][AnimRootMotion]")
{
	UAnimMontage* Montage = NewObject<UAnimMontage>(GetTransientPackage());
	FAnimRootMotionConsumerModifierData ConsumerData;
	static_cast<FAnimRootMotionModifierData&>(ConsumerData) = UE::Mover::Test::MakeAnimRootMotionData(Montage);
	const FAnimRootMotionSimDrivenModifierData SimDrivenData = UE::Mover::Test::MakeSimDrivenData(Montage);

	// UCharacterMoverComponent finds the montage to replay on simulated proxies through the interface, whichever variant runs
	const TPair<const UMovementModifierLogic*, const FAnimRootMotionModifierData*> Cases[] = {
		{ GetDefault<UAnimRootMotionModifierLogic>(), &ConsumerData },
		{ GetDefault<UAnimRootMotionSimDrivenModifierLogic>(), &SimDrivenData },
		{ GetDefault<UAnimRootMotionConsumerModifierLogic>(), &ConsumerData },
	};
	for (const TPair<const UMovementModifierLogic*, const FAnimRootMotionModifierData*>& Case : Cases)
	{
		const IMontageStateProvider* Provider = Cast<IMontageStateProvider>(Case.Key);
		REQUIRE(Provider != nullptr);

		FMoverAnimMontageState MontageState;
		CHECK(Provider->GetMontageState(*Case.Value, MontageState));
		CHECK(MontageState.Montage == Montage);
		CHECK(MontageState.StartingMontagePosition == Case.Value->MontageState.StartingMontagePosition);
		CHECK(MontageState.PlayRate == Case.Value->MontageState.PlayRate);
	}
}

TEST_CASE("Mover::AnimRootMotionSimDrivenModifier::DataNetSerializesProgressAndStartFrame", "[Mover][InstancedMovementModifier][AnimRootMotion]")
{
	FAnimRootMotionSimDrivenModifierData Original = UE::Mover::Test::MakeSimDrivenData(NewObject<UAnimMontage>(GetTransientPackage()));
	Original.Progress.bIsFinished = true;
	Original.Progress.FinishServerFrame = 140;

	TArray<uint8> Bytes;
	FObjectWriter Writer(Bytes);
	FAnimRootMotionSimDrivenModifierData(Original).NetSerialize(Writer);

	FAnimRootMotionSimDrivenModifierData Loaded;
	FObjectReader Reader(Bytes);
	Loaded.NetSerialize(Reader);
	REQUIRE_FALSE(Reader.IsError());

	// A correction restores the progress and start, or the resimulation finishes the montage at once
	CHECK(Loaded == Original);
	CHECK(Loaded.Progress == Original.Progress);
	CHECK(Loaded.StartMoverTime.FrameCount == Original.StartMoverTime.FrameCount);
	CHECK(Loaded.StartMoverTime.TimeMs == Original.StartSimTimeMs);

	// Frames of untriggered events aren't sent, and load as unset over whatever was there
	FAnimRootMotionSimDrivenModifierData Untriggered = Original;
	Untriggered.Progress = FAnimRootMotionSimDrivenProgress();
	TArray<uint8> UntriggeredBytes;
	FObjectWriter UntriggeredWriter(UntriggeredBytes);
	FAnimRootMotionSimDrivenModifierData(Untriggered).NetSerialize(UntriggeredWriter);
	CHECK(UntriggeredBytes.Num() < Bytes.Num());

	FObjectReader UntriggeredReader(UntriggeredBytes);
	Loaded.NetSerialize(UntriggeredReader);
	REQUIRE_FALSE(UntriggeredReader.IsError());
	CHECK(Loaded.Progress.BlendOutServerFrame == INDEX_NONE);
	CHECK(Loaded.Progress.FinishServerFrame == INDEX_NONE);
	CHECK(Loaded == Untriggered);
}

TEST_CASE("Mover::AnimRootMotionSimDrivenModifier::EqualityIncludesProgressAndStartFrame", "[Mover][InstancedMovementModifier][AnimRootMotion]")
{
	const FAnimRootMotionSimDrivenModifierData Original = UE::Mover::Test::MakeSimDrivenData(NewObject<UAnimMontage>(GetTransientPackage()));

	FAnimRootMotionSimDrivenModifierData Copy = Original;
	CHECK(Copy == Original);

	FAnimRootMotionSimDrivenModifierData Finished = Original;
	Finished.Progress.bIsFinished = true;
	CHECK(Finished != Original);

	FAnimRootMotionSimDrivenModifierData OtherBlendOutFrame = Original;
	OtherBlendOutFrame.Progress.BlendOutServerFrame += 1;
	CHECK(OtherBlendOutFrame != Original);

	FAnimRootMotionSimDrivenModifierData OtherStartFrame = Original;
	OtherStartFrame.StartMoverTime.FrameCount += 1;
	CHECK(OtherStartFrame != Original);

	// The base fields still count
	FAnimRootMotionSimDrivenModifierData OtherRate = Original;
	OtherRate.MontageState.PlayRate = 1.0f;
	CHECK(OtherRate != Original);
}

TEST_CASE("Mover::AnimRootMotionSimDrivenModifier::RunsWithoutAComponentAndFinishesWithTheMontage", "[Mover][InstancedMovementModifier][AnimRootMotion]")
{
	UE::Mover::Test::FAnimRootMotionTestFixture Fixture;
	UMoverSimulation* Simulation = Fixture.TestObject->GetSimulation();
	REQUIRE(Simulation != nullptr);
	Simulation->RegisterModifierLogicObject(NewObject<UAnimRootMotionSimDrivenModifierLogic>(GetTransientPackage()));

	// UMoveForwardMode moves along +X at 100 units per second.
	Fixture.TestObject->WantsToMovePct = 1.0f;
	Fixture.Liaison->Tick(0.1f);

	// No length, so the first substep reaches both the blend-out point and the end
	UAnimMontage* Montage = NewObject<UAnimMontage>(GetTransientPackage());
	REQUIRE(Montage->GetPlayLength() == 0.0f);

	TSharedPtr<FAnimRootMotionSimDrivenModifierData> Data = MakeShared<FAnimRootMotionSimDrivenModifierData>();
	Data->MontageState.Montage = Montage;
	Data->MontageState.PlayRate = 1.0f;
	Data->MontageState.BlendOutTimeSeconds = 0.2f;
	Data->MontageState.bEnableAutoBlendOut = true;
	Data->MoveSettings.MixMode = EMoveMixMode::OverrideAll;
	Data->DurationMs = 10000.0;
	const FMoverInstanceHandle Handle = Fixture.TestObject->QueueInstancedMovementModifier(
		FQueueInstancedMovementModifierParams(UAnimRootMotionSimDrivenModifierLogic::StaticClass(), Data));
	REQUIRE(Handle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	const FMovementModifierInstance* Modifier = Fixture.TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle);
	REQUIRE(Modifier != nullptr);
	const FAnimRootMotionSimDrivenModifierData* ActiveData = static_cast<const FAnimRootMotionSimDrivenModifierData*>(Modifier->GetData());
	REQUIRE(ActiveData->GetScriptStruct() == FAnimRootMotionSimDrivenModifierData::StaticStruct());

	// Started at activation, and both events stamped with the substep that reached them
	CHECK(ActiveData->StartMoverTime.TimeMs == ActiveData->StartSimTimeMs);
	CHECK(ActiveData->Progress.bShouldBlendOut);
	CHECK(ActiveData->Progress.bIsFinished);
	CHECK(ActiveData->Progress.BlendOutServerFrame != INDEX_NONE);
	CHECK(ActiveData->Progress.FinishServerFrame == ActiveData->Progress.BlendOutServerFrame);
	CHECK(ActiveData->MontageState.CurrentPosition == 0.0f);

	// The montage has no root motion. Blending out mixes it over everything but vertical velocity, which replaces the mode's
	// horizontal move with zero.
	const FMoverDefaultSyncState* SyncState = Fixture.TestObject->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	REQUIRE(SyncState != nullptr);
	CHECK(SyncState->GetVelocity_WorldSpace().IsNearlyZero());

	// The game thread follows the simulation's events: those reached in this substep fire at its end, earlier ones at once
	FMoverTimeStep ThisStep;
	ThisStep.ServerFrame = ActiveData->Progress.FinishServerFrame;
	ThisStep.BaseSimTimeMs = 500.0;
	ThisStep.StepMs = 100.0f;
	TArray<FMoverSimDrivenMontageEntry> Entries;
	Cast<IMontageStateProvider>(GetDefault<UAnimRootMotionSimDrivenModifierLogic>())->AppendMontageOutputEntry(*ActiveData, ThisStep, Entries);
	REQUIRE(Entries.Num() == 1);
	CHECK(Entries[0].Montage == Montage);
	CHECK(Entries[0].bShouldBlendOut);
	CHECK(Entries[0].bIsFinished);
	CHECK(Entries[0].BlendOutSimTimeMs == 600.0f);
	CHECK(Entries[0].FinishSimTimeMs == 600.0f);
	CHECK(Entries[0].StartSimTimeMs == (float)ActiveData->StartMoverTime.TimeMs);

	FMoverTimeStep LaterStep = ThisStep;
	LaterStep.ServerFrame += 1;
	Entries.Reset();
	Cast<IMontageStateProvider>(GetDefault<UAnimRootMotionSimDrivenModifierLogic>())->AppendMontageOutputEntry(*ActiveData, LaterStep, Entries);
	REQUIRE(Entries.Num() == 1);
	CHECK(Entries[0].BlendOutSimTimeMs == 0.0f);
	CHECK(Entries[0].FinishSimTimeMs == 0.0f);

	// Finishing ends the activation at the next substep, then it's retired, well short of its duration
	Fixture.Liaison->Tick(0.1f);
	Modifier = Fixture.TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle);
	REQUIRE(Modifier != nullptr);
	CHECK(Modifier->GetData()->DurationMs == 0.0);
	CHECK(Fixture.TestObject->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>()->GetVelocity_WorldSpace().Equals(FVector(100.0, 0.0, 0.0)));

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle) == nullptr);
}

TEST_CASE("Mover::AnimRootMotionSimDrivenLayeredMove::SharesProgressTracking", "[Mover][LayeredMove][AnimRootMotion]")
{
	// The layered move and the modifier share their progress tracking; this covers the layered move's side of it
	FLayeredMove_AnimRootMotion_SimDriven Move;
	Move.MontageState.Montage = NewObject<UAnimMontage>(GetTransientPackage());
	Move.MontageState.PlayRate = 1.0f;
	Move.MontageState.BlendOutTimeSeconds = 0.2f;
	Move.MontageState.bEnableAutoBlendOut = true;
	Move.MixMode = EMoveMixMode::AdditiveVelocity;
	Move.DurationMs = 10000.0f;
	Move.StartSimTimeMs = 0.0;
	Move.StartMoverTime.TimeMs = 0.0;

	FMoverTickStartData StartState;
	StartState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	FMoverTimeStep TimeStep;
	TimeStep.ServerFrame = 7;
	TimeStep.BaseSimTimeMs = 0.0;
	TimeStep.StepMs = 100.0f;

	FProposedMove ProposedMove;
	CHECK(Move.GenerateMove_Async(StartState, TimeStep, nullptr, ProposedMove));
	CHECK(Move.bShouldBlendOut);
	CHECK(Move.bIsFinished);
	CHECK(Move.BlendOutServerFrame == 7);
	CHECK(Move.FinishServerFrame == 7);
	CHECK(ProposedMove.MixMode == EMoveMixMode::OverrideAllExceptVerticalVelocity);

	TArray<FMoverSimDrivenMontageEntry> Entries;
	Move.AppendMontageOutputEntry(Entries, TimeStep);
	REQUIRE(Entries.Num() == 1);
	CHECK(Entries[0].FinishSimTimeMs == 100.0f);

	// Round trip restores the progress
	TArray<uint8> Bytes;
	FObjectWriter Writer(Bytes);
	FLayeredMove_AnimRootMotion_SimDriven(Move).NetSerialize(Writer);
	FLayeredMove_AnimRootMotion_SimDriven Loaded;
	FObjectReader Reader(Bytes);
	Loaded.NetSerialize(Reader);
	REQUIRE_FALSE(Reader.IsError());
	CHECK(Loaded.bShouldBlendOut);
	CHECK(Loaded.bIsFinished);
	CHECK(Loaded.BlendOutServerFrame == 7);
	CHECK(Loaded.FinishServerFrame == 7);

	// Once finished outside a resimulation, it ends itself without proposing
	TimeStep.ServerFrame = 8;
	CHECK_FALSE(Move.GenerateMove_Async(StartState, TimeStep, nullptr, ProposedMove));
	CHECK(Move.DurationMs == 0.0f);
}

TEST_CASE("Mover::AnimRootMotionConsumerModifier::ReportsConsumerTagUnderTheMontageTag", "[Mover][InstancedMovementModifier][AnimRootMotion]")
{
	const UAnimRootMotionConsumerModifierLogic* Logic = GetDefault<UAnimRootMotionConsumerModifierLogic>();
	const FAnimRootMotionConsumerModifierData Data;

	CHECK(Logic->HasGameplayTag(Data, Mover_AnimRootMotion_Montage_Consumer, /*bExactMatch*/ true));
	// PlayMoverMontage cancels by the montage tag, which must reach the consumer too
	CHECK(Logic->HasGameplayTag(Data, Mover_AnimRootMotion_Montage, /*bExactMatch*/ false));
	CHECK_FALSE(Logic->HasGameplayTag(Data, Mover_AnimRootMotion_Montage, /*bExactMatch*/ true));
}

TEST_CASE("Mover::AnimRootMotionConsumerModifier::EndsItselfWithoutAMoverComponent", "[Mover][InstancedMovementModifier][AnimRootMotion]")
{
	UE::Mover::Test::FAnimRootMotionTestFixture Fixture;
	UMoverSimulation* Simulation = Fixture.TestObject->GetSimulation();
	REQUIRE(Simulation != nullptr);
	Simulation->RegisterModifierLogicObject(NewObject<UAnimRootMotionConsumerModifierLogic>(GetTransientPackage()));

	Fixture.TestObject->WantsToMovePct = 1.0f;
	Fixture.Liaison->Tick(0.1f);

	// Lasts until cancelled by default, so without ending itself it would stay active indefinitely
	TSharedPtr<FAnimRootMotionConsumerModifierData> Data = MakeShared<FAnimRootMotionConsumerModifierData>();
	Data->MontageState.Montage = NewObject<UAnimMontage>(GetTransientPackage());
	REQUIRE(Data->DurationMs < 0.0);
	const FMoverInstanceHandle Handle = Fixture.TestObject->QueueInstancedMovementModifier(
		FQueueInstancedMovementModifierParams(UAnimRootMotionConsumerModifierLogic::StaticClass(), Data));
	REQUIRE(Handle.IsValid());

	// Nothing is proposed (its override would otherwise replace the mode's move)
	Fixture.Liaison->Tick(0.1f);
	const FMovementModifierInstance* Modifier = Fixture.TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle);
	REQUIRE(Modifier != nullptr);
	CHECK(Modifier->GetData()->DurationMs == 0.0);
	CHECK(Fixture.TestObject->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>()->GetVelocity_WorldSpace().Equals(FVector(100.0, 0.0, 0.0)));

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle) == nullptr);
}
