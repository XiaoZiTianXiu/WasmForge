// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Logging/LogScopedVerbosityOverride.h"
#include "MoveLibrary/MoverGameplayTagUtils.h"
#include "MoverDataModelTypes.h"
#include "MoverLog.h"
#include "MoverSimulation.h"
#include "MoverSimulationExtensionLibrary.h"
#include "MoverSimulationTypes.h"
#include "MoverTestBackendLiaison.h"
#include "MoverTestBlueprintModifiers.h"
#include "MoverTestInstancedModifiers.h"
#include "MoverTestObject.h"
#include "MoverTestObjectSimulation.h"
#include "MoverTestTypes.h"
#include "MoverTypes.h"
#include "UObject/Script.h"
#include "UObject/UObjectGlobals.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::Mover::Test
{
	/** A test object in UMoveForwardMode, standing still, with the Blueprint-style test logics registered on its simulation. */
	struct FBlueprintModifierTestFixture
	{
		FBlueprintModifierTestFixture()
		{
			TestObject = NewObject<UMoverTestObject>();
			TestObject->AddToRoot();

			Liaison = NewObject<UMoverTestBackendLiaison>();
			Liaison->AddToRoot();
			Liaison->Initialize(TestObject);

			Logic = NewObject<UTestBlueprintModifierLogic>(GetTransientPackage());
			EmptyLogic = NewObject<UTestEmptyBlueprintModifierLogic>(GetTransientPackage());
			VelocityChildLogic = NewObject<UTestBlueprintVelocityChildModifierLogic>(GetTransientPackage());

			Simulation = TestObject->GetSimulation();
			if (Simulation)
			{
				Simulation->RegisterModifierLogicObject(Logic);
				Simulation->RegisterModifierLogicObject(EmptyLogic);
				Simulation->RegisterModifierLogicObject(VelocityChildLogic);
			}
		}

		~FBlueprintModifierTestFixture()
		{
			Liaison->Uninitialize();
			Liaison->RemoveFromRoot();
			Liaison->MarkAsGarbage();
			TestObject->RemoveFromRoot();
			TestObject->MarkAsGarbage();
		}

		FMoverInstanceHandle QueueVelocity(const FVector& Velocity, double DurationMs) const
		{
			TSharedPtr<FTestVelocityModifierData> Data = MakeShared<FTestVelocityModifierData>();
			Data->Velocity = Velocity;
			Data->DurationMs = DurationMs;
			return TestObject->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(UTestBlueprintModifierLogic::StaticClass(), Data));
		}

		FMoverInstanceHandle QueueVelocityChild(const FVector& Velocity, double DurationMs) const
		{
			TSharedPtr<FTestVelocityModifierData> Data = MakeShared<FTestVelocityModifierData>();
			Data->Velocity = Velocity;
			Data->DurationMs = DurationMs;
			return TestObject->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(UTestBlueprintVelocityChildModifierLogic::StaticClass(), Data));
		}

		FVector LastVelocity() const
		{
			const FMoverDefaultSyncState* SyncState = TestObject->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
			check(SyncState);
			return SyncState->GetVelocity_WorldSpace();
		}

		const FMovementModifierInstance* FindActive(const FMoverInstanceHandle& Handle) const
		{
			return TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle);
		}

		int32 CountCalls(FName Event) const
		{
			return Logic->Calls.FilterByPredicate([Event](FName Call) { return Call == Event; }).Num();
		}

		UMoverTestObject* TestObject = nullptr;
		UMoverTestBackendLiaison* Liaison = nullptr;
		UMoverSimulation* Simulation = nullptr;
		UTestBlueprintModifierLogic* Logic = nullptr;
		UTestEmptyBlueprintModifierLogic* EmptyLogic = nullptr;
		UTestBlueprintVelocityChildModifierLogic* VelocityChildLogic = nullptr;
	};
}

using UE::Mover::Test::FBlueprintModifierTestFixture;

