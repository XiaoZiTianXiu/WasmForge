// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Logging/LogScopedVerbosityOverride.h"
#include "MoveLibrary/MoverGameplayTagUtils.h"
#include "MoverTestBackendLiaison.h"
#include "MoverTestInstancedModifiers.h"
#include "MoverTestObject.h"
#include "MoverTestObjectSimulation.h"
#include "MoverSimulation.h"
#include "MoverLog.h"
#include "MoverSimulationTypes.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/UObjectGlobals.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::Mover::Test
{
	/** A test object driven by a test liaison, with UTestSimpleModifier logic staged for registration on its simulation. */
	struct FInstancedModifierTestFixture
	{
		FInstancedModifierTestFixture()
		{
			TestObject = NewObject<UMoverTestObject>();
			TestObject->AddToRoot();

			Liaison = NewObject<UMoverTestBackendLiaison>();
			Liaison->AddToRoot();
			Liaison->Initialize(TestObject);

			Simulation = TestObject->GetSimulation();

			// Outered to the transient package, so nothing but the simulation and active modifiers reference it.
			Logic = NewObject<UTestSimpleModifier>(GetTransientPackage());
			if (Simulation)
			{
				Simulation->RegisterModifierLogicObject(Logic);
			}
		}

		~FInstancedModifierTestFixture()
		{
			Liaison->Uninitialize();
			Liaison->RemoveFromRoot();
			Liaison->MarkAsGarbage();
			TestObject->RemoveFromRoot();
			TestObject->MarkAsGarbage();
		}

		/** Test data whose callbacks are recorded in the logic's call log. */
		TSharedRef<FTestSimpleModifierData> MakeData(double DurationMs) const
		{
			TSharedRef<FTestSimpleModifierData> Data = MakeShared<FTestSimpleModifierData>();
			Data->DurationMs = DurationMs;
			return Data;
		}

		FMoverInstanceHandle Queue(const TSharedPtr<FMovementModifierInstancedData>& Data) const
		{
			return TestObject->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(UTestSimpleModifier::StaticClass(), Data));
		}

		const FMovementModifierInstanceGroup& LastModifiers() const
		{
			return TestObject->LastSyncState.InstancedMovementModifiers;
		}

		UMoverTestObject* TestObject = nullptr;
		UMoverTestBackendLiaison* Liaison = nullptr;
		UMoverSimulation* Simulation = nullptr;
		UTestSimpleModifier* Logic = nullptr;
	};

	/**
	 * Saves Group through NetSerialize and loads the bytes into a fresh group, as a replicated sync state would arrive.
	 * Object archives are used because plain memory archives skip object references, which carry the logic class.
	 */
	FMovementModifierInstanceGroup NetSerializeRoundTrip(FMovementModifierInstanceGroup& Group)
	{
		TArray<uint8> Bytes;
		FObjectWriter Writer(Bytes);
		Group.NetSerialize(Writer);

		FMovementModifierInstanceGroup LoadedGroup;
		FObjectReader Reader(Bytes);
		LoadedGroup.NetSerialize(Reader);
		CHECK_FALSE(Reader.IsError());
		return LoadedGroup;
	}
}

using UE::Mover::Test::FInstancedModifierTestFixture;

TEST_CASE("Mover::InstancedMovementModifier::InterfaceSimulationLifecycle", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	// Registered and queued in the same frame: the queue sees the staged registration, and the tick applies it before
	// binding the queued activation.
	const FMoverInstanceHandle ModifierHandle = Fixture.Queue(Fixture.MakeData(250.0));
	REQUIRE(ModifierHandle.IsValid());
	CHECK(Fixture.Logic->CallLog->RegisteredCount == 0);

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->RegisteredCount == 1);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 1);
	CHECK(Fixture.Logic->CallLog->PreMovementCount == 1);
	CHECK(Fixture.Logic->CallLog->PostMovementCount == 1);
	CHECK(Fixture.Logic->CallLog->ContextSimulationCallCount == 1);

	const TArray<TSharedPtr<FMovementModifierInstance>>& ActiveModifiers = Fixture.LastModifiers().GetActiveModifiers();
	REQUIRE(ActiveModifiers.Num() == 1);
	CHECK(ActiveModifiers[0]->GetLogicObject() == Fixture.Logic);
	CHECK(ActiveModifiers[0]->GetHandle() == ModifierHandle);
	const FTestSimpleModifierData* ActiveData = static_cast<const FTestSimpleModifierData*>(ActiveModifiers[0]->GetData());
	REQUIRE(ActiveData != nullptr);
	CHECK(ActiveData->PreMovementTickCount == 1);

	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->PreMovementCount == 3);
	CHECK(Fixture.Logic->CallLog->PostMovementCount == 3);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 0);

	// 250 ms duration against 100 ms ticks: retired at the start of the fourth tick, before its movement callbacks.
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 1);
	CHECK(Fixture.Logic->CallLog->PreMovementCount == 3);
	CHECK(Fixture.LastModifiers().GetActiveModifiers().IsEmpty());

	// Registration callbacks fire once, not every tick.
	CHECK(Fixture.Logic->CallLog->RegisteredCount == 1);
}

TEST_CASE("Mover::InstancedMovementModifier::GroupCopy", "[Mover][InstancedMovementModifier]")
{
	UTestSimpleModifier* Logic = NewObject<UTestSimpleModifier>(GetTransientPackage());
	REQUIRE(Logic != nullptr);
	TSharedRef<FTestSimpleModifierData> Data = MakeShared<FTestSimpleModifierData>();

	TArray<TSharedPtr<FMovementModifierInstance>> ModifiersToActivate;
	ModifiersToActivate.Add(MakeShared<FMovementModifierInstance>(Data, Logic));
	FMoverSimContext SimContext;
	FMoverTimeStep TimeStep;
	FMoverTickStartData StartingState;
	FMoverSyncState SyncState;
	FMoverAuxStateContext AuxState;

	FMovementModifierInstanceGroup Original;
	Original.ActivateModifiers(ModifiersToActivate, SimContext, TimeStep, StartingState, SyncState, AuxState);
	REQUIRE(Original.GetActiveModifiers().Num() == 1);

	FMovementModifierInstanceGroup Copy = Original;
	REQUIRE(Copy == Original);
	CHECK(Copy.HasSameContents(Original));

	// A copy is an independent snapshot: its data is a clone, not shared.
	CHECK(Copy.GetActiveModifiers()[0]->GetData() != Original.GetActiveModifiers()[0]->GetData());
	static_cast<FTestSimpleModifierData*>(Copy.GetActiveModifiers()[0]->GetMutableData())->PreMovementTickCount = 5;
	CHECK(Copy != Original);

	// An in-place data change counts as different contents, so a caller that skips committing unchanged state (the standalone
	// backend) still commits it.
	CHECK_FALSE(Copy.HasSameContents(Original));
}

TEST_CASE("Mover::InstancedMovementModifier::ShouldReconcileComparesStructureOnly", "[Mover][InstancedMovementModifier]")
{
	UTestSimpleModifier* SimpleLogic = NewObject<UTestSimpleModifier>(GetTransientPackage());
	UTestSpeedModifier* SpeedLogic = NewObject<UTestSpeedModifier>(GetTransientPackage());
	REQUIRE(SimpleLogic != nullptr);
	REQUIRE(SpeedLogic != nullptr);

	FMoverSimContext SimContext;
	FMoverTimeStep TimeStep;
	FMoverTickStartData StartingState;
	FMoverSyncState SyncState;
	FMoverAuxStateContext AuxState;

	auto MakeGroup = [&](TArray<TSharedPtr<FMovementModifierInstance>> ModifiersToActivate)
		{
			FMovementModifierInstanceGroup Group;
			Group.ActivateModifiers(ModifiersToActivate, SimContext, TimeStep, StartingState, SyncState, AuxState);
			REQUIRE(Group.GetActiveModifiers().Num() == ModifiersToActivate.Num());
			return Group;
		};

	TSharedRef<FTestSimpleModifierData> PredictedData = MakeShared<FTestSimpleModifierData>();
	PredictedData->StartSimTimeMs = 518289.0;
	const FMovementModifierInstanceGroup Predicted = MakeGroup({ MakeShared<FMovementModifierInstance>(PredictedData, SimpleLogic) });

	// Machines ticking independently start the same activation at different sim times, and per-instance state can drift too.
	// Neither is a divergence.
	TSharedRef<FTestSimpleModifierData> AuthorityData = MakeShared<FTestSimpleModifierData>();
	AuthorityData->StartSimTimeMs = 427730.0;
	AuthorityData->PreMovementTickCount = 3;
	const FMovementModifierInstanceGroup SameStructure = MakeGroup({ MakeShared<FMovementModifierInstance>(AuthorityData, SimpleLogic) });
	REQUIRE(SameStructure != Predicted);
	CHECK_FALSE(Predicted.ShouldReconcile(SameStructure));

	// A different data type, a different logic class, or a different number of activations is a divergence.
	const FMovementModifierInstanceGroup DifferentDataType = MakeGroup({ MakeShared<FMovementModifierInstance>(MakeShared<FTestDerivedModifierData>(), SimpleLogic) });
	CHECK(Predicted.ShouldReconcile(DifferentDataType));

	const FMovementModifierInstanceGroup DifferentLogic = MakeGroup({ MakeShared<FMovementModifierInstance>(MakeShared<FTestSpeedModifierData>(), SpeedLogic) });
	CHECK(Predicted.ShouldReconcile(DifferentLogic));

	const FMovementModifierInstanceGroup Empty;
	CHECK(Predicted.ShouldReconcile(Empty));
	CHECK(Empty.ShouldReconcile(Predicted));
}

