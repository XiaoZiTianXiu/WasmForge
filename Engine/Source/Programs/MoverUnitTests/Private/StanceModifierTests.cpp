// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DefaultMovementSet/MovementModifiers/InstancedStanceModifier.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "MoveLibrary/MoverGameplayTagUtils.h"
#include "MoverLog.h"
#include "MoverSimulation.h"
#include "MoverSimulationTypes.h"
#include "MoverTestBackendLiaison.h"
#include "MoverTestObject.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"

#include <catch2/catch_test_macros.hpp>

// The test program has no UMoverComponent, so these cover what the stance logic does without one: its data, tags and
// lifetime. The capsule and movement settings changes need an actor and are not exercised here.

namespace UE::Mover::Test
{
	/** A rooted test object and liaison with UStanceModifierLogic registered on its simulation. */
	struct FStanceModifierTestFixture
	{
		FStanceModifierTestFixture()
		{
			TestObject = NewObject<UMoverTestObject>();
			TestObject->AddToRoot();

			Liaison = NewObject<UMoverTestBackendLiaison>();
			Liaison->AddToRoot();
			Liaison->Initialize(TestObject);

			Simulation = TestObject->GetSimulation();
			Logic = NewObject<UStanceModifierLogic>(GetTransientPackage());
			if (Simulation)
			{
				Simulation->RegisterModifierLogicObject(Logic);
			}
		}

		~FStanceModifierTestFixture()
		{
			Liaison->Uninitialize();
			Liaison->RemoveFromRoot();
			Liaison->MarkAsGarbage();
			TestObject->RemoveFromRoot();
			TestObject->MarkAsGarbage();
		}

		FMoverInstanceHandle QueueStance(EStanceMode Stance) const
		{
			TSharedPtr<FStanceModifierData> Data = MakeShared<FStanceModifierData>();
			Data->ActiveStance = Stance;
			return TestObject->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(UStanceModifierLogic::StaticClass(), Data));
		}

		const FMoverSyncState& LastSyncState() const
		{
			return TestObject->LastSyncState;
		}

		UMoverTestObject* TestObject = nullptr;
		UMoverTestBackendLiaison* Liaison = nullptr;
		UMoverSimulation* Simulation = nullptr;
		UStanceModifierLogic* Logic = nullptr;
	};
}

using UE::Mover::Test::FStanceModifierTestFixture;

TEST_CASE("Mover::InstancedStanceModifier::CrouchReportsTagUntilCancelled", "[Mover][InstancedMovementModifier][Stance]")
{
	FStanceModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	const FMoverInstanceHandle Handle = Fixture.QueueStance(EStanceMode::Crouch);
	REQUIRE(Handle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	const FMovementModifierInstance* Active = Fixture.LastSyncState().InstancedMovementModifiers.FindActiveModifier(Handle);
	REQUIRE(Active != nullptr);
	CHECK(Active->GetLogicObject() == Fixture.Logic);
	CHECK(UE::Mover::HasGameplayTagInSyncState(Fixture.LastSyncState(), /*ActiveMode*/ nullptr, Mover_IsCrouching, /*bExactMatch*/ true));

	FGameplayTagContainer Tags;
	UE::Mover::CollectGameplayTagsFromSyncState(Fixture.LastSyncState(), /*ActiveMode*/ nullptr, Tags);
	CHECK(Tags.HasTagExact(Mover_IsCrouching));

	// No duration: crouch lasts until cancelled.
	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastSyncState().InstancedMovementModifiers.FindActiveModifier(Handle) != nullptr);

	Fixture.TestObject->CancelInstancedMovementModifier(Handle);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastSyncState().InstancedMovementModifiers.FindActiveModifier(Handle) == nullptr);
	CHECK_FALSE(UE::Mover::HasGameplayTagInSyncState(Fixture.LastSyncState(), /*ActiveMode*/ nullptr, Mover_IsCrouching, /*bExactMatch*/ true));
}

TEST_CASE("Mover::InstancedStanceModifier::CancelFeaturesWithCrouchTag", "[Mover][InstancedMovementModifier][Stance]")
{
	FStanceModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	const FMoverInstanceHandle Handle = Fixture.QueueStance(EStanceMode::Crouch);
	REQUIRE(Handle.IsValid());
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.LastSyncState().InstancedMovementModifiers.FindActiveModifier(Handle) != nullptr);

	// Gameplay code can end the stance by its tag, without knowing the handle.
	Fixture.Simulation->CancelFeaturesWithTag(Mover_IsCrouching, /*bRequireExactMatch*/ true);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastSyncState().InstancedMovementModifiers.GetActiveModifiers().IsEmpty());
}

TEST_CASE("Mover::InstancedStanceModifier::ProneEndsItself", "[Mover][InstancedMovementModifier][Stance]")
{
	FStanceModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	// Prone isn't implemented: the activation zeroes its duration in its first movement callback, then retires.
	const FMoverInstanceHandle Handle = Fixture.QueueStance(EStanceMode::Prone);
	REQUIRE(Handle.IsValid());

	{
		// Prone logs a not-implemented warning by design; keep it out of the log so CI doesn't flag a passing run.
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
		Fixture.Liaison->Tick(0.1f);
	}
	const FMovementModifierInstance* Active = Fixture.LastSyncState().InstancedMovementModifiers.FindActiveModifier(Handle);
	REQUIRE(Active != nullptr);
	CHECK(Active->GetData()->DurationMs == 0.0);

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastSyncState().InstancedMovementModifiers.FindActiveModifier(Handle) == nullptr);
}

TEST_CASE("Mover::InstancedStanceModifier::StanceSurvivesNetSerialize", "[Mover][InstancedMovementModifier][Stance]")
{
	FStanceModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	REQUIRE(Fixture.QueueStance(EStanceMode::Crouch).IsValid());
	Fixture.Liaison->Tick(0.1f);

	FMovementModifierInstanceGroup Original = Fixture.LastSyncState().InstancedMovementModifiers;
	REQUIRE(Original.GetActiveModifiers().Num() == 1);

	// Object archives, because plain memory archives skip the object references that carry the logic class.
	TArray<uint8> Bytes;
	FObjectWriter Writer(Bytes);
	Original.NetSerialize(Writer);

	FMovementModifierInstanceGroup Loaded;
	FObjectReader Reader(Bytes);
	Loaded.NetSerialize(Reader);
	REQUIRE_FALSE(Reader.IsError());
	REQUIRE(Loaded.GetActiveModifiers().Num() == 1);

	const FMovementModifierInstance& LoadedModifier = *Loaded.GetActiveModifiers()[0];
	CHECK(LoadedModifier.GetLogicClass() == UStanceModifierLogic::StaticClass());
	REQUIRE(LoadedModifier.GetData() != nullptr);
	REQUIRE(LoadedModifier.GetData()->GetScriptStruct() == FStanceModifierData::StaticStruct());
	CHECK(static_cast<const FStanceModifierData*>(LoadedModifier.GetData())->ActiveStance == EStanceMode::Crouch);
	CHECK_FALSE(Loaded.ShouldReconcile(Original));

	// The stance takes part in equality, so a stance that differs from the authority's is a divergence.
	FStanceModifierData ProneData = *static_cast<const FStanceModifierData*>(LoadedModifier.GetData());
	CHECK(ProneData == *LoadedModifier.GetData());
	ProneData.ActiveStance = EStanceMode::Prone;
	CHECK(ProneData != *LoadedModifier.GetData());
}