TEST_CASE("Mover::BlueprintModifierLogic::EventsRunInOrderWithActivationData", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.LastVelocity().IsNearlyZero());

	const FMoverInstanceHandle Handle = Fixture.QueueVelocity(FVector(0.0, 50.0, 0.0), 250.0);
	REQUIRE(Handle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	const TArray<FName> FirstSubstepCalls = { TEXT("Activated"), TEXT("PreMovement"), TEXT("GenerateMove"), TEXT("PostMovement") };
	CHECK(Fixture.Logic->Calls == FirstSubstepCalls);
	CHECK(Fixture.Logic->bWrongTypeReadRejected);

	// OnActivated doubled the velocity through Set Active Modifier Data; Generate Move read it back and proposed it.
	CHECK(Fixture.LastVelocity().Equals(FVector(0.0, 100.0, 0.0)));
	const FMovementModifierInstance* Active = Fixture.FindActive(Handle);
	REQUIRE(Active != nullptr);
	const FTestVelocityModifierData* ActiveData = static_cast<const FTestVelocityModifierData*>(Active->GetData());
	CHECK(ActiveData->Velocity.Equals(FVector(0.0, 100.0, 0.0)));

	// The state accessors return the substep's starting state before movement, and the moved state after it.
	CHECK(Fixture.Logic->bStartingStateAvailableInPreMovement);
	CHECK(Fixture.Logic->LastPostMovementVelocity.Equals(FVector(0.0, 100.0, 0.0)));

	// The write's -1 start time was discarded.
	CHECK(Fixture.Logic->LastActivationStartSimTimeMs >= 0.0);
	CHECK(ActiveData->StartSimTimeMs == Fixture.Logic->LastActivationStartSimTimeMs);

	// The default Is Finished ends the activation by its duration.
	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.FindActive(Handle) != nullptr);
	CHECK(Fixture.CountCalls(TEXT("Deactivated")) == 0);

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.FindActive(Handle) == nullptr);
	CHECK(Fixture.CountCalls(TEXT("Activated")) == 1);
	CHECK(Fixture.CountCalls(TEXT("Deactivated")) == 1);
	CHECK(Fixture.LastVelocity().IsNearlyZero());
}

TEST_CASE("Mover::BlueprintModifierLogic::IsFinishedOverrideEndsActivation", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);

	// No duration, so only the override can end it.
	Fixture.Logic->FinishAfterPreMovements = 2;
	const FMoverInstanceHandle Handle = Fixture.QueueVelocity(FVector(0.0, 50.0, 0.0), -1.0);
	REQUIRE(Handle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.FindActive(Handle) != nullptr);

	for (int32 TickIndex = 0; TickIndex < 4 && Fixture.FindActive(Handle); ++TickIndex)
	{
		Fixture.Liaison->Tick(0.1f);
	}

	CHECK(Fixture.FindActive(Handle) == nullptr);
	CHECK(Fixture.Logic->PreMovementCount == 2);
	CHECK(Fixture.CountCalls(TEXT("Deactivated")) == 1);
}

TEST_CASE("Mover::BlueprintModifierLogic::TagsComeFromClassDefaults", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Logic->SetGameplayTags(FGameplayTagContainer(Mover_IsFlying));
	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(UE::Mover::HasGameplayTagInSyncState(Fixture.TestObject->LastSyncState, /*ActiveMode*/ nullptr, Mover_IsFlying, /*bExactMatch*/ true));

	const FMoverInstanceHandle Handle = Fixture.QueueVelocity(FVector::ZeroVector, -1.0);
	Fixture.Liaison->Tick(0.1f);
	CHECK(UE::Mover::HasGameplayTagInSyncState(Fixture.TestObject->LastSyncState, /*ActiveMode*/ nullptr, Mover_IsFlying, /*bExactMatch*/ true));

	Fixture.TestObject->CancelInstancedMovementModifier(Handle);
	Fixture.Liaison->Tick(0.1f);
	CHECK_FALSE(UE::Mover::HasGameplayTagInSyncState(Fixture.TestObject->LastSyncState, /*ActiveMode*/ nullptr, Mover_IsFlying, /*bExactMatch*/ true));
}

TEST_CASE("Mover::BlueprintModifierLogic::NeverRunsOffTheGameThread", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	UMoverTestObjectSimulation* TestSimulation = Cast<UMoverTestObjectSimulation>(Fixture.Simulation);
	REQUIRE(TestSimulation != nullptr);
	CHECK_FALSE(Fixture.Logic->SupportsAsync());

	// Stands in for a simulation that ticks off the game thread, such as ChaosMover's.
	TestSimulation->bRequireAsyncModifierLogic = true;
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Fatal);
	CHECK_FALSE(Fixture.QueueVelocity(FVector(0.0, 50.0, 0.0), -1.0).IsValid());
}