TEST_CASE("Mover::InstancedMovementModifier::QueueValidation", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	{
		// Each rejection logs an error by design; keep them out of the log so CI doesn't flag a passing run.
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Fatal);

		const FMoverInstanceHandle WrongTypeHandle = Fixture.Queue(MakeShared<FMovementModifierInstancedData>());
		CHECK_FALSE(WrongTypeHandle.IsValid());

		const FMoverInstanceHandle NoClassHandle = Fixture.TestObject->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams());
		CHECK_FALSE(NoClassHandle.IsValid());
	}

	const FMoverInstanceHandle DefaultDataHandle = Fixture.Queue(nullptr);
	CHECK(DefaultDataHandle.IsValid());

	TSharedPtr<FTestDerivedModifierData> DerivedData = MakeShared<FTestDerivedModifierData>();
	DerivedData->DurationMs = 250.0;
	const FMoverInstanceHandle DerivedDataHandle = Fixture.Queue(DerivedData);
	CHECK(DerivedDataHandle.IsValid());

	Fixture.Liaison->Tick(0.1f);

	// The rejected requests must never have reached activation, not merely have been dropped from the active list
	// afterwards, so the callback count is asserted alongside the list contents.
	CHECK(Fixture.Logic->CallLog->ActivationCount == 2);

	const TArray<TSharedPtr<FMovementModifierInstance>>& ActiveModifiers = Fixture.LastModifiers().GetActiveModifiers();
	REQUIRE(ActiveModifiers.Num() == 2);
	CHECK(ActiveModifiers[0]->GetHandle() == DefaultDataHandle);
	CHECK(ActiveModifiers[0]->GetData()->GetScriptStruct() == Fixture.Logic->GetInstancedDataType());
	CHECK(ActiveModifiers[0]->HasValidLogicAndData());

	// The defaulted instance has to be the object the logic actually receives, not just an allocation of the right type.
	// A tick count of exactly one can only hold if the reflected construction zero-initialized the struct and
	// AccessExecutionData resolved to this instance.
	const FTestSimpleModifierData* DefaultData = static_cast<const FTestSimpleModifierData*>(ActiveModifiers[0]->GetData());
	REQUIRE(DefaultData != nullptr);
	CHECK(DefaultData->PreMovementTickCount == 1);
	CHECK(DefaultData->DurationMs == -1.0);
	CHECK(ActiveModifiers[1]->GetHandle() == DerivedDataHandle);
	CHECK(ActiveModifiers[1]->GetData()->GetScriptStruct() == FTestDerivedModifierData::StaticStruct());
	CHECK(ActiveModifiers[1]->HasValidLogicAndData());
}

TEST_CASE("Mover::InstancedMovementModifier::QueueRejectsUnregisteredLogic", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.Logic->CallLog->RegisteredCount == 1);

	// A staged unregistration is honored by the queue immediately, before the tick applies it.
	Fixture.Simulation->UnregisterModifierLogicClass(UTestSimpleModifier::StaticClass());
	CHECK_FALSE(Fixture.Simulation->IsModifierLogicClassRegistered(UTestSimpleModifier::StaticClass()));
	{
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Fatal);
		CHECK_FALSE(Fixture.Queue(Fixture.MakeData(250.0)).IsValid());
	}

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->UnregisteredCount == 1);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 0);
	CHECK(Fixture.LastModifiers().GetActiveModifiers().IsEmpty());
	CHECK(Fixture.Simulation->CopyRegisteredModifierLogicObjects().IsEmpty());
}

TEST_CASE("Mover::InstancedMovementModifier::QueuedModifierDroppedIfLogicUnregisteredBeforeTick", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);

	// Accepted while registered, then the logic is unregistered before the simulation drains the queue. Binding happens on
	// the simulation thread against the registry as it stands then, so the activation has nothing to bind to.
	const FMoverInstanceHandle Handle = Fixture.Queue(Fixture.MakeData(250.0));
	REQUIRE(Handle.IsValid());
	Fixture.Simulation->UnregisterModifierLogicClass(UTestSimpleModifier::StaticClass());

	{
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
		Fixture.Liaison->Tick(0.1f);
	}
	CHECK(Fixture.Logic->CallLog->ActivationCount == 0);
	CHECK(Fixture.LastModifiers().FindActiveModifier(Handle) == nullptr);
}

TEST_CASE("Mover::InstancedMovementModifier::RegisteredSubclassDoesNotStandInForParent", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	// Only the subclass is registered.
	UTestAsyncModifier* SubclassLogic = NewObject<UTestAsyncModifier>(GetTransientPackage());
	Fixture.Simulation->UnregisterModifierLogicClass(UTestSimpleModifier::StaticClass());
	Fixture.Simulation->RegisterModifierLogicObject(SubclassLogic);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE_FALSE(Fixture.Simulation->IsModifierLogicClassRegistered(UTestSimpleModifier::StaticClass()));
	REQUIRE(Fixture.Simulation->IsModifierLogicClassRegistered(UTestAsyncModifier::StaticClass()));

	CHECK(Fixture.Simulation->FindRegisteredModifierLogicObject(UTestSimpleModifier::StaticClass()) == nullptr);
	CHECK(Fixture.Simulation->FindRegisteredModifierLogicObject(UTestAsyncModifier::StaticClass()) == SubclassLogic);

	FMoverInstanceHandle ParentHandle;
	{
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Fatal);
		ParentHandle = Fixture.Queue(Fixture.MakeData(250.0));
	}
	CHECK_FALSE(ParentHandle.IsValid());

	const FMoverInstanceHandle SubclassHandle = Fixture.TestObject->QueueInstancedMovementModifier(
		FQueueInstancedMovementModifierParams(UTestAsyncModifier::StaticClass(), Fixture.MakeData(250.0)));
	REQUIRE(SubclassHandle.IsValid());

	Fixture.Liaison->Tick(0.1f);

	// Only the subclass request activated, and it ran the subclass logic.
	CHECK(SubclassLogic->CallLog->ActivationCount == 1);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 0);
	const TArray<TSharedPtr<FMovementModifierInstance>>& ActiveModifiers = Fixture.LastModifiers().GetActiveModifiers();
	REQUIRE(ActiveModifiers.Num() == 1);
	CHECK(ActiveModifiers[0]->GetHandle() == SubclassHandle);
	CHECK(ActiveModifiers[0]->GetLogicObject() == SubclassLogic);
}

TEST_CASE("Mover::InstancedMovementModifier::QueueBindsExactClassWhateverTheRegistrationOrder", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.Logic->CallLog->RegisteredCount == 1);

	UTestAsyncModifier* SubclassLogic = NewObject<UTestAsyncModifier>(GetTransientPackage());

	SECTION("Parent registered first")
	{
		Fixture.Simulation->RegisterModifierLogicObject(SubclassLogic);
	}

	SECTION("Subclass registered first")
	{
		// Re-registering the parent after the subclass puts the subclass ahead of it in the registry.
		Fixture.Simulation->UnregisterModifierLogicClass(UTestSimpleModifier::StaticClass());
		Fixture.Simulation->RegisterModifierLogicObject(SubclassLogic);
		Fixture.Simulation->RegisterModifierLogicObject(Fixture.Logic);
	}

	// Checked both while the registrations are staged and after the tick applies them.
	CHECK(Fixture.Simulation->FindRegisteredModifierLogicObject(UTestSimpleModifier::StaticClass()) == Fixture.Logic);
	CHECK(Fixture.Simulation->FindRegisteredModifierLogicObject(UTestAsyncModifier::StaticClass()) == SubclassLogic);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.Simulation->CopyRegisteredModifierLogicObjects().Num() == 2);
	CHECK(Fixture.Simulation->FindRegisteredModifierLogicObject(UTestSimpleModifier::StaticClass()) == Fixture.Logic);
	CHECK(Fixture.Simulation->FindRegisteredModifierLogicObject(UTestAsyncModifier::StaticClass()) == SubclassLogic);

	const FMoverInstanceHandle ParentHandle = Fixture.Queue(Fixture.MakeData(250.0));
	const FMoverInstanceHandle SubclassHandle = Fixture.TestObject->QueueInstancedMovementModifier(
		FQueueInstancedMovementModifierParams(UTestAsyncModifier::StaticClass(), Fixture.MakeData(250.0)));
	REQUIRE(ParentHandle.IsValid());
	REQUIRE(SubclassHandle.IsValid());

	Fixture.Liaison->Tick(0.1f);

	CHECK(Fixture.Logic->CallLog->ActivationCount == 1);
	CHECK(SubclassLogic->CallLog->ActivationCount == 1);

	const FMovementModifierInstance* ParentModifier = Fixture.LastModifiers().FindActiveModifier(ParentHandle);
	const FMovementModifierInstance* SubclassModifier = Fixture.LastModifiers().FindActiveModifier(SubclassHandle);
	REQUIRE(ParentModifier != nullptr);
	REQUIRE(SubclassModifier != nullptr);
	CHECK(ParentModifier->GetLogicObject() == Fixture.Logic);
	CHECK(SubclassModifier->GetLogicObject() == SubclassLogic);
}

TEST_CASE("Mover::InstancedMovementModifier::CancelQueued", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	const FMoverInstanceHandle Handle = Fixture.Queue(Fixture.MakeData(250.0));
	REQUIRE(Handle.IsValid());

	// Cancelled before any tick, so the request is still sitting in the simulation's intake queue and is dropped
	// outright. The activation never happens at all, rather than starting and immediately ending.
	Fixture.TestObject->CancelInstancedMovementModifier(Handle);

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 0);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 0);
	CHECK(Fixture.Logic->CallLog->PreMovementCount == 0);
	CHECK(Fixture.Logic->CallLog->PostMovementCount == 0);
	CHECK(Fixture.LastModifiers().GetActiveModifiers().IsEmpty());

	// A second tick proves the dropped request was not merely deferred.
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 0);
	CHECK(Fixture.LastModifiers().GetActiveModifiers().IsEmpty());
}

