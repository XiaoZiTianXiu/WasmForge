// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Logging/LogScopedVerbosityOverride.h"
#include "MoverLog.h"
#include "MoverTestBackendLiaison.h"
#include "MoverTestLayeredMoves.h"
#include "MoverTestObject.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

TEST_CASE("Mover::Workflow::LayeredMoveParamsAndLegacyForwarding", "[Mover][Workflow][LayeredMove]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TSharedPtr<FTestContextAwareLayeredMove> ContextMove = MakeShared<FTestContextAwareLayeredMove>();
	TSharedPtr<FTestLegacyLayeredMove> LegacyMove = MakeShared<FTestLegacyLayeredMove>();
	TSharedPtr<FTestLayeredMoveCallLog> ContextLog = ContextMove->CallLog;
	TSharedPtr<FTestLayeredMoveCallLog> LegacyLog = LegacyMove->CallLog;

	TestObj->QueueLayeredMove(FQueueLayeredMoveParams(ContextMove));
	TestObj->QueueLayeredMove(FQueueLayeredMoveParams(LegacyMove));
	Liaison->Tick(0.1f);

	CHECK(ContextLog->ActivationCallCount == 1);
	CHECK(ContextLog->LastActivationTimeMs == 0);
	CHECK(ContextLog->GenerateMoveCallCount == 1);
	CHECK(ContextLog->GenerateServerFrames == TArray<int32>({ 0 }));
	CHECK(LegacyLog->ActivationCallCount == 1);
	CHECK(LegacyLog->GenerateMoveCallCount == 1);

	// Deliberately CHECK-and-guard rather than REQUIRE: a REQUIRE here would abort the test case before
	// the teardown below, leaving the liaison initialized and bound for the rest of the test binary run.
	const FMoverDefaultSyncState* OutputSync = TestObj->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	CHECK(OutputSync != nullptr);
	if (OutputSync)
	{
		CHECK(OutputSync->GetVelocity_WorldSpace().Equals(FVector(15.0f, 0.0f, 0.0f), KINDA_SMALL_NUMBER));
	}

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::LayeredMoveDurationAndDeactivation", "[Mover][Workflow][LayeredMove]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	TSharedPtr<FTestContextAwareLayeredMove> Move = MakeShared<FTestContextAwareLayeredMove>();
	Move->DurationMs = 100.0f;
	TSharedPtr<FTestLayeredMoveCallLog> CallLog = Move->CallLog;
	TestObj->QueueLayeredMove(FQueueLayeredMoveParams(Move));

	Liaison->Tick(0.1f);
	CHECK(CallLog->ActivationCallCount == 1);
	CHECK(CallLog->DeactivationCallCount == 0);

	Liaison->Tick(0.1f);
	CHECK(CallLog->GenerateMoveCallCount == 1);
	CHECK(CallLog->DeactivationCallCount == 1);
	CHECK(CallLog->LastDeactivationTimeMs == Catch::Approx(100.0).margin(KINDA_SMALL_NUMBER));

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

namespace UE::Mover::Test
{
	/** The simulation's registered logic objects, copied out of the locked read. */
	TArray<TObjectPtr<ULayeredMoveLogic>> GetRegisteredObjects(const UMoverSimulation& Sim)
	{
		TArray<TObjectPtr<ULayeredMoveLogic>> Registered;
		Sim.ReadRegisteredMoveLogicObjects([&Registered](const TArray<TObjectPtr<ULayeredMoveLogic>>& RegisteredMoves)
			{
				Registered = RegisteredMoves;
			});
		return Registered;
	}

	/** A layered move queued by logic class only, the way UMoverComponent queues activations. */
	TSharedPtr<FLayeredMoveInstance> MakeClassOnlyTestMove()
	{
		return MakeShared<FLayeredMoveInstance>(MakeShared<FLayeredMoveInstancedData>(), UTestLayeredMoveLogic::StaticClass());
	}
}

// These tests CHECK-and-guard rather than REQUIRE, for the same teardown reason as above.

TEST_CASE("Mover::Workflow::LayeredMoveLogicRegistrationBindsQueuedMove", "[Mover][Workflow][LayeredMove]")
{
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

		// Register and queue in the same frame: the tick must apply the registration before binding the queued move.
		Sim->RegisterMoveLogicObject(Logic);
		Sim->QueueLayeredMoveInstance(UE::Mover::Test::MakeClassOnlyTestMove());
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).IsEmpty());

		Liaison->Tick(0.1f);

		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Num() == 1);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Contains(Logic));
		CHECK(Logic->StartCallCount == 1);
		CHECK(Logic->GenerateMoveCallCount == 1);

		const FLayeredMoveInstance* ActiveMove = TestObj->LastSyncState.LayeredMoveInstances.FindActiveMove<UTestLayeredMoveLogic>();
		CHECK(ActiveMove != nullptr);
		if (ActiveMove)
		{
			CHECK(ActiveMove->GetLogicObject() == Logic);
		}

		const FMoverDefaultSyncState* OutputSync = TestObj->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
		CHECK(OutputSync != nullptr);
		if (OutputSync)
		{
			CHECK(OutputSync->GetVelocity_WorldSpace().Equals(FVector(20.0f, 0.0f, 0.0f), KINDA_SMALL_NUMBER));
		}
	}

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::LayeredMoveWithUnregisteredLogicIsDropped", "[Mover][Workflow][LayeredMove]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	UMoverSimulation* Sim = TestObj->GetSimulation();
	CHECK(Sim != nullptr);
	if (Sim)
	{
		Sim->QueueLayeredMoveInstance(UE::Mover::Test::MakeClassOnlyTestMove());

		{
			// The dropped move logs a warning by design; keep it out of the log so CI doesn't flag a passing run.
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
			Liaison->Tick(0.1f);
		}

		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).IsEmpty());
		CHECK(TestObj->LastSyncState.LayeredMoveInstances.FindActiveMove<UTestLayeredMoveLogic>() == nullptr);
		CHECK(TestObj->LastSyncState.LayeredMoveInstances.FindQueuedMove<UTestLayeredMoveLogic>() == nullptr);

		const FMoverDefaultSyncState* OutputSync = TestObj->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
		CHECK(OutputSync != nullptr);
		if (OutputSync)
		{
			CHECK(OutputSync->GetVelocity_WorldSpace().IsNearlyZero(KINDA_SMALL_NUMBER));
		}
	}

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::LayeredMoveLogicRegistryQueriesIncludeStagedChanges", "[Mover][Workflow][LayeredMove]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	UMoverSimulation* Sim = TestObj->GetSimulation();
	CHECK(Sim != nullptr);
	if (Sim)
	{
		const TSubclassOf<ULayeredMoveLogic> TestLogicClass = UTestLayeredMoveLogic::StaticClass();
		CHECK_FALSE(Sim->IsMoveLogicClassRegistered(TestLogicClass));
		CHECK(Sim->FindRegisteredMoveLogicObject(ULayeredMoveLogic::StaticClass()) == nullptr);

		// Staged, not yet processed: queries already report it, while the sim-thread array does not.
		UTestLayeredMoveLogic* Logic = NewObject<UTestLayeredMoveLogic>(TestObj);
		Sim->RegisterMoveLogicObject(Logic);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).IsEmpty());
		CHECK(Sim->IsMoveLogicClassRegistered(TestLogicClass));
		CHECK(Sim->FindRegisteredMoveLogicObject(ULayeredMoveLogic::StaticClass()) == Logic);
		CHECK(Sim->GetRegisteredMoveLogicClasses() == TArray<TSubclassOf<ULayeredMoveLogic>>({ TestLogicClass }));

		Liaison->Tick(0.1f);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Num() == 1);
		CHECK(Sim->IsMoveLogicClassRegistered(TestLogicClass));

		// A staged unregistration is reported before the tick processes it.
		Sim->UnregisterMoveLogicClass(TestLogicClass);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Num() == 1);
		CHECK_FALSE(Sim->IsMoveLogicClassRegistered(TestLogicClass));
		CHECK(Sim->FindRegisteredMoveLogicObject(ULayeredMoveLogic::StaticClass()) == nullptr);
		CHECK(Sim->GetRegisteredMoveLogicClasses().IsEmpty());

		Liaison->Tick(0.1f);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).IsEmpty());
		CHECK_FALSE(Sim->IsMoveLogicClassRegistered(TestLogicClass));
	}

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::LayeredMoveLogicObjectsCarryOverToReplacementSimulation", "[Mover][Workflow][LayeredMove]")
{
	UMoverTestObject* FirstTestObj = NewObject<UMoverTestObject>();
	REQUIRE(FirstTestObj != nullptr);
	UMoverTestObject* SecondTestObj = NewObject<UMoverTestObject>();
	REQUIRE(SecondTestObj != nullptr);

	UMoverTestBackendLiaison* FirstLiaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(FirstLiaison != nullptr);
	FirstLiaison->Initialize(FirstTestObj);
	UMoverTestBackendLiaison* SecondLiaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(SecondLiaison != nullptr);
	SecondLiaison->Initialize(SecondTestObj);

	UMoverSimulation* FirstSim = FirstTestObj->GetSimulation();
	UMoverSimulation* SecondSim = SecondTestObj->GetSimulation();
	CHECK(FirstSim != nullptr);
	CHECK(SecondSim != nullptr);
	if (FirstSim && SecondSim)
	{
		const TSubclassOf<ULayeredMoveLogic> TestLogicClass = UTestLayeredMoveLogic::StaticClass();
		UTestLayeredMoveLogic* Logic = NewObject<UTestLayeredMoveLogic>(FirstTestObj);

		// The copy includes staged registrations, as well as processed ones.
		FirstSim->RegisterMoveLogicObject(Logic);
		CHECK(FirstSim->CopyRegisteredMoveLogicObjects() == TArray<TObjectPtr<ULayeredMoveLogic>>({ Logic }));
		FirstLiaison->Tick(0.1f);
		CHECK(FirstSim->CopyRegisteredMoveLogicObjects() == TArray<TObjectPtr<ULayeredMoveLogic>>({ Logic }));

		// Hand the objects to another simulation the way UMoverComponent::SetSimulation does when a simulation is replaced.
		for (const TObjectPtr<ULayeredMoveLogic>& MoveLogicObject : FirstSim->CopyRegisteredMoveLogicObjects())
		{
			SecondSim->RegisterMoveLogicObject(MoveLogicObject);
		}

		SecondSim->QueueLayeredMoveInstance(UE::Mover::Test::MakeClassOnlyTestMove());
		SecondLiaison->Tick(0.1f);

		// The replacement simulation uses the same object, so existing pointers to it stay valid.
		CHECK(UE::Mover::Test::GetRegisteredObjects(*SecondSim).Num() == 1);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*SecondSim).Contains(Logic));
		CHECK(Logic->StartCallCount == 1);

		const FLayeredMoveInstance* ActiveMove = SecondTestObj->LastSyncState.LayeredMoveInstances.FindActiveMove<UTestLayeredMoveLogic>();
		CHECK(ActiveMove != nullptr);
		if (ActiveMove)
		{
			CHECK(ActiveMove->GetLogicObject() == Logic);
		}

		// A staged unregistration is excluded from the copy.
		SecondSim->UnregisterMoveLogicClass(TestLogicClass);
		CHECK(SecondSim->CopyRegisteredMoveLogicObjects().IsEmpty());
	}

	SecondLiaison->Uninitialize();
	SecondLiaison->MarkAsGarbage();
	FirstLiaison->Uninitialize();
	FirstLiaison->MarkAsGarbage();
	SecondTestObj->MarkAsGarbage();
	FirstTestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::UnregisteredLogicStaysAliveWhileMoveIsActive", "[Mover][Workflow][LayeredMove]")
{
	// Rooted so this test's GC pass keeps them. The test object's LastSyncState is the only GC-visible owner of the move.
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);
	TestObj->AddToRoot();

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->AddToRoot();
	Liaison->Initialize(TestObj);

	UMoverSimulation* Sim = TestObj->GetSimulation();
	CHECK(Sim != nullptr);
	if (Sim)
	{
		// Outered to the transient package, so nothing but the simulation and the move reference it.
		UTestLayeredMoveLogic* Logic = NewObject<UTestLayeredMoveLogic>(GetTransientPackage());
		const TWeakObjectPtr<UTestLayeredMoveLogic> WeakLogic(Logic);

		Sim->RegisterMoveLogicObject(Logic);
		Sim->QueueLayeredMoveInstance(UE::Mover::Test::MakeClassOnlyTestMove());
		Liaison->Tick(0.1f);
		CHECK(Logic->StartCallCount == 1);

		// Unregistering removes the simulation's reference, but the move is still active and keeps using the logic.
		Sim->UnregisterMoveLogicClass(UTestLayeredMoveLogic::StaticClass());
		Liaison->Tick(0.1f);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).IsEmpty());
		CHECK(TestObj->LastSyncState.LayeredMoveInstances.FindActiveMove<UTestLayeredMoveLogic>() != nullptr);

		Logic = nullptr;
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

		CHECK(WeakLogic.IsValid());
		const FLayeredMoveInstance* ActiveMove = TestObj->LastSyncState.LayeredMoveInstances.FindActiveMove<UTestLayeredMoveLogic>();
		CHECK(ActiveMove != nullptr);
		if (ActiveMove && WeakLogic.IsValid())
		{
			CHECK(ActiveMove->GetLogicObject() == WeakLogic.Get());

			const int32 GenerateMoveCallCountBeforeTick = WeakLogic->GenerateMoveCallCount;
			Liaison->Tick(0.1f);
			CHECK(WeakLogic->GenerateMoveCallCount == GenerateMoveCallCountBeforeTick + 1);
		}
	}

	Liaison->Uninitialize();
	Liaison->RemoveFromRoot();
	Liaison->MarkAsGarbage();
	TestObj->RemoveFromRoot();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::LogicUnregisteredInItsRegistrationBatchIsNotRetained", "[Mover][Workflow][LayeredMove]")
{
	// Rooted so this test's GC pass keeps them.
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);
	TestObj->AddToRoot();

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->AddToRoot();
	Liaison->Initialize(TestObj);

	UMoverSimulation* Sim = TestObj->GetSimulation();
	CHECK(Sim != nullptr);
	if (Sim)
	{
		// Outered to the transient package, so nothing but the simulation references it.
		UTestLayeredMoveLogic* Logic = NewObject<UTestLayeredMoveLogic>(GetTransientPackage());
		const TWeakObjectPtr<UTestLayeredMoveLogic> WeakLogic(Logic);

		// Both staged before the tick processes them, so nothing can bind to the logic in between.
		Sim->RegisterMoveLogicObject(Logic);
		Sim->UnregisterMoveLogicClass(UTestLayeredMoveLogic::StaticClass());
		Liaison->Tick(0.1f);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).IsEmpty());

		Logic = nullptr;
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

		CHECK_FALSE(WeakLogic.IsValid());
	}

	Liaison->Uninitialize();
	Liaison->RemoveFromRoot();
	Liaison->MarkAsGarbage();
	TestObj->RemoveFromRoot();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::DestroyedStagedRegistrationDoesNotUnregister", "[Mover][Workflow][LayeredMove]")
{
	// Rooted so this test's GC pass keeps them.
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);
	TestObj->AddToRoot();

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->AddToRoot();
	Liaison->Initialize(TestObj);

	UMoverSimulation* Sim = TestObj->GetSimulation();
	CHECK(Sim != nullptr);
	if (Sim)
	{
		const TSubclassOf<ULayeredMoveLogic> TestLogicClass = UTestLayeredMoveLogic::StaticClass();
		UTestLayeredMoveLogic* RegisteredLogic = NewObject<UTestLayeredMoveLogic>(GetTransientPackage());
		const TWeakObjectPtr<UTestLayeredMoveLogic> WeakRegisteredLogic(RegisteredLogic);
		Sim->RegisterMoveLogicObject(RegisteredLogic);
		Liaison->Tick(0.1f);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Contains(RegisteredLogic));

		// Stage a second registration, then destroy its object before the tick processes it.
		UTestLayeredMoveLogic* DestroyedLogic = NewObject<UTestLayeredMoveLogic>(GetTransientPackage());
		const TWeakObjectPtr<UTestLayeredMoveLogic> WeakDestroyedLogic(DestroyedLogic);
		Sim->RegisterMoveLogicObject(DestroyedLogic);
		DestroyedLogic->MarkAsGarbage();
		DestroyedLogic = nullptr;
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

		// Precondition: GC really destroyed the staged object, so the staged entry's pointer is now null.
		CHECK_FALSE(WeakDestroyedLogic.IsValid());
		CHECK(WeakRegisteredLogic.IsValid());

		// The failed registration must not be treated as an unregistration of the class.
		CHECK(Sim->IsMoveLogicClassRegistered(TestLogicClass));
		{
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
			Liaison->Tick(0.1f);
		}
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Num() == 1);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Contains(WeakRegisteredLogic.Get()));
	}

	Liaison->Uninitialize();
	Liaison->RemoveFromRoot();
	Liaison->MarkAsGarbage();
	TestObj->RemoveFromRoot();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::LayeredMoveWithIncompatibleDataIsDropped", "[Mover][Workflow][LayeredMove]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	UMoverSimulation* Sim = TestObj->GetSimulation();
	CHECK(Sim != nullptr);
	if (Sim)
	{
		UTestTypedLayeredMoveLogic* Logic = NewObject<UTestTypedLayeredMoveLogic>(TestObj);
		Sim->RegisterMoveLogicObject(Logic);

		// Base data paired with a logic class that expects FTestTypedLayeredMoveData, as a mismatched network payload could be.
		Sim->QueueLayeredMoveInstance(MakeShared<FLayeredMoveInstance>(MakeShared<FLayeredMoveInstancedData>(), UTestTypedLayeredMoveLogic::StaticClass()));
		{
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
			Liaison->Tick(0.1f);
		}

		CHECK(Logic->StartCallCount == 0);
		CHECK(Logic->GenerateMoveCallCount == 0);
		CHECK(TestObj->LastSyncState.LayeredMoveInstances.FindActiveMove<UTestTypedLayeredMoveLogic>() == nullptr);

		// Data of the expected type is still bound.
		Sim->QueueLayeredMoveInstance(MakeShared<FLayeredMoveInstance>(MakeShared<FTestTypedLayeredMoveData>(), UTestTypedLayeredMoveLogic::StaticClass()));
		Liaison->Tick(0.1f);

		CHECK(Logic->StartCallCount == 1);
		const FLayeredMoveInstance* ActiveMove = TestObj->LastSyncState.LayeredMoveInstances.FindActiveMove<UTestTypedLayeredMoveLogic>();
		CHECK(ActiveMove != nullptr);
		if (ActiveMove)
		{
			CHECK(ActiveMove->GetLogicObject() == Logic);
		}
	}

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::FindRegisteredMoveLogicObjectReturnsTheObjectThatWillBeBound", "[Mover][Workflow][LayeredMove]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	UMoverSimulation* Sim = TestObj->GetSimulation();
	CHECK(Sim != nullptr);
	if (Sim)
	{
		const TSubclassOf<ULayeredMoveLogic> TestLogicClass = UTestLayeredMoveLogic::StaticClass();

		UTestLayeredMoveLogic* FirstLogic = NewObject<UTestLayeredMoveLogic>(TestObj);
		Sim->RegisterMoveLogicObject(FirstLogic);
		Liaison->Tick(0.1f);
		CHECK(Sim->FindRegisteredMoveLogicObject(ULayeredMoveLogic::StaticClass()) == FirstLogic);

		// Staged: a duplicate registration (ignored), an unregistration, then a registration that takes effect.
		UTestLayeredMoveLogic* IgnoredLogic = NewObject<UTestLayeredMoveLogic>(TestObj);
		UTestLayeredMoveLogic* ReplacementLogic = NewObject<UTestLayeredMoveLogic>(TestObj);
		ReplacementLogic->SetInstancedDataType(FTestTypedLayeredMoveData::StaticStruct());
		Sim->RegisterMoveLogicObject(IgnoredLogic);
		Sim->UnregisterMoveLogicClass(TestLogicClass);
		Sim->RegisterMoveLogicObject(ReplacementLogic);

		// The query answers with the object the tick will register, and its data type is the object's own, not the CDO's.
		const ULayeredMoveLogic* FoundLogic = Sim->FindRegisteredMoveLogicObject(ULayeredMoveLogic::StaticClass());
		CHECK(FoundLogic == ReplacementLogic);
		CHECK(GetDefault<UTestLayeredMoveLogic>()->GetInstancedDataType() == FLayeredMoveInstancedData::StaticStruct());
		if (FoundLogic)
		{
			CHECK(FoundLogic->GetInstancedDataType() == FTestTypedLayeredMoveData::StaticStruct());
		}

		{
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
			Liaison->Tick(0.1f);
		}
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Num() == 1);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Contains(ReplacementLogic));
		CHECK(Sim->FindRegisteredMoveLogicObject(ULayeredMoveLogic::StaticClass()) == ReplacementLogic);
	}

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::LayeredMoveLogicDuplicateRegistrationIsIgnored", "[Mover][Workflow][LayeredMove]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	UMoverSimulation* Sim = TestObj->GetSimulation();
	CHECK(Sim != nullptr);
	if (Sim)
	{
		UTestLayeredMoveLogic* FirstLogic = NewObject<UTestLayeredMoveLogic>(TestObj);
		Sim->RegisterMoveLogicObject(FirstLogic);
		Liaison->Tick(0.1f);

		// Registering a second object of an already-registered class logs a warning and keeps the first.
		UTestLayeredMoveLogic* SecondLogic = NewObject<UTestLayeredMoveLogic>(TestObj);
		Sim->RegisterMoveLogicObject(SecondLogic);
		Sim->QueueLayeredMoveInstance(UE::Mover::Test::MakeClassOnlyTestMove());
		{
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
			Liaison->Tick(0.1f);
		}

		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Num() == 1);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Contains(FirstLogic));
		CHECK(FirstLogic->StartCallCount == 1);
		CHECK(SecondLogic->StartCallCount == 0);

		const FLayeredMoveInstance* ActiveMove = TestObj->LastSyncState.LayeredMoveInstances.FindActiveMove<UTestLayeredMoveLogic>();
		CHECK(ActiveMove != nullptr);
		if (ActiveMove)
		{
			CHECK(ActiveMove->GetLogicObject() == FirstLogic);
		}
	}

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}