TEST_CASE("Mover::BlueprintModifierLogic::UnimplementedEventsProposeNothing", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);

	TSharedPtr<FMovementModifierInstancedData> Data = MakeShared<FMovementModifierInstancedData>();
	Data->DurationMs = 250.0;
	const FMoverInstanceHandle Handle = Fixture.TestObject->QueueInstancedMovementModifier(
		FQueueInstancedMovementModifierParams(UTestEmptyBlueprintModifierLogic::StaticClass(), Data));
	REQUIRE(Handle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.FindActive(Handle) != nullptr);
	CHECK(Fixture.LastVelocity().IsNearlyZero());

	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.FindActive(Handle) == nullptr);
}

TEST_CASE("Mover::BlueprintModifierLogic::DataAccessOutsideEventsFails", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);

	FTestVelocityModifierData Data;
	CHECK_FALSE(Fixture.Logic->ReadActiveModifierData(FTestVelocityModifierData::StaticStruct(), &Data));
	CHECK_FALSE(Fixture.Logic->WriteActiveModifierData(FTestVelocityModifierData::StaticStruct(), &Data));


	// Through the nodes. Only Blueprint bytecode can feed a struct to the wildcard pin; this passes the placeholder int32 the reflected
	// signature declares, outside any event, which each node must reject with a script error.
	for (const TCHAR* FunctionName : { TEXT("K2_GetActiveModifierData"), TEXT("K2_SetActiveModifierData") })
	{
		INFO(TCHAR_TO_UTF8(FunctionName));
		UFunction* Function = Fixture.Logic->FindFunctionChecked(FunctionName);
		TArray<uint8> Params;
		Params.SetNumZeroed(Function->ParmsSize);
		Function->InitializeStruct(Params.GetData());
		{
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogScript, ELogVerbosity::Fatal);
			FScopedScriptExceptionCounter ScriptExceptions;
			Fixture.Logic->ProcessEvent(Function, Params.GetData());
			CHECK(ScriptExceptions.Count == 1);
		}

		const FBoolProperty* ReturnProperty = CastField<FBoolProperty>(Function->GetReturnProperty());
		REQUIRE(ReturnProperty != nullptr);
		CHECK_FALSE(ReturnProperty->GetPropertyValue_InContainer(Params.GetData()));
		Function->DestroyStruct(Params.GetData());
	}
}

TEST_CASE("Mover::BlueprintModifierLogic::StepHandleNodesRejectNativeCalls", "[Mover][InstancedMovementModifier][Blueprint]")
{
	// Only Blueprint bytecode can feed a struct to the wildcard pin. A native call passes the placeholder int32 the reflected signature
	// declares, which each node must reject with a script error.
	UMoverSimulationExtensionLibrary* Library = GetMutableDefault<UMoverSimulationExtensionLibrary>();
	const TCHAR* FunctionNames[] = {
		TEXT("K2_GetInputCmdData"), TEXT("K2_GetSyncStateData"), TEXT("K2_SetSyncStateData"), TEXT("K2_GetAuxStateData"),
		TEXT("K2_SetAuxStateData"), TEXT("K2_GetAdditionalOutputData"), TEXT("K2_SetAdditionalOutputData"), TEXT("K2_GetExtensionData") };

	for (const TCHAR* FunctionName : FunctionNames)
	{
		INFO(TCHAR_TO_UTF8(FunctionName));
		UFunction* Function = Library->FindFunctionChecked(FunctionName);
		TArray<uint8> Params;
		Params.SetNumZeroed(Function->ParmsSize);
		Function->InitializeStruct(Params.GetData());
		{
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogScript, ELogVerbosity::Fatal);
			FScopedScriptExceptionCounter ScriptExceptions;
			Library->ProcessEvent(Function, Params.GetData());
			CHECK(ScriptExceptions.Count == 1);
		}

		// Get nodes report through DidSucceed, Set nodes through their return value.
		const FBoolProperty* ResultProperty = CastField<FBoolProperty>(Function->GetReturnProperty());
		if (!ResultProperty)
		{
			ResultProperty = CastField<FBoolProperty>(Function->FindPropertyByName(TEXT("DidSucceed")));
		}
		REQUIRE(ResultProperty != nullptr);
		CHECK_FALSE(ResultProperty->GetPropertyValue_InContainer(Params.GetData()));
		Function->DestroyStruct(Params.GetData());
	}
}