TEST_CASE("Mover::InstancedMovementModifier::CancelActive", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	// Long enough that it would never expire on its own during this test, so a removal can only be the cancel.
	const FMoverInstanceHandle Handle = Fixture.Queue(Fixture.MakeData(100000.0));
	REQUIRE(Handle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.Logic->CallLog->ActivationCount == 1);
	REQUIRE(Fixture.LastModifiers().FindActiveModifier(Handle) != nullptr);

	// Already active, so the cancel cannot take effect until the simulation reaches its next substep boundary.
	Fixture.TestObject->CancelInstancedMovementModifier(Handle);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 0);

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 1);
	CHECK(Fixture.LastModifiers().GetActiveModifiers().IsEmpty());
	CHECK(Fixture.LastModifiers().FindActiveModifier(Handle) == nullptr);

	// Cancellation happens before the movement callbacks, so the cancelled substep must not tick it again.
	CHECK(Fixture.Logic->CallLog->PreMovementCount == 1);
	CHECK(Fixture.Logic->CallLog->PostMovementCount == 1);

	// Cancelling the same handle again is a no-op rather than a second deactivation.
	Fixture.TestObject->CancelInstancedMovementModifier(Handle);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 1);
}

TEST_CASE("Mover::InstancedMovementModifier::CancelInvalidAndCompleted", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	const FMoverInstanceHandle Handle = Fixture.Queue(Fixture.MakeData(250.0));
	REQUIRE(Handle.IsValid());

	// A default-constructed handle refers to no activation, so it must not disturb the live one.
	const FMoverInstanceHandle InvalidHandle;
	REQUIRE_FALSE(InvalidHandle.IsValid());
	Fixture.TestObject->CancelInstancedMovementModifier(InvalidHandle);

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 1);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 0);
	REQUIRE(Fixture.LastModifiers().FindActiveModifier(Handle) != nullptr);

	Fixture.TestObject->CancelInstancedMovementModifier(InvalidHandle);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 0);
	CHECK(Fixture.LastModifiers().FindActiveModifier(Handle) != nullptr);

	// Let it expire on its own: 250 ms duration against 100 ms ticks retires it on the fourth tick.
	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.Logic->CallLog->DeactivationCount == 1);
	REQUIRE(Fixture.LastModifiers().GetActiveModifiers().IsEmpty());

	// The handle now refers to a completed activation. Cancelling it must not deactivate anything a second time, and must
	// not resurrect or disturb the group.
	Fixture.TestObject->CancelInstancedMovementModifier(Handle);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 1);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 1);
	CHECK(Fixture.LastModifiers().GetActiveModifiers().IsEmpty());
}

TEST_CASE("Mover::InstancedMovementModifier::GameplayTagQueryUsesActivationData", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	// Two activations of the same logic report different tags, because the logic answers from each activation's data.
	TSharedRef<FTestSimpleModifierData> FlyingData = Fixture.MakeData(100000.0);
	FlyingData->GrantedTag = Mover_IsFlying;
	TSharedRef<FTestSimpleModifierData> SwimmingData = Fixture.MakeData(100000.0);
	SwimmingData->GrantedTag = Mover_IsSwimming;
	REQUIRE(Fixture.Queue(FlyingData).IsValid());
	REQUIRE(Fixture.Queue(SwimmingData).IsValid());

	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.LastModifiers().GetActiveModifiers().Num() == 2);
	CHECK(Fixture.LastModifiers().HasActiveModifierWithTag(Mover_IsFlying, /*bExactMatch*/ true));
	CHECK(Fixture.LastModifiers().HasActiveModifierWithTag(Mover_IsSwimming, /*bExactMatch*/ true));
	CHECK_FALSE(Fixture.LastModifiers().HasActiveModifierWithTag(Mover_IsFalling, /*bExactMatch*/ true));

	// The shared sync state utilities, which back UMoverComponent's queries, report them too. No mode is passed, so any
	// tag found came from the sync state's features.
	const FMoverSyncState& SyncState = Fixture.TestObject->LastSyncState;
	CHECK(UE::Mover::HasGameplayTagInSyncState(SyncState, /*ActiveMode*/ nullptr, Mover_IsFlying, /*bExactMatch*/ true));
	CHECK(UE::Mover::HasGameplayTagInSyncState(SyncState, /*ActiveMode*/ nullptr, Mover_IsSwimming, /*bExactMatch*/ true));
	CHECK_FALSE(UE::Mover::HasGameplayTagInSyncState(SyncState, /*ActiveMode*/ nullptr, Mover_IsFalling, /*bExactMatch*/ true));

	FGameplayTagContainer CollectedTags;
	UE::Mover::CollectGameplayTagsFromSyncState(SyncState, /*ActiveMode*/ nullptr, CollectedTags);
	CHECK(CollectedTags.HasTagExact(Mover_IsFlying));
	CHECK(CollectedTags.HasTagExact(Mover_IsSwimming));
	CHECK_FALSE(CollectedTags.HasTagExact(Mover_IsFalling));

	// Once an activation ends, its tag is gone from both queries.
	Fixture.TestObject->CancelInstancedMovementModifier(Fixture.LastModifiers().GetActiveModifiers()[0]->GetHandle());
	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(UE::Mover::HasGameplayTagInSyncState(Fixture.TestObject->LastSyncState, /*ActiveMode*/ nullptr, Mover_IsFlying, /*bExactMatch*/ true));
	CHECK(UE::Mover::HasGameplayTagInSyncState(Fixture.TestObject->LastSyncState, /*ActiveMode*/ nullptr, Mover_IsSwimming, /*bExactMatch*/ true));

	FGameplayTagContainer TagsAfterCancel;
	UE::Mover::CollectGameplayTagsFromSyncState(Fixture.TestObject->LastSyncState, /*ActiveMode*/ nullptr, TagsAfterCancel);
	CHECK_FALSE(TagsAfterCancel.HasTagExact(Mover_IsFlying));
	CHECK(TagsAfterCancel.HasTagExact(Mover_IsSwimming));
}

TEST_CASE("Mover::InstancedMovementModifier::ReplicatedActivationRebindsToRegisteredLogic", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	const FMoverInstanceHandle Handle = Fixture.Queue(Fixture.MakeData(100000.0));
	REQUIRE(Handle.IsValid());
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.LastModifiers().GetActiveModifiers().Num() == 1);

	// A replicated activation carries its logic class and data, but no logic object and no local handle.
	FMovementModifierInstanceGroup AuthorityGroup = Fixture.LastModifiers();
	FMovementModifierInstanceGroup ReceivedGroup = UE::Mover::Test::NetSerializeRoundTrip(AuthorityGroup);
	REQUIRE(ReceivedGroup.GetActiveModifiers().Num() == 1);

	const FMovementModifierInstance& Received = *ReceivedGroup.GetActiveModifiers()[0];
	CHECK_FALSE(Received.HasLogicObject());
	CHECK(Received.GetLogicClass() == UTestSimpleModifier::StaticClass());
	CHECK_FALSE(Received.GetHandle().IsValid());
	REQUIRE(Received.GetData() != nullptr);
	CHECK(Received.GetData()->GetScriptStruct() == FTestSimpleModifierData::StaticStruct());
	CHECK(static_cast<const FTestSimpleModifierData*>(Received.GetData())->PreMovementTickCount == 1);

	// Equality ignores the logic object and the handle, so the unbound copy doesn't read as a divergence from the authority.
	CHECK_FALSE(ReceivedGroup.ShouldReconcile(AuthorityGroup));

	// Without the logic registered, the activation can't run and is removed.
	FMovementModifierInstanceGroup UnresolvableGroup = ReceivedGroup;
	{
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
		UnresolvableGroup.ResolveMissingLogicObjects(TArray<TObjectPtr<UMovementModifierLogic>>());
	}
	CHECK(UnresolvableGroup.GetActiveModifiers().IsEmpty());

	// Fed back into the simulation as the start state, the tick binds it to the registered logic and runs it.
	const int32 PreMovementCountBeforeTick = Fixture.Logic->CallLog->PreMovementCount;
	FMoverSyncState CorrectedSyncState = Fixture.Liaison->GetCurrentSyncState();
	CorrectedSyncState.InstancedMovementModifiers = ReceivedGroup;
	REQUIRE_FALSE(CorrectedSyncState.InstancedMovementModifiers.GetActiveModifiers()[0]->HasLogicObject());
	Fixture.Liaison->SetCurrentSyncState(CorrectedSyncState);
	Fixture.Liaison->Tick(0.1f);

	const TArray<TSharedPtr<FMovementModifierInstance>>& ActiveModifiers = Fixture.LastModifiers().GetActiveModifiers();
	REQUIRE(ActiveModifiers.Num() == 1);
	CHECK(ActiveModifiers[0]->GetLogicObject() == Fixture.Logic);
	CHECK(Fixture.Logic->CallLog->PreMovementCount == PreMovementCountBeforeTick + 1);
	CHECK(static_cast<const FTestSimpleModifierData*>(ActiveModifiers[0]->GetData())->PreMovementTickCount == 2);
}

TEST_CASE("Mover::InstancedMovementModifier::IncompatibleDataIsNotBound", "[Mover][InstancedMovementModifier]")
{
	UTestSimpleModifier* Logic = NewObject<UTestSimpleModifier>(GetTransientPackage());
	REQUIRE(Logic != nullptr);
	TArray<TObjectPtr<UMovementModifierLogic>> RegisteredLogic;
	RegisteredLogic.Add(Logic);

	// Base data paired with a logic class that expects FTestSimpleModifierData, as a mismatched network payload could be.
	FMovementModifierInstance Mismatched(MakeShared<FMovementModifierInstancedData>(), UTestSimpleModifier::StaticClass());
	{
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
		CHECK_FALSE(Mismatched.ResolveMissingLogicObjects(RegisteredLogic));
	}
	CHECK_FALSE(Mismatched.HasLogicObject());

	FMovementModifierInstance Matched(MakeShared<FTestSimpleModifierData>(), UTestSimpleModifier::StaticClass());
	CHECK(Matched.ResolveMissingLogicObjects(RegisteredLogic));
	CHECK(Matched.GetLogicObject() == Logic);
}