TEST_CASE("Mover::Workflow::LayeredMoveLogicUnregisterAndReregister", "[Mover][Workflow][LayeredMove]")
{
	UMoverTestObject* TestObj = NewObject<UMoverTestObject>();
	REQUIRE(TestObj != nullptr);

	UMoverTestBackendLiaison* Liaison = NewObject<UMoverTestBackendLiaison>();
	REQUIRE(Liaison != nullptr);
	Liaison->Initialize(TestObj);

	UMoverSimulation* Sim = TestObj->GetSimulation();
	CHECK(Sim != nullptr);
	if (Sim)
	{
		UTestLayeredMoveLogic* FirstLogic = NewObject<UTestLayeredMoveLogic>(TestObj);
		Sim->RegisterMoveLogicObject(FirstLogic);
		Liaison->Tick(0.1f);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Contains(FirstLogic));

		// A move queued after unregistering must not bind to the removed logic.
		Sim->UnregisterMoveLogicClass(UTestLayeredMoveLogic::StaticClass());
		Sim->QueueLayeredMoveInstance(UE::Mover::Test::MakeClassOnlyTestMove());
		{
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Error);
			Liaison->Tick(0.1f);
		}
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).IsEmpty());
		CHECK(FirstLogic->StartCallCount == 0);
		CHECK(TestObj->LastSyncState.LayeredMoveInstances.FindActiveMove<UTestLayeredMoveLogic>() == nullptr);

		// Registering a new object of the same class binds later moves to the new object.
		UTestLayeredMoveLogic* SecondLogic = NewObject<UTestLayeredMoveLogic>(TestObj);
		Sim->RegisterMoveLogicObject(SecondLogic);
		Sim->QueueLayeredMoveInstance(UE::Mover::Test::MakeClassOnlyTestMove());
		Liaison->Tick(0.1f);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Num() == 1);
		CHECK(UE::Mover::Test::GetRegisteredObjects(*Sim).Contains(SecondLogic));
		CHECK(FirstLogic->StartCallCount == 0);
		CHECK(SecondLogic->StartCallCount == 1);

		const FLayeredMoveInstance* ActiveMove = TestObj->LastSyncState.LayeredMoveInstances.FindActiveMove<UTestLayeredMoveLogic>();
		CHECK(ActiveMove != nullptr);
		if (ActiveMove)
		{
			CHECK(ActiveMove->GetLogicObject() == SecondLogic);
		}
	}

	Liaison->Uninitialize();
	Liaison->MarkAsGarbage();
	TestObj->MarkAsGarbage();
}