TEST_CASE("Mover::BlueprintModifierLogic::StepHandleReadsInputAndState", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);

	Fixture.TestObject->WantsToTurnPct = 0.25f;
	const FMoverInstanceHandle Handle = Fixture.QueueVelocity(FVector(0.0, 50.0, 0.0), 250.0);
	REQUIRE(Handle.IsValid());
	Fixture.Liaison->Tick(0.1f);

	// Every event the handle is passed to reads the substep's input command.
	REQUIRE(Fixture.Logic->PreMovementInputTurnPct.IsSet());
	REQUIRE(Fixture.Logic->GenerateMoveInputTurnPct.IsSet());
	REQUIRE(Fixture.Logic->PostMovementInputTurnPct.IsSet());
	CHECK(Fixture.Logic->PreMovementInputTurnPct.GetValue() == 0.25f);
	CHECK(Fixture.Logic->GenerateMoveInputTurnPct.GetValue() == 0.25f);
	CHECK(Fixture.Logic->PostMovementInputTurnPct.GetValue() == 0.25f);

	// The sync state before movement, and the state movement produced after it.
	CHECK(Fixture.Logic->bStartingStateAvailableInPreMovement);
	CHECK(Fixture.Logic->LastPostMovementVelocity.Equals(FVector(0.0, 100.0, 0.0)));

	// Modifier events have no extension data.
	CHECK(Fixture.Logic->bExtensionDataRejected);

	// A handle only resolves during the event it was passed to, including the last event of the tick.
	CHECK(Fixture.Logic->LastPreMovementHandle.IsSet());
	CHECK(Fixture.Logic->LastPostMovementHandle.IsSet());
	CHECK_FALSE(UMoverSimulationExtensionLibrary::IsStepHandleValid(Fixture.Logic->LastPreMovementHandle));
	CHECK_FALSE(UMoverSimulationExtensionLibrary::IsStepHandleValid(Fixture.Logic->LastPostMovementHandle));
	FTestMoveInputs MoveInputs;
	CHECK_FALSE(UMoverSimulationExtensionLibrary::CopyDataFromStep(Fixture.Logic->LastPreMovementHandle, EMoverSimulationStepData::InputCmd, FTestMoveInputs::StaticStruct(), &MoveInputs));
}

TEST_CASE("Mover::BlueprintModifierLogic::OnlyPostMovementCanWriteState", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);

	const FVector WrittenVelocity(0.0, 0.0, 77.0);
	Fixture.Logic->PostMovementVelocityToWrite = WrittenVelocity;
	const FMoverInstanceHandle Handle = Fixture.QueueVelocity(FVector(0.0, 50.0, 0.0), 250.0);
	REQUIRE(Handle.IsValid());
	Fixture.Liaison->Tick(0.1f);

	// The events before movement can't change the state, like their native callbacks.
	CHECK(Fixture.Logic->bPreMovementWriteRejected);
	CHECK(Fixture.Logic->bGenerateMoveWriteRejected);

	// On Post Movement's write lands in the state the substep produces, and leaves the modifier group alone.
	CHECK(Fixture.Logic->bPostMovementWriteSucceeded);
	CHECK(Fixture.LastVelocity().Equals(WrittenVelocity));
	CHECK(Fixture.FindActive(Handle) != nullptr);
}

TEST_CASE("Mover::BlueprintModifierLogic::ConstEventsCanReadAndWriteData", "[Mover][InstancedMovementModifier][Blueprint]")
{
	// The Blueprint compiler rejects a non-const call on self inside a const function graph. ProcessEvent skips that check, so this
	// asserts the flags it reads: Generate Move and Is Finished are const, and both Get and Set Active Modifier Data must be callable
	// from them.
	const UClass* LogicClass = UMovementModifierLogic::StaticClass();
	const UFunction* GenerateMove = LogicClass->FindFunctionByName(TEXT("K2_GenerateMove"));
	const UFunction* IsFinished = LogicClass->FindFunctionByName(TEXT("K2_IsFinished"));
	const UFunction* GetData = LogicClass->FindFunctionByName(TEXT("K2_GetActiveModifierData"));
	const UFunction* SetData = LogicClass->FindFunctionByName(TEXT("K2_SetActiveModifierData"));
	REQUIRE(GenerateMove != nullptr);
	REQUIRE(IsFinished != nullptr);
	REQUIRE(GetData != nullptr);
	REQUIRE(SetData != nullptr);

	CHECK(GenerateMove->HasAnyFunctionFlags(FUNC_Const));
	CHECK(IsFinished->HasAnyFunctionFlags(FUNC_Const));
	CHECK(GetData->HasAnyFunctionFlags(FUNC_Const));
	CHECK(SetData->HasAnyFunctionFlags(FUNC_Const));

	// Const callables default to pure; the setter must stay an exec node so it runs exactly where it's wired.
	CHECK_FALSE(SetData->HasAnyFunctionFlags(FUNC_BlueprintPure));
}