TEST_CASE("Mover::InstancedMovementModifier::NetSerializeRejectsNonLogicClass", "[Mover][InstancedMovementModifier]")
{
	// A payload naming a class that isn't modifier logic loads without error, but reports no logic class, so it can never bind.
	UTestSimpleModifier* Logic = NewObject<UTestSimpleModifier>(GetTransientPackage());
	REQUIRE(Logic != nullptr);

	TArray<uint8> Bytes;
	{
		FObjectWriter Writer(Bytes);

		// Through the base class: FObjectWriter's own operator<< overloads hide FArchive's TCheckedObjPtr overload.
		FArchive& Ar = Writer;
		TCheckedObjPtr<UScriptStruct> DataType = FTestSimpleModifierData::StaticStruct();
		Ar << DataType;
		UObject* NotALogicClass = UMoverTestObject::StaticClass();
		Ar << NotALogicClass;
		FTestSimpleModifierData Data;
		Data.NetSerialize(Ar);
	}

	FMovementModifierInstance Loaded;
	FObjectReader Reader(Bytes);
	Loaded.NetSerialize(Reader);
	CHECK_FALSE(Reader.IsError());
	CHECK(Loaded.GetLogicClass() == nullptr);

	TArray<TObjectPtr<UMovementModifierLogic>> RegisteredLogic;
	RegisteredLogic.Add(Logic);
	CHECK_FALSE(Loaded.ResolveMissingLogicObjects(RegisteredLogic));
}

TEST_CASE("Mover::InstancedMovementModifier::UnregisteredLogicStaysAliveWhileModifierIsActive", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	const TWeakObjectPtr<UTestSimpleModifier> WeakLogic(Fixture.Logic);

	REQUIRE(Fixture.Queue(Fixture.MakeData(100000.0)).IsValid());
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.Logic->CallLog->ActivationCount == 1);

	// Unregistering removes the simulation's reference, but the modifier is still active and keeps using the logic.
	Fixture.Simulation->UnregisterModifierLogicClass(UTestSimpleModifier::StaticClass());
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Simulation->CopyRegisteredModifierLogicObjects().IsEmpty());
	REQUIRE(Fixture.LastModifiers().GetActiveModifiers().Num() == 1);

	const TSharedPtr<FTestInstancedModifierCallLog> CallLog = Fixture.Logic->CallLog;
	Fixture.Logic = nullptr;
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	CHECK(WeakLogic.IsValid());
	const TArray<TSharedPtr<FMovementModifierInstance>>& ActiveModifiers = Fixture.LastModifiers().GetActiveModifiers();
	REQUIRE(ActiveModifiers.Num() == 1);
	CHECK(ActiveModifiers[0]->GetLogicObject() == WeakLogic.Get());

	const int32 PreMovementCountBeforeTick = CallLog->PreMovementCount;
	Fixture.Liaison->Tick(0.1f);
	CHECK(CallLog->PreMovementCount == PreMovementCountBeforeTick + 1);
}

TEST_CASE("Mover::InstancedMovementModifier::UnregisteredLogicStaysAliveForSyncStateHistory", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	const TWeakObjectPtr<UTestSimpleModifier> WeakLogic(Fixture.Logic);

	REQUIRE(Fixture.Queue(Fixture.MakeData(150.0)).IsValid());
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.LastModifiers().GetActiveModifiers().Num() == 1);

	// A copy that no GC-visible property holds, like prediction history or the component's cached sync state.
	const FMovementModifierInstanceGroup History = Fixture.LastModifiers();

	// Once the modifier finishes, no reported state references the unregistered logic anymore.
	Fixture.Simulation->UnregisterModifierLogicClass(UTestSimpleModifier::StaticClass());
	for (int32 TickIndex = 0; TickIndex < 5 && !Fixture.LastModifiers().GetActiveModifiers().IsEmpty(); ++TickIndex)
	{
		Fixture.Liaison->Tick(0.1f);
	}
	REQUIRE(Fixture.Simulation->CopyRegisteredModifierLogicObjects().IsEmpty());
	REQUIRE(Fixture.LastModifiers().GetActiveModifiers().IsEmpty());

	Fixture.Logic = nullptr;
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	REQUIRE(WeakLogic.IsValid());
	REQUIRE(History.GetActiveModifiers().Num() == 1);
	CHECK(History.GetActiveModifiers()[0]->GetLogicObject() == WeakLogic.Get());
	CHECK_FALSE(History.HasActiveModifierWithTag(Mover_IsFlying, /*bExactMatch*/ true));
}

TEST_CASE("Mover::InstancedMovementModifier::LogicUnregisteredInItsRegistrationBatchIsNotRetained", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	const TWeakObjectPtr<UTestSimpleModifier> WeakLogic(Fixture.Logic);

	// The fixture's registration is still staged, so the two cancel out before anything can bind to the logic.
	Fixture.Simulation->UnregisterModifierLogicClass(UTestSimpleModifier::StaticClass());
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.Simulation->CopyRegisteredModifierLogicObjects().IsEmpty());
	CHECK(Fixture.Logic->CallLog->RegisteredCount == 0);

	Fixture.Logic = nullptr;
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	CHECK_FALSE(WeakLogic.IsValid());
}

TEST_CASE("Mover::InstancedMovementModifier::CancelFeaturesWithTagDropsQueuedModifier", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	TSharedRef<FTestSimpleModifierData> FlyingData = Fixture.MakeData(100000.0);
	FlyingData->GrantedTag = Mover_IsFlying;
	TSharedRef<FTestSimpleModifierData> SwimmingData = Fixture.MakeData(100000.0);
	SwimmingData->GrantedTag = Mover_IsSwimming;
	REQUIRE(Fixture.Queue(FlyingData).IsValid());
	const FMoverInstanceHandle SwimmingHandle = Fixture.Queue(SwimmingData);
	REQUIRE(SwimmingHandle.IsValid());

	// Still queued, and the logic registration is still only staged: the query answers through the logic the activation
	// will be bound to.
	CHECK(Fixture.Simulation->HasFeaturesWithTag(Mover_IsFlying, /*bRequireExactMatch*/ true));
	CHECK_FALSE(Fixture.Simulation->HasFeaturesWithTag(Mover_IsFalling, /*bRequireExactMatch*/ true));

	Fixture.Simulation->CancelFeaturesWithTag(Mover_IsFlying, /*bRequireExactMatch*/ true);
	CHECK_FALSE(Fixture.Simulation->HasFeaturesWithTag(Mover_IsFlying, /*bRequireExactMatch*/ true));
	CHECK(Fixture.Simulation->HasFeaturesWithTag(Mover_IsSwimming, /*bRequireExactMatch*/ true));

	// The cancelled activation never starts; the other one does.
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 1);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 0);
	const TArray<TSharedPtr<FMovementModifierInstance>>& ActiveModifiers = Fixture.LastModifiers().GetActiveModifiers();
	REQUIRE(ActiveModifiers.Num() == 1);
	CHECK(ActiveModifiers[0]->GetHandle() == SwimmingHandle);
}

TEST_CASE("Mover::InstancedMovementModifier::CancelFeaturesWithTagDeactivatesActiveModifier", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	TSharedRef<FTestSimpleModifierData> FlyingData = Fixture.MakeData(100000.0);
	FlyingData->GrantedTag = Mover_IsFlying;
	TSharedRef<FTestSimpleModifierData> SwimmingData = Fixture.MakeData(100000.0);
	SwimmingData->GrantedTag = Mover_IsSwimming;
	const FMoverInstanceHandle FlyingHandle = Fixture.Queue(FlyingData);
	const FMoverInstanceHandle SwimmingHandle = Fixture.Queue(SwimmingData);
	REQUIRE(FlyingHandle.IsValid());
	REQUIRE(SwimmingHandle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.LastModifiers().GetActiveModifiers().Num() == 2);
	REQUIRE(Fixture.Logic->CallLog->PreMovementCount == 2);

	// Active, so the request is recorded and applied at the next substep, before movement callbacks.
	Fixture.Simulation->CancelFeaturesWithTag(Mover_IsFlying, /*bRequireExactMatch*/ true);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 0);

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 1);
	CHECK(Fixture.LastModifiers().FindActiveModifier(FlyingHandle) == nullptr);
	CHECK(Fixture.LastModifiers().FindActiveModifier(SwimmingHandle) != nullptr);
	CHECK(Fixture.Logic->CallLog->PreMovementCount == 3);

	// The request is consumed: later ticks leave the remaining modifier alone.
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 1);
	CHECK(Fixture.LastModifiers().FindActiveModifier(SwimmingHandle) != nullptr);
}

TEST_CASE("Mover::InstancedMovementModifier::CancelFeaturesWithTagSparesLaterActivation", "[Mover][InstancedMovementModifier]")
{
	// Cancel-then-replace, as PlayMoverMontage does: an activation queued after the cancel request must survive it, even when both
	// reach the same tick.
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	TSharedRef<FTestSimpleModifierData> FirstData = Fixture.MakeData(100000.0);
	FirstData->GrantedTag = Mover_IsFlying;
	const FMoverInstanceHandle FirstHandle = Fixture.Queue(FirstData);
	REQUIRE(FirstHandle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.LastModifiers().FindActiveModifier(FirstHandle) != nullptr);

	Fixture.Simulation->CancelFeaturesWithTag(Mover_IsFlying, /*bRequireExactMatch*/ true);
	TSharedRef<FTestSimpleModifierData> ReplacementData = Fixture.MakeData(100000.0);
	ReplacementData->GrantedTag = Mover_IsFlying;
	const FMoverInstanceHandle ReplacementHandle = Fixture.Queue(ReplacementData);
	REQUIRE(ReplacementHandle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastModifiers().FindActiveModifier(FirstHandle) == nullptr);
	CHECK(Fixture.LastModifiers().FindActiveModifier(ReplacementHandle) != nullptr);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 2);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 1);

	// Nothing active with the tag: the replacement still starts.
	FInstancedModifierTestFixture FreshFixture;
	REQUIRE(FreshFixture.Simulation != nullptr);
	FreshFixture.Simulation->CancelFeaturesWithTag(Mover_IsFlying, /*bRequireExactMatch*/ true);
	TSharedRef<FTestSimpleModifierData> FreshData = FreshFixture.MakeData(100000.0);
	FreshData->GrantedTag = Mover_IsFlying;
	const FMoverInstanceHandle FreshHandle = FreshFixture.Queue(FreshData);
	REQUIRE(FreshHandle.IsValid());

	FreshFixture.Liaison->Tick(0.1f);
	CHECK(FreshFixture.LastModifiers().FindActiveModifier(FreshHandle) != nullptr);
}

namespace UE::Mover::Test
{
	/** A rooted test object and liaison with no logic registered, for tests that hand logic between simulations. */
	struct FBareSimulationFixture
	{
		FBareSimulationFixture()
		{
			TestObject = NewObject<UMoverTestObject>();
			TestObject->AddToRoot();

			Liaison = NewObject<UMoverTestBackendLiaison>();
			Liaison->AddToRoot();
			Liaison->Initialize(TestObject);

			Simulation = TestObject->GetSimulation();
		}

		~FBareSimulationFixture()
		{
			Liaison->Uninitialize();
			Liaison->RemoveFromRoot();
			Liaison->MarkAsGarbage();
			TestObject->RemoveFromRoot();
			TestObject->MarkAsGarbage();
		}

		/** Seeds the next tick with Modifiers as the active instanced modifiers, as a replicated or handed-over state would. */
		void SetActiveModifiers(const FMovementModifierInstanceGroup& Modifiers)
		{
			FMoverSyncState SyncState = Liaison->GetCurrentSyncState();
			SyncState.InstancedMovementModifiers = Modifiers;
			Liaison->SetCurrentSyncState(SyncState);
		}

		UMoverTestObject* TestObject = nullptr;
		UMoverTestBackendLiaison* Liaison = nullptr;
		UMoverSimulation* Simulation = nullptr;
	};
}

TEST_CASE("Mover::InstancedMovementModifier::LogicObjectsCarryOverToReplacementSimulation", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture First;
	REQUIRE(First.Simulation != nullptr);
	REQUIRE(First.Queue(First.MakeData(100000.0)).IsValid());
	First.Liaison->Tick(0.1f);
	REQUIRE(First.LastModifiers().GetActiveModifiers().Num() == 1);
	REQUIRE(First.Logic->CallLog->RegisteredCount == 1);

	// The state the replacement simulation resumes from carries the activation by logic class only.
	FMovementModifierInstanceGroup FirstModifiers = First.LastModifiers();
	const FMovementModifierInstanceGroup HandedOverModifiers = UE::Mover::Test::NetSerializeRoundTrip(FirstModifiers);
	REQUIRE(HandedOverModifiers.GetActiveModifiers().Num() == 1);

	// Carried over the way UMoverComponent::SetSimulation does it: the replacement uses the same logic object.
	UE::Mover::Test::FBareSimulationFixture Replacement;
	REQUIRE(Replacement.Simulation != nullptr);
	Replacement.Simulation->RegisterMissingModifierLogicObjects(First.Simulation->CopyRegisteredModifierLogicObjects());
	CHECK(Replacement.Simulation->IsModifierLogicClassRegistered(UTestSimpleModifier::StaticClass()));

	const int32 PreMovementCountBeforeTick = First.Logic->CallLog->PreMovementCount;
	Replacement.SetActiveModifiers(HandedOverModifiers);
	Replacement.Liaison->Tick(0.1f);

	const TArray<TSharedPtr<FMovementModifierInstance>>& ActiveModifiers = Replacement.TestObject->LastSyncState.InstancedMovementModifiers.GetActiveModifiers();
	REQUIRE(ActiveModifiers.Num() == 1);
	CHECK(ActiveModifiers[0]->GetLogicObject() == First.Logic);
	CHECK(First.Logic->CallLog->PreMovementCount == PreMovementCountBeforeTick + 1);

	// Registration callbacks are per simulation, so the replacement registering the same object fires OnRegistered again.
	CHECK(First.Logic->CallLog->RegisteredCount == 2);

	// New activations on the replacement bind to the carried-over object too.
	const FMoverInstanceHandle NewHandle = Replacement.TestObject->QueueInstancedMovementModifier(
		FQueueInstancedMovementModifierParams(UTestSimpleModifier::StaticClass(), First.MakeData(100000.0)));
	REQUIRE(NewHandle.IsValid());
	Replacement.Liaison->Tick(0.1f);
	const FMovementModifierInstance* NewModifier = Replacement.TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(NewHandle);
	REQUIRE(NewModifier != nullptr);
	CHECK(NewModifier->GetLogicObject() == First.Logic);

	// Without the carry-over, the same handed-over state has no logic to bind to and is dropped.
	UE::Mover::Test::FBareSimulationFixture Unprepared;
	REQUIRE(Unprepared.Simulation != nullptr);
	Unprepared.SetActiveModifiers(HandedOverModifiers);
	{
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
		Unprepared.Liaison->Tick(0.1f);
	}
	CHECK(Unprepared.TestObject->LastSyncState.InstancedMovementModifiers.GetActiveModifiers().IsEmpty());
}

TEST_CASE("Mover::InstancedMovementModifier::RegisterMissingLogicKeepsExistingRegistrations", "[Mover][InstancedMovementModifier]")
{
	UE::Mover::Test::FBareSimulationFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	UTestSimpleModifier* ExistingLogic = NewObject<UTestSimpleModifier>(GetTransientPackage());
	UTestSimpleModifier* CarriedLogic = NewObject<UTestSimpleModifier>(GetTransientPackage());
	Fixture.Simulation->RegisterModifierLogicObject(ExistingLogic);

	// The class is already staged, so the carried object is skipped rather than registered as a duplicate.
	TArray<TObjectPtr<UMovementModifierLogic>> LogicToCarry;
	LogicToCarry.Add(CarriedLogic);
	LogicToCarry.Add(CarriedLogic);
	Fixture.Simulation->RegisterMissingModifierLogicObjects(LogicToCarry);

	Fixture.Liaison->Tick(0.1f);
	const TArray<TObjectPtr<UMovementModifierLogic>> Registered = Fixture.Simulation->CopyRegisteredModifierLogicObjects();
	REQUIRE(Registered.Num() == 1);
	CHECK(Registered[0] == ExistingLogic);
	CHECK(ExistingLogic->CallLog->RegisteredCount == 1);
	CHECK(CarriedLogic->CallLog->RegisteredCount == 0);

	// Once the class is unregistered, carrying the object over registers it.
	Fixture.Simulation->UnregisterModifierLogicClass(UTestSimpleModifier::StaticClass());
	Fixture.Simulation->RegisterMissingModifierLogicObjects(LogicToCarry);
	Fixture.Liaison->Tick(0.1f);
	const TArray<TObjectPtr<UMovementModifierLogic>> RegisteredAfter = Fixture.Simulation->CopyRegisteredModifierLogicObjects();
	REQUIRE(RegisteredAfter.Num() == 1);
	CHECK(RegisteredAfter[0] == CarriedLogic);
	CHECK(CarriedLogic->CallLog->RegisteredCount == 1);
}

TEST_CASE("Mover::InstancedMovementModifier::SimulationTeardownUnregistersLogic", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.Logic->CallLog->RegisteredCount == 1);
	REQUIRE(Fixture.Logic->CallLog->UnregisteredCount == 0);

	// Uninitializing the liaison uninitializes its simulation, which pairs the OnRegistered with an OnUnregistered.
	UMoverSimulation* Simulation = Fixture.Simulation;
	Fixture.Liaison->Uninitialize();
	CHECK(Fixture.Logic->CallLog->UnregisteredCount == 1);
	CHECK(Simulation->CopyRegisteredModifierLogicObjects().IsEmpty());

	// A second teardown finds nothing left to unregister.
	Simulation->UnregisterAllModifierLogic();
	CHECK(Fixture.Logic->CallLog->UnregisteredCount == 1);
}

TEST_CASE("Mover::InstancedMovementModifier::SimulationTeardownDiscardsStagedRegistrations", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	// Torn down before any tick applied the staged registration: neither callback fires.
	UMoverSimulation* Simulation = Fixture.Simulation;
	Fixture.Liaison->Uninitialize();
	CHECK(Fixture.Logic->CallLog->RegisteredCount == 0);
	CHECK(Fixture.Logic->CallLog->UnregisteredCount == 0);
	CHECK(Simulation->CopyRegisteredModifierLogicObjects().IsEmpty());
}

TEST_CASE("Mover::InstancedMovementModifier::SimulationResetPairsRegistrationCallbacks", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture First;
	REQUIRE(First.Simulation != nullptr);
	First.Liaison->Tick(0.1f);
	REQUIRE(First.Logic->CallLog->RegisteredCount == 1);

	// The order UMoverComponent follows on a reset: save the logic objects, tear down the old simulation, then register the
	// saved objects with the new one.
	const TArray<TObjectPtr<UMovementModifierLogic>> SavedLogic = First.Simulation->CopyRegisteredModifierLogicObjects();
	First.Liaison->Uninitialize();
	CHECK(First.Logic->CallLog->UnregisteredCount == 1);

	UE::Mover::Test::FBareSimulationFixture Replacement;
	REQUIRE(Replacement.Simulation != nullptr);
	Replacement.Simulation->RegisterMissingModifierLogicObjects(SavedLogic);
	Replacement.Liaison->Tick(0.1f);

	CHECK(First.Logic->CallLog->RegisteredCount == 2);
	CHECK(First.Logic->CallLog->UnregisteredCount == 1);
	CHECK(Replacement.Simulation->CopyRegisteredModifierLogicObjects() == SavedLogic);
}