TEST_CASE("Mover::BlueprintModifierLogic::GenerateMoveWriteIsKept", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);

	Fixture.Logic->PriorityToWriteInGenerateMove = 9;
	const FMoverInstanceHandle Handle = Fixture.QueueVelocity(FVector(0.0, 50.0, 0.0), 250.0);
	REQUIRE(Handle.IsValid());

	// Generate Move works on the activation in the output state, so its write is in the state the substep produces.
	Fixture.Liaison->Tick(0.1f);
	const FMovementModifierInstance* Active = Fixture.FindActive(Handle);
	REQUIRE(Active != nullptr);
	CHECK(static_cast<const FTestVelocityModifierData*>(Active->GetData())->Priority == 9);
}

TEST_CASE("Mover::BlueprintModifierLogic::NativeChildCallsParent", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);

	const FMoverInstanceHandle Handle = Fixture.QueueVelocityChild(FVector(100.0, 0.0, 0.0), 250.0);
	REQUIRE(Handle.IsValid());

	Fixture.Liaison->Tick(0.1f);
	const TArray<FName> FirstSubstepCalls = { TEXT("Activated"), TEXT("GenerateMove") };
	CHECK(Fixture.VelocityChildLogic->Calls == FirstSubstepCalls);

	// On Activated's parent call ran the native OnActivated.
	const FMovementModifierInstance* Active = Fixture.FindActive(Handle);
	REQUIRE(Active != nullptr);
	CHECK(static_cast<const FTestVelocityModifierData*>(Active->GetData())->NativeActivationCount == 1);

	// Generate Move's parent call proposed the native velocity, which the override then tripled.
	CHECK(Fixture.LastVelocity().Equals(FVector(300.0, 0.0, 0.0)));

	// Is Finished isn't overridden, so the native duration check still ends the activation.
	Fixture.Liaison->Tick(0.1f);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.FindActive(Handle) != nullptr);
	Fixture.Liaison->Tick(0.1f);
	CHECK(Fixture.FindActive(Handle) == nullptr);
	CHECK(Fixture.LastVelocity().IsNearlyZero());
}

TEST_CASE("Mover::BlueprintModifierLogic::NativeChildCanSkipParent", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.VelocityChildLogic->bCallParentOnActivated = false;
	Fixture.Liaison->Tick(0.1f);

	const FMoverInstanceHandle Handle = Fixture.QueueVelocityChild(FVector(100.0, 0.0, 0.0), -1.0);
	Fixture.Liaison->Tick(0.1f);

	// The override replaced the native OnActivated, so it never ran.
	const FMovementModifierInstance* Active = Fixture.FindActive(Handle);
	REQUIRE(Active != nullptr);
	CHECK(static_cast<const FTestVelocityModifierData*>(Active->GetData())->NativeActivationCount == 0);
	CHECK(Fixture.VelocityChildLogic->Calls.Contains(TEXT("Activated")));
}

TEST_CASE("Mover::BlueprintModifierLogic::ScriptEventsKeepNativeLogicOnGameThread", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	UMoverTestObjectSimulation* TestSimulation = Cast<UMoverTestObjectSimulation>(Fixture.Simulation);
	REQUIRE(TestSimulation != nullptr);

	// The native class runs anywhere; a subclass with script events keeps its native SupportsAsync but is held to the game thread.
	const UTestVelocityModifier* NativeLogic = NewObject<UTestVelocityModifier>(GetTransientPackage());
	CHECK(NativeLogic->CanRunAsync());
	CHECK(Fixture.VelocityChildLogic->SupportsAsync());
	CHECK_FALSE(Fixture.VelocityChildLogic->CanRunAsync());

	TestSimulation->bRequireAsyncModifierLogic = true;
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogMover, ELogVerbosity::Fatal);
	CHECK_FALSE(Fixture.QueueVelocityChild(FVector(100.0, 0.0, 0.0), -1.0).IsValid());
}

TEST_CASE("Mover::BlueprintModifierLogic::OnDeactivatedReceivesTheReason", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);

	// Finished: the default Is Finished ends it by its duration.
	REQUIRE(Fixture.QueueVelocity(FVector::ZeroVector, 100.0).IsValid());
	for (int32 TickIndex = 0; TickIndex < 4; ++TickIndex)
	{
		Fixture.Liaison->Tick(0.1f);
	}
	REQUIRE(Fixture.Logic->DeactivationReasons.Num() == 1);
	CHECK(Fixture.Logic->DeactivationReasons[0] == EMovementModifierDeactivationReason::Finished);

	// Cancelled: by handle, during a simulation tick.
	const FMoverInstanceHandle CancelledHandle = Fixture.QueueVelocity(FVector::ZeroVector, -1.0);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.FindActive(CancelledHandle) != nullptr);
	Fixture.TestObject->CancelInstancedMovementModifier(CancelledHandle);
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.Logic->DeactivationReasons.Num() == 2);
	CHECK(Fixture.Logic->DeactivationReasons[1] == EMovementModifierDeactivationReason::Cancelled);

	// State Applied: as when a rollback restores authority state without the activation.
	REQUIRE(Fixture.QueueVelocity(FVector::ZeroVector, -1.0).IsValid());
	Fixture.Liaison->Tick(0.1f);
	const FMovementModifierInstanceGroup Previous = Fixture.TestObject->LastSyncState.InstancedMovementModifiers;
	REQUIRE(Previous.GetActiveModifiers().Num() == 1);

	FMoverSimContext SimContext;
	SimContext.Simulation = Fixture.Simulation;
	FMoverTimeStep TimeStep;
	TimeStep.ServerFrame = 1;
	TimeStep.BaseSimTimeMs = 100.0;
	FMovementModifierInstanceGroup::ApplyActivationChanges(Previous, FMovementModifierInstanceGroup(), Fixture.Simulation->CopyRegisteredModifierLogicObjects(),
		SimContext, TimeStep, Fixture.TestObject->LastSyncState, Fixture.TestObject->LastAuxState);
	REQUIRE(Fixture.Logic->DeactivationReasons.Num() == 3);
	CHECK(Fixture.Logic->DeactivationReasons[2] == EMovementModifierDeactivationReason::StateApplied);
}

TEST_CASE("Mover::BlueprintModifierLogic::OnDeactivatedParentUsesTheDispatchReason", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);

	const FMoverInstanceHandle Handle = Fixture.QueueVelocityChild(FVector(0.0, 50.0, 0.0), -1.0);
	REQUIRE(Handle.IsValid());
	Fixture.Liaison->Tick(0.1f);
	const FMovementModifierInstanceGroup Previous = Fixture.TestObject->LastSyncState.InstancedMovementModifiers;
	REQUIRE(Previous.GetActiveModifiers().Num() == 1);

	// The override passes Finished to its parent, but the native OnDeactivated sees State Applied.
	FMoverSimContext SimContext;
	SimContext.Simulation = Fixture.Simulation;
	FMoverTimeStep TimeStep;
	TimeStep.ServerFrame = 1;
	TimeStep.BaseSimTimeMs = 100.0;
	FMovementModifierInstanceGroup::ApplyActivationChanges(Previous, FMovementModifierInstanceGroup(), Fixture.Simulation->CopyRegisteredModifierLogicObjects(),
		SimContext, TimeStep, Fixture.TestObject->LastSyncState, Fixture.TestObject->LastAuxState);

	CHECK(Fixture.VelocityChildLogic->Calls.Contains(TEXT("Deactivated")));
	const TArray<EMovementModifierDeactivationReason> AfterStateApplied = { EMovementModifierDeactivationReason::StateApplied };
	CHECK(Fixture.VelocityChildLogic->NativeDeactivationReasons == AfterStateApplied);

	// Cancelled the same way, the native OnDeactivated sees Cancelled.
	FMovementModifierInstanceGroup Cancelling = Previous;
	FMoverTickStartData StartingState;
	StartingState.SyncState = Fixture.TestObject->LastSyncState;
	REQUIRE(Cancelling.CancelModifiers({ Handle }, SimContext, TimeStep, StartingState, Fixture.TestObject->LastSyncState, Fixture.TestObject->LastAuxState) == 1);
	const TArray<EMovementModifierDeactivationReason> AfterCancel = { EMovementModifierDeactivationReason::StateApplied, EMovementModifierDeactivationReason::Cancelled };
	CHECK(Fixture.VelocityChildLogic->NativeDeactivationReasons == AfterCancel);
}