TEST_CASE("Mover::InstancedMovementModifier::ApplyActivationChangesFiresCallbacksForReplicatedState", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	const FMoverInstanceHandle Handle = Fixture.Queue(Fixture.MakeData(100000.0));
	REQUIRE(Handle.IsValid());
	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.Logic->CallLog->ActivationCount == 1);

	// What a sim proxy or a rollback receives: the activation by logic class, with the authority's start time and no handle.
	FMovementModifierInstanceGroup Local = Fixture.LastModifiers();
	const FMovementModifierInstanceGroup Replicated = UE::Mover::Test::NetSerializeRoundTrip(Local);
	REQUIRE(Replicated.GetActiveModifiers().Num() == 1);
	const double AuthorityStartTimeMs = Replicated.GetActiveModifiers()[0]->GetData()->StartSimTimeMs;
	REQUIRE(AuthorityStartTimeMs >= 0.0);

	const TArray<TObjectPtr<UMovementModifierLogic>> RegisteredLogic = Fixture.Simulation->CopyRegisteredModifierLogicObjects();
	FMoverSimContext SimContext;
	SimContext.Simulation = Fixture.Simulation;
	FMoverTimeStep LaterTimeStep;
	LaterTimeStep.BaseSimTimeMs = AuthorityStartTimeMs + 5000.0;
	const FMoverSyncState SyncState;
	const FMoverAuxStateContext AuxState;
	const FMovementModifierInstanceGroup Empty;

	SECTION("An activation that appears is bound and activated, keeping the authority's start time")
	{
		FMovementModifierInstanceGroup::ApplyActivationChanges(Empty, Replicated, RegisteredLogic, SimContext, LaterTimeStep, SyncState, AuxState);

		const FMovementModifierInstance& Started = *Replicated.GetActiveModifiers()[0];
		CHECK(Started.GetLogicObject() == Fixture.Logic);
		CHECK(Fixture.Logic->CallLog->ActivationCount == 2);
		CHECK(Fixture.Logic->CallLog->DeactivationCount == 0);
		CHECK(Started.GetData()->StartSimTimeMs == AuthorityStartTimeMs);
	}

	SECTION("An activation present in both states fires nothing, and the replicated copy takes the local handle")
	{
		FMovementModifierInstanceGroup::ApplyActivationChanges(Local, Replicated, RegisteredLogic, SimContext, LaterTimeStep, SyncState, AuxState);

		CHECK(Fixture.Logic->CallLog->ActivationCount == 1);
		CHECK(Fixture.Logic->CallLog->DeactivationCount == 0);
		CHECK(Replicated.GetActiveModifiers()[0]->GetHandle() == Handle);

		// Bound even though nothing started, so tag queries on every replicated update answer, not just the first.
		CHECK(Replicated.GetActiveModifiers()[0]->GetLogicObject() == Fixture.Logic);
		CHECK(Replicated.GetActiveModifiers()[0]->HasValidLogicAndData());
	}

	SECTION("An activation that disappears is deactivated")
	{
		FMovementModifierInstanceGroup::ApplyActivationChanges(Replicated, Empty, RegisteredLogic, SimContext, LaterTimeStep, SyncState, AuxState);

		CHECK(Fixture.Logic->CallLog->ActivationCount == 1);
		CHECK(Fixture.Logic->CallLog->DeactivationCount == 1);
	}

	FMoverTickStartData StartingState;
	FMoverSyncState ScratchSyncState;
	FMoverAuxStateContext ScratchAuxState;

	SECTION("Activations pair one-to-one, so a second activation of the same kind still counts as started")
	{
		FMovementModifierInstanceGroup Doubled = UE::Mover::Test::NetSerializeRoundTrip(Local);
		TArray<TSharedPtr<FMovementModifierInstance>> ToActivate;
		ToActivate.Add(MakeShared<FMovementModifierInstance>(Fixture.MakeData(100000.0), Fixture.Logic));
		Doubled.ActivateModifiers(ToActivate, SimContext, LaterTimeStep, StartingState, ScratchSyncState, ScratchAuxState);
		REQUIRE(Doubled.GetActiveModifiers().Num() == 2);
		REQUIRE(Fixture.Logic->CallLog->ActivationCount == 2);

		// The replicated copy is the same activation as Local's; only the added one starts.
		FMovementModifierInstanceGroup::ApplyActivationChanges(Local, Doubled, RegisteredLogic, SimContext, LaterTimeStep, SyncState, AuxState);
		CHECK(Fixture.Logic->CallLog->ActivationCount == 3);
		CHECK(Fixture.Logic->CallLog->DeactivationCount == 0);

		FMovementModifierInstanceGroup::ApplyActivationChanges(Doubled, Local, RegisteredLogic, SimContext, LaterTimeStep, SyncState, AuxState);
		CHECK(Fixture.Logic->CallLog->ActivationCount == 3);
		CHECK(Fixture.Logic->CallLog->DeactivationCount == 1);
	}

	SECTION("An activation replaced by another of the same kind ends, and the replacement starts without inheriting its handle")
	{
		// Same logic and data type as Local's activation, but started later: a different activation.
		TSharedRef<FTestSimpleModifierData> ReplacementData = Fixture.MakeData(100000.0);
		ReplacementData->StartSimTimeMs = AuthorityStartTimeMs + 1000.0;

		FMovementModifierInstanceGroup Replaced;
		TArray<TSharedPtr<FMovementModifierInstance>> ToActivate;
		ToActivate.Add(MakeShared<FMovementModifierInstance>(ReplacementData, Fixture.Logic));
		Replaced.ActivateModifiers(ToActivate, SimContext, LaterTimeStep, StartingState, ScratchSyncState, ScratchAuxState);
		REQUIRE(Replaced.GetActiveModifiers().Num() == 1);
		REQUIRE(Replaced.GetActiveModifiers()[0]->GetData()->StartSimTimeMs == AuthorityStartTimeMs + 1000.0);
		REQUIRE(Fixture.Logic->CallLog->ActivationCount == 2);

		FMovementModifierInstanceGroup::ApplyActivationChanges(Local, Replaced, RegisteredLogic, SimContext, LaterTimeStep, SyncState, AuxState);
		CHECK(Fixture.Logic->CallLog->DeactivationCount == 1);
		CHECK(Fixture.Logic->CallLog->ActivationCount == 3);
		CHECK(Replaced.GetActiveModifiers()[0]->GetHandle() != Handle);
	}
}

TEST_CASE("Mover::InstancedMovementModifier::AsyncSupportFiltering", "[Mover][InstancedMovementModifier]")
{
	UTestSimpleModifier* GameThreadLogic = NewObject<UTestSimpleModifier>(GetTransientPackage());
	UTestAsyncModifier* AsyncLogic = NewObject<UTestAsyncModifier>(GetTransientPackage());
	REQUIRE(GameThreadLogic != nullptr);
	REQUIRE(AsyncLogic != nullptr);
	CHECK_FALSE(GameThreadLogic->SupportsAsync());
	CHECK(AsyncLogic->SupportsAsync());

	FMoverSimContext SimContext;
	FMoverTimeStep TimeStep;
	FMoverTickStartData StartingState;
	FMoverSyncState SyncState;
	FMoverAuxStateContext AuxState;

	auto MakeData = []()
		{
			TSharedRef<FTestSimpleModifierData> Data = MakeShared<FTestSimpleModifierData>();
			Data->DurationMs = 100000.0;
			return Data;
		};

	TArray<TSharedPtr<FMovementModifierInstance>> ToActivate;
	ToActivate.Add(MakeShared<FMovementModifierInstance>(MakeData(), GameThreadLogic));
	ToActivate.Add(MakeShared<FMovementModifierInstance>(MakeData(), AsyncLogic));

	SECTION("RemoveModifiersWithoutAsyncSupport keeps only async logic, without deactivating what it removes")
	{
		FMovementModifierInstanceGroup Group;
		Group.ActivateModifiers(ToActivate, SimContext, TimeStep, StartingState, SyncState, AuxState);
		REQUIRE(Group.GetActiveModifiers().Num() == 2);

		{
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
			Group.RemoveModifiersWithoutAsyncSupport();
		}
		REQUIRE(Group.GetActiveModifiers().Num() == 1);
		CHECK(Group.GetActiveModifiers()[0]->GetLogicObject() == AsyncLogic);
		CHECK(GameThreadLogic->CallLog->DeactivationCount == 0);
	}

	SECTION("ApplyActivationChanges with bAsyncOnly fires callbacks only for async logic")
	{
		FMovementModifierInstanceGroup Current;
		Current.ActivateModifiers(ToActivate, SimContext, TimeStep, StartingState, SyncState, AuxState);
		REQUIRE(GameThreadLogic->CallLog->ActivationCount == 1);
		REQUIRE(AsyncLogic->CallLog->ActivationCount == 1);

		TArray<TObjectPtr<UMovementModifierLogic>> RegisteredLogic;
		RegisteredLogic.Add(GameThreadLogic);
		RegisteredLogic.Add(AsyncLogic);
		const FMovementModifierInstanceGroup Empty;

		FMovementModifierInstanceGroup::ApplyActivationChanges(Empty, Current, RegisteredLogic, SimContext, TimeStep, SyncState, AuxState, /*bAsyncOnly*/ true);
		CHECK(GameThreadLogic->CallLog->ActivationCount == 1);
		CHECK(AsyncLogic->CallLog->ActivationCount == 2);

		FMovementModifierInstanceGroup::ApplyActivationChanges(Current, Empty, RegisteredLogic, SimContext, TimeStep, SyncState, AuxState, /*bAsyncOnly*/ true);
		CHECK(GameThreadLogic->CallLog->DeactivationCount == 0);
		CHECK(AsyncLogic->CallLog->DeactivationCount == 1);
	}
}