TEST_CASE("Mover::BlueprintModifierLogic::OnActivatedReceivesTheReason", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);

	// Started: queued and started during a simulation tick.
	REQUIRE(Fixture.QueueVelocity(FVector::ZeroVector, -1.0).IsValid());
	Fixture.Liaison->Tick(0.1f);
	REQUIRE(Fixture.Logic->ActivationReasons.Num() == 1);
	CHECK(Fixture.Logic->ActivationReasons[0] == EMovementModifierActivationReason::Started);

	// State Applied: as when a rollback restores authority state holding an activation the local state didn't have.
	const FMovementModifierInstanceGroup Current = Fixture.TestObject->LastSyncState.InstancedMovementModifiers;
	REQUIRE(Current.GetActiveModifiers().Num() == 1);

	FMoverSimContext SimContext;
	SimContext.Simulation = Fixture.Simulation;
	FMoverTimeStep TimeStep;
	TimeStep.ServerFrame = 1;
	TimeStep.BaseSimTimeMs = 100.0;
	FMovementModifierInstanceGroup::ApplyActivationChanges(FMovementModifierInstanceGroup(), Current, Fixture.Simulation->CopyRegisteredModifierLogicObjects(),
		SimContext, TimeStep, Fixture.TestObject->LastSyncState, Fixture.TestObject->LastAuxState);
	REQUIRE(Fixture.Logic->ActivationReasons.Num() == 2);
	CHECK(Fixture.Logic->ActivationReasons[1] == EMovementModifierActivationReason::StateApplied);
}

TEST_CASE("Mover::BlueprintModifierLogic::OnActivatedParentUsesTheDispatchReason", "[Mover][InstancedMovementModifier][Blueprint]")
{
	FBlueprintModifierTestFixture Fixture;
	REQUIRE(Fixture.Simulation != nullptr);
	Fixture.Liaison->Tick(0.1f);

	const FMoverInstanceHandle Handle = Fixture.QueueVelocityChild(FVector(0.0, 50.0, 0.0), -1.0);
	REQUIRE(Handle.IsValid());
	Fixture.Liaison->Tick(0.1f);
	const TArray<EMovementModifierActivationReason> AfterStart = { EMovementModifierActivationReason::Started };
	CHECK(Fixture.VelocityChildLogic->NativeActivationReasons == AfterStart);

	// The override passes Started to its parent, but the native OnActivated sees State Applied.
	const FMovementModifierInstanceGroup Current = Fixture.TestObject->LastSyncState.InstancedMovementModifiers;
	REQUIRE(Current.GetActiveModifiers().Num() == 1);

	FMoverSimContext SimContext;
	SimContext.Simulation = Fixture.Simulation;
	FMoverTimeStep TimeStep;
	TimeStep.ServerFrame = 1;
	TimeStep.BaseSimTimeMs = 100.0;
	FMovementModifierInstanceGroup::ApplyActivationChanges(FMovementModifierInstanceGroup(), Current, Fixture.Simulation->CopyRegisteredModifierLogicObjects(),
		SimContext, TimeStep, Fixture.TestObject->LastSyncState, Fixture.TestObject->LastAuxState);

	const TArray<EMovementModifierActivationReason> AfterStateApplied = { EMovementModifierActivationReason::Started, EMovementModifierActivationReason::StateApplied };
	CHECK(Fixture.VelocityChildLogic->NativeActivationReasons == AfterStateApplied);
}

TEST_CASE("Mover::BlueprintModifierLogic::StartTimeIsReadOnlyInBlueprint", "[Mover][InstancedMovementModifier][Blueprint]")
{
	// Blueprint logic needs the start time to derive elapsed time, but only the simulation sets it.
	const FProperty* StartTime = FMovementModifierInstancedData::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FMovementModifierInstancedData, StartSimTimeMs));
	REQUIRE(StartTime != nullptr);
	CHECK(StartTime->HasAllPropertyFlags(CPF_BlueprintVisible | CPF_BlueprintReadOnly));
}