TEST_CASE("Mover::InstancedMovementModifier::RequestsWaitOutResimulation", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	// Game thread requests aren't rewindable state, so a resimulated frame mustn't take them.
	const FMoverInstanceHandle Handle = Fixture.Queue(Fixture.MakeData(100000.0));
	REQUIRE(Handle.IsValid());
	Fixture.Liaison->SetResimulating(true);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 0);
	CHECK(Fixture.LastModifiers().FindActiveModifier(Handle) == nullptr);

	// The first tick of a new frame takes the request that waited.
	Fixture.Liaison->SetResimulating(false);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 1);
	REQUIRE(Fixture.LastModifiers().FindActiveModifier(Handle) != nullptr);

	// Cancellations wait the same way.
	Fixture.TestObject->CancelInstancedMovementModifier(Handle);
	Fixture.Liaison->SetResimulating(true);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 0);
	CHECK(Fixture.LastModifiers().FindActiveModifier(Handle) != nullptr);

	Fixture.Liaison->SetResimulating(false);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == 1);
	CHECK(Fixture.LastModifiers().FindActiveModifier(Handle) == nullptr);
}

TEST_CASE("Mover::InstancedMovementModifier::SpeedModifierAddsToMaxSpeed", "[Mover][InstancedMovementModifier]")
{
	UE::Mover::Test::FBareSimulationFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Simulation->RegisterModifierLogicObject(NewObject<UTestSpeedModifier>(GetTransientPackage()));

	constexpr float BaseSpeed = 100.0f;	// UMoveForwardMode's default
	Fixture.TestObject->WantsToMovePct = 1.0f;

	auto QueueBonus = [&Fixture](float MaxSpeedBonus)
		{
			TSharedPtr<FTestSpeedModifierData> Data = MakeShared<FTestSpeedModifierData>();
			Data->MaxSpeedBonus = MaxSpeedBonus;
			return Fixture.TestObject->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(UTestSpeedModifier::StaticClass(), Data));
		};

	auto LastSpeed = [&Fixture]()
		{
			const FMoverDefaultSyncState* SyncState = Fixture.TestObject->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
			return SyncState ? SyncState->GetVelocity_WorldSpace().X : -1.0;
		};

	// No modifier: base speed.
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(FMath::IsNearlyEqual(LastSpeed(), BaseSpeed));

	// Modifiers start on the working start state before the movement mode runs, so the tick that activates one already moves
	// at the new speed.
	const FMoverInstanceHandle FirstHandle = QueueBonus(50.0f);
	REQUIRE(FirstHandle.IsValid());
	Fixture.Liaison->Tick(0.1f);
	CHECK(FMath::IsNearlyEqual(LastSpeed(), BaseSpeed + 50.0f));
	Fixture.Liaison->Tick(0.1f);
	CHECK(FMath::IsNearlyEqual(LastSpeed(), BaseSpeed + 50.0f));

	// Bonuses stack.
	REQUIRE(QueueBonus(25.0f).IsValid());
	Fixture.Liaison->Tick(0.1f);
	CHECK(FMath::IsNearlyEqual(LastSpeed(), BaseSpeed + 75.0f));

	// Cancelling one removes only its bonus, on the tick it's deactivated.
	Fixture.TestObject->CancelInstancedMovementModifier(FirstHandle);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(FirstHandle) == nullptr);
	CHECK(FMath::IsNearlyEqual(LastSpeed(), BaseSpeed + 25.0f));
}

TEST_CASE("Mover::InstancedMovementModifier::QueueRejectsLogicTheSimulationCantRun", "[Mover][InstancedMovementModifier]")
{
	UE::Mover::Test::FBareSimulationFixture Fixture;
	UMoverTestObjectSimulation* TestSimulation = Cast<UMoverTestObjectSimulation>(Fixture.Simulation);
	REQUIRE(TestSimulation != nullptr);

	UTestSimpleModifier* GameThreadLogic = NewObject<UTestSimpleModifier>(GetTransientPackage());
	UTestAsyncModifier* AsyncLogic = NewObject<UTestAsyncModifier>(GetTransientPackage());
	TestSimulation->RegisterModifierLogicObject(GameThreadLogic);
	TestSimulation->RegisterModifierLogicObject(AsyncLogic);
	REQUIRE(TestSimulation->IsModifierLogicClassRegistered(UTestSimpleModifier::StaticClass()));

	// Stands in for a simulation that ticks off the game thread, such as ChaosMover's. Set after registering, since such a
	// simulation would refuse to register the game thread logic at all; this checks the queue-time rejection on its own.
	TestSimulation->bRequireAsyncModifierLogic = true;

	auto MakeData = []()
		{
			TSharedPtr<FTestSimpleModifierData> Data = MakeShared<FTestSimpleModifierData>();
			Data->DurationMs = 100000.0;
			return Data;
		};

	// Rejected at queue time, so no handle is handed out for an activation that would never run.
	{
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Fatal);
		const FMoverInstanceHandle RejectedHandle = Fixture.TestObject->QueueInstancedMovementModifier(
			FQueueInstancedMovementModifierParams(UTestSimpleModifier::StaticClass(), MakeData()));
		CHECK_FALSE(RejectedHandle.IsValid());
	}

	const FMoverInstanceHandle AcceptedHandle = Fixture.TestObject->QueueInstancedMovementModifier(
		FQueueInstancedMovementModifierParams(UTestAsyncModifier::StaticClass(), MakeData()));
	REQUIRE(AcceptedHandle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.TestObject->LastSyncState.InstancedMovementModifiers.GetActiveModifiers().Num() == 1);
	CHECK(Fixture.TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(AcceptedHandle) != nullptr);
	CHECK(GameThreadLogic->CallLog->ActivationCount == 0);
	CHECK(AsyncLogic->CallLog->ActivationCount == 1);
}

TEST_CASE("Mover::InstancedMovementModifier::QueueRejectsDataWhoseCloneReturnsNull", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	{
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Fatal);
		const FMoverInstanceHandle Handle = Fixture.TestObject->QueueInstancedMovementModifier(
			FQueueInstancedMovementModifierParams(UTestSimpleModifier::StaticClass(), MakeShared<FTestNullCloneModifierData>()));
		CHECK_FALSE(Handle.IsValid());
	}

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.LastModifiers().GetActiveModifiers().IsEmpty());
	CHECK(Fixture.Logic->CallLog->ActivationCount == 0);
}

TEST_CASE("Mover::InstancedMovementModifier::CallbacksSeeCurrentOutputState", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	const TSharedPtr<FTestInstancedModifierCallLog> CallLog = Fixture.Logic->CallLog;

	// Activation: the output state already holds the new modifier; the starting state is as it was at the start of the substep.
	const FMoverInstanceHandle CancelledHandle = Fixture.Queue(Fixture.MakeData(100000.0));
	REQUIRE(CancelledHandle.IsValid());
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(CallLog->ActivationCount == 1);
	CHECK(CallLog->LastActivationOutputModifierCount == 1);
	CHECK(CallLog->LastActivationStartingModifierCount == 0);

	// Cancellation: the output state no longer holds the cancelled modifier.
	Fixture.TestObject->CancelInstancedMovementModifier(CancelledHandle);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(CallLog->DeactivationCount == 1);
	CHECK(CallLog->LastDeactivationOutputModifierCount == 0);

	// Expiry: likewise already removed from the output state.
	REQUIRE(Fixture.Queue(Fixture.MakeData(50.0)).IsValid());
	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(CallLog->DeactivationCount == 2);
	CHECK(CallLog->LastDeactivationOutputModifierCount == 0);
	CHECK(Fixture.LastModifiers().GetActiveModifiers().IsEmpty());
}

TEST_CASE("Mover::InstancedMovementModifier::CancellationDrainedWithItsActivationPreventsIt", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	UMoverTestObjectSimulation* TestSimulation = Cast<UMoverTestObjectSimulation>(Fixture.Simulation);
	REQUIRE(TestSimulation != nullptr);

	// The game thread cancels after the activation left the intake queue but before the cancellations were drained, so both reach the
	// state machine on the same tick.
	const FMoverInstanceHandle Handle = Fixture.Queue(Fixture.MakeData(100000.0));
	REQUIRE(Handle.IsValid());
	TestSimulation->CancellationsToInjectOnNextDrain.Add(Handle);

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 0);
	CHECK(Fixture.LastModifiers().FindActiveModifier(Handle) == nullptr);

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 0);
	CHECK(Fixture.LastModifiers().GetActiveModifiers().IsEmpty());
}

TEST_CASE("Mover::InstancedMovementModifier::FindActiveModifierByLogicClass", "[Mover][InstancedMovementModifier]")
{
	UTestSpeedModifier* SpeedLogic = NewObject<UTestSpeedModifier>(GetTransientPackage());
	UTestAsyncModifier* AsyncLogic = NewObject<UTestAsyncModifier>(GetTransientPackage());
	REQUIRE(SpeedLogic != nullptr);
	REQUIRE(AsyncLogic != nullptr);

	FMoverSimContext SimContext;
	FMoverTimeStep TimeStep;
	FMoverTickStartData StartingState;
	FMoverSyncState SyncState;
	FMoverAuxStateContext AuxState;

	FMovementModifierInstanceGroup Group;
	CHECK(Group.FindActiveModifierByLogicClass(UTestSpeedModifier::StaticClass()) == nullptr);

	TArray<TSharedPtr<FMovementModifierInstance>> ToActivate;
	ToActivate.Add(MakeShared<FMovementModifierInstance>(MakeShared<FTestSpeedModifierData>(), SpeedLogic));
	ToActivate.Add(MakeShared<FMovementModifierInstance>(MakeShared<FTestSimpleModifierData>(), AsyncLogic));
	Group.ActivateModifiers(ToActivate, SimContext, TimeStep, StartingState, SyncState, AuxState);
	REQUIRE(Group.GetActiveModifiers().Num() == 2);

	// Exact class.
	const FMovementModifierInstance* FoundSpeed = Group.FindActiveModifierByLogicClass(UTestSpeedModifier::StaticClass());
	REQUIRE(FoundSpeed != nullptr);
	CHECK(FoundSpeed->GetLogicObject() == SpeedLogic);

	// A base class finds activations of its subclasses.
	const FMovementModifierInstance* FoundBySimpleBase = Group.FindActiveModifierByLogicClass(UTestSimpleModifier::StaticClass());
	REQUIRE(FoundBySimpleBase != nullptr);
	CHECK(FoundBySimpleBase->GetLogicObject() == AsyncLogic);

	// A null class finds nothing.
	CHECK(Group.FindActiveModifierByLogicClass(nullptr) == nullptr);

	// A class no active modifier uses finds nothing.
	FMovementModifierInstanceGroup AsyncOnlyGroup;
	TArray<TSharedPtr<FMovementModifierInstance>> AsyncOnly;
	AsyncOnly.Add(MakeShared<FMovementModifierInstance>(MakeShared<FTestSimpleModifierData>(), AsyncLogic));
	AsyncOnlyGroup.ActivateModifiers(AsyncOnly, SimContext, TimeStep, StartingState, SyncState, AuxState);
	REQUIRE(AsyncOnlyGroup.GetActiveModifiers().Num() == 1);
	CHECK(AsyncOnlyGroup.FindActiveModifierByLogicClass(UTestSpeedModifier::StaticClass()) == nullptr);
}

TEST_CASE("Mover::InstancedMovementModifier::RegistrationRejectsLogicTheSimulationCantRun", "[Mover][InstancedMovementModifier]")
{
	UE::Mover::Test::FBareSimulationFixture Fixture;
	UMoverTestObjectSimulation* TestSimulation = Cast<UMoverTestObjectSimulation>(Fixture.Simulation);
	REQUIRE(TestSimulation != nullptr);

	// Stands in for a simulation that ticks off the game thread, such as ChaosMover's, where registration callbacks run off it too.
	TestSimulation->bRequireAsyncModifierLogic = true;

	UTestSimpleModifier* GameThreadLogic = NewObject<UTestSimpleModifier>(GetTransientPackage());
	UTestAsyncModifier* AsyncLogic = NewObject<UTestAsyncModifier>(GetTransientPackage());

	{
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
		TestSimulation->RegisterModifierLogicObject(GameThreadLogic);
	}
	TestSimulation->RegisterModifierLogicObject(AsyncLogic);
	CHECK_FALSE(TestSimulation->IsModifierLogicClassRegistered(UTestSimpleModifier::StaticClass()));
	CHECK(TestSimulation->IsModifierLogicClassRegistered(UTestAsyncModifier::StaticClass()));

	Fixture.Liaison->Tick(0.1f);
	CHECK(GameThreadLogic->CallLog->RegisteredCount == 0);
	CHECK(AsyncLogic->CallLog->RegisteredCount == 1);

	// Carrying logic over from a replaced simulation applies the same rule.
	TArray<TObjectPtr<UMovementModifierLogic>> LogicToCarry;
	LogicToCarry.Add(GameThreadLogic);
	{
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
		TestSimulation->RegisterMissingModifierLogicObjects(LogicToCarry);
	}
	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(TestSimulation->IsModifierLogicClassRegistered(UTestSimpleModifier::StaticClass()));
	CHECK(GameThreadLogic->CallLog->RegisteredCount == 0);

	// Nothing was registered, so teardown has nothing to unregister for it either.
	Fixture.Liaison->Uninitialize();
	CHECK(GameThreadLogic->CallLog->UnregisteredCount == 0);
	CHECK(AsyncLogic->CallLog->UnregisteredCount == 1);
}

TEST_CASE("Mover::InstancedMovementModifier::ZeroLengthTickLeavesRequestsQueued", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	// A zero-length tick runs no substep, so it mustn't take requests it can't apply: they would wait in the state machine and be
	// applied by the next tick even if that tick resimulates a past frame.
	const FMoverInstanceHandle Handle = Fixture.Queue(Fixture.MakeData(100000.0));
	REQUIRE(Handle.IsValid());
	Fixture.Liaison->Tick(0.0f);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 0);

	Fixture.Liaison->SetResimulating(true);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 0);
	CHECK(Fixture.LastModifiers().FindActiveModifier(Handle) == nullptr);

	// The first tick of a new frame takes it.
	Fixture.Liaison->SetResimulating(false);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.Logic->CallLog->ActivationCount == 1);
	CHECK(Fixture.LastModifiers().FindActiveModifier(Handle) != nullptr);
}

TEST_CASE("Mover::InstancedMovementModifier::OnActivatedSeesStartTime", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);

	const FMoverInstanceHandle Handle = Fixture.Queue(Fixture.MakeData(100000.0));
	REQUIRE(Handle.IsValid());
	Fixture.Liaison->Tick(0.1f);

	const FMovementModifierInstance* Active = Fixture.LastModifiers().FindActiveModifier(Handle);
	REQUIRE(Active != nullptr);
	REQUIRE(Fixture.Logic->CallLog->ActivationCount == 1);

	// The start time is stamped before OnActivated runs, so the callback reads the real value rather than the unset sentinel.
	CHECK(Fixture.Logic->CallLog->LastActivationStartSimTimeMs >= 0.0);
	CHECK(Fixture.Logic->CallLog->LastActivationStartSimTimeMs == Active->GetData()->StartSimTimeMs);
}

TEST_CASE("Mover::InstancedMovementModifier::ContinuingActivationKeepsUnregisteredLogic", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	REQUIRE(Fixture.Queue(Fixture.MakeData(100000.0)).IsValid());
	Fixture.Liaison->Tick(0.1f);

	FMovementModifierInstanceGroup Local = Fixture.LastModifiers();
	REQUIRE(Local.GetActiveModifiers().Num() == 1);
	REQUIRE(Local.GetActiveModifiers()[0]->GetLogicObject() == Fixture.Logic);

	// The logic is unregistered locally while the authority keeps the activation running.
	Fixture.Simulation->UnregisterModifierLogicClass(UTestSimpleModifier::StaticClass());
	Fixture.Liaison->Tick(0.1f);
	const TArray<TObjectPtr<UMovementModifierLogic>> RegisteredLogic = Fixture.Simulation->CopyRegisteredModifierLogicObjects();
	REQUIRE(RegisteredLogic.IsEmpty());

	// The next replicated update carries the same activation by class only. It's kept bound to the logic it was running on, as it
	// would be where the simulation ticks, so tag queries on it still answer.
	FMovementModifierInstanceGroup Replicated = UE::Mover::Test::NetSerializeRoundTrip(Local);
	REQUIRE(Replicated.GetActiveModifiers().Num() == 1);
	CHECK_FALSE(Replicated.GetActiveModifiers()[0]->HasValidLogicAndData());

	FMoverSimContext SimContext;
	FMoverTimeStep TimeStep;
	const FMoverSyncState SyncState;
	const FMoverAuxStateContext AuxState;
	const int32 ActivationCountBefore = Fixture.Logic->CallLog->ActivationCount;
	const int32 DeactivationCountBefore = Fixture.Logic->CallLog->DeactivationCount;

	FMovementModifierInstanceGroup::ApplyActivationChanges(Local, Replicated, RegisteredLogic, SimContext, TimeStep, SyncState, AuxState);
	CHECK(Replicated.GetActiveModifiers()[0]->GetLogicObject() == Fixture.Logic);
	CHECK(Replicated.GetActiveModifiers()[0]->HasValidLogicAndData());
	CHECK(Fixture.Logic->CallLog->ActivationCount == ActivationCountBefore);
	CHECK(Fixture.Logic->CallLog->DeactivationCount == DeactivationCountBefore);
}

TEST_CASE("Mover::InstancedMovementModifier::DetectsIndistinguishableActivationCountChange", "[Mover][InstancedMovementModifier]")
{
	FInstancedModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	// Two activations of the same logic and data type, started in the same substep: identical matching keys.
	REQUIRE(Fixture.Queue(Fixture.MakeData(100000.0)).IsValid());
	REQUIRE(Fixture.Queue(Fixture.MakeData(100000.0)).IsValid());
	Fixture.Liaison->Tick(0.1f);

	FMovementModifierInstanceGroup Local = Fixture.LastModifiers();
	REQUIRE(Local.GetActiveModifiers().Num() == 2);
	const double SharedStartTimeMs = Local.GetActiveModifiers()[0]->GetData()->StartSimTimeMs;
	REQUIRE(Local.GetActiveModifiers()[1]->GetData()->StartSimTimeMs == SharedStartTimeMs);

	const TArray<TObjectPtr<UMovementModifierLogic>> RegisteredLogic = Fixture.Simulation->CopyRegisteredModifierLogicObjects();
	FMoverSimContext SimContext;
	FMoverTimeStep TimeStep;
	FMoverTickStartData StartingState;
	FMoverSyncState ScratchSyncState;
	FMoverAuxStateContext ScratchAuxState;
	const FMoverSyncState SyncState;
	const FMoverAuxStateContext AuxState;

	SECTION("Not detected while they all continue")
	{
		const FMovementModifierInstanceGroup Replicated = UE::Mover::Test::NetSerializeRoundTrip(Local);
		CHECK_FALSE(FMovementModifierInstanceGroup::HasIndistinguishableActivationCountChange(Local, Replicated));
	}

	SECTION("Detected when one ends and the other continues")
	{
		// The authority's state now holds only one of them: same key, so which one ended can't be told.
		TSharedRef<FTestSimpleModifierData> SurvivorData = Fixture.MakeData(100000.0);
		SurvivorData->StartSimTimeMs = SharedStartTimeMs;
		FMovementModifierInstanceGroup OneSurvivor;
		TArray<TSharedPtr<FMovementModifierInstance>> ToActivate;
		ToActivate.Add(MakeShared<FMovementModifierInstance>(SurvivorData, Fixture.Logic));
		OneSurvivor.ActivateModifiers(ToActivate, SimContext, TimeStep, StartingState, ScratchSyncState, ScratchAuxState);
		REQUIRE(OneSurvivor.GetActiveModifiers().Num() == 1);

		CHECK(FMovementModifierInstanceGroup::HasIndistinguishableActivationCountChange(Local, OneSurvivor));
		{
			// ApplyActivationChanges logs the ambiguity as a warning, by design.
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
			FMovementModifierInstanceGroup::ApplyActivationChanges(Local, OneSurvivor, RegisteredLogic, SimContext, TimeStep, SyncState, AuxState);
		}
	}
}
