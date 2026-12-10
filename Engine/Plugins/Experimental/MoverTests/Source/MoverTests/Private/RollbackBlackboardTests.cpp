// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "MoveLibrary/RollbackBlackboardWrappers.h"
#include "MoverTypes.h"
#include "MoverSimulationTypes.h"
#include "Misc/LowLevelTestAdapter.h"
#include "Misc/AutomationTest.h"
#include "EngineRuntimeTests.h"

static int FixedMsPerFrame = 10;
static void AdvanceTimeStepFrame(FMoverTimeStep& TimeStepToModify)
{
	++TimeStepToModify.ServerFrame;
	TimeStepToModify.BaseSimTimeMs += FixedMsPerFrame;
	TimeStepToModify.StepMs = FixedMsPerFrame;
}

// Simple test cases
TEST_CASE_NAMED(FRollbackBlackboardTest, "Mover::RollbackBlackboard::TestOperations", "[Mover][Blackboard]")
{
	TObjectPtr<URollbackBlackboard> RBBB = NewObject<URollbackBlackboard>(GetTransientPackage(), TEXT("TestRollbackBlackboard"), RF_Transient);

	REQUIRE(RBBB != nullptr);

	FRollbackBlackboardSimWrapper RBBBSimAccessor(*RBBB, /*bPredictiveMode*/ false);
	FRollbackBlackboardExternalWrapper RBBBExternalAccessor(*RBBB);

	FMoverTimeStep CurrentSimTime;
	CurrentSimTime.ServerFrame = 22;
	CurrentSimTime.BaseSimTimeMs = 300;
	CurrentSimTime.StepMs = 10;

	{
		URollbackBlackboard::EntrySettings ModeChangeRecordSettings;
		ModeChangeRecordSettings.SizingPolicy = EBlackboardSizingPolicy::FixedDeclaredSize;
		ModeChangeRecordSettings.FixedSize = 4;
		ModeChangeRecordSettings.PersistencePolicy = EBlackboardPersistencePolicy::Forever;
		ModeChangeRecordSettings.RollbackPolicy = EBlackboardRollbackPolicy::InvalidatedOnRollback;

		CHECK(RBBBSimAccessor.CreateEntry<FMovementModeChangeRecord>(CommonBlackboard::LastModeChangeRecord, ModeChangeRecordSettings));
		CHECK(RBBBSimAccessor.CreateEntry<FMovementModeChangeRecord>(CommonBlackboard::LastModeChangeRecord, ModeChangeRecordSettings));

		URollbackBlackboard::EntrySettings ConflictingSettings = ModeChangeRecordSettings;
		ConflictingSettings.FixedSize = ModeChangeRecordSettings.FixedSize + 1;
		CHECK_FALSE(RBBBSimAccessor.CreateEntry<FMovementModeChangeRecord>(CommonBlackboard::LastModeChangeRecord, ConflictingSettings));

		CHECK(ModeChangeRecordSettings.Matches(ModeChangeRecordSettings));
		CHECK_FALSE(ModeChangeRecordSettings.Matches(ConflictingSettings));

		// Re-registering an existing name under a different type must be rejected, even when the policies match
		CHECK_FALSE(RBBBSimAccessor.CreateEntry<int32>(CommonBlackboard::LastModeChangeRecord, ModeChangeRecordSettings));
	}

	{
		URollbackBlackboard::EntrySettings Integer32TestSettings;
		Integer32TestSettings.SizingPolicy = EBlackboardSizingPolicy::FixedDeclaredSize;
		Integer32TestSettings.FixedSize = 6;
		Integer32TestSettings.PersistencePolicy = EBlackboardPersistencePolicy::Forever;
		Integer32TestSettings.RollbackPolicy = EBlackboardRollbackPolicy::InvalidatedOnRollback;

		bool bWasGetSuccessful, bWasSetSuccessful;

		// Test that a value can be created, set, and get inside a simulation
		int32 Int32Val = -1;
		static const FName Integer32TestEntryName = TEXT("Integer32TestEntry");

		// Test: premature read before the element has been created
		bWasGetSuccessful = RBBBExternalAccessor.TryGet(Integer32TestEntryName, Int32Val);

		CHECK_EQUALS(TEXT("Verify premature external retrieval of value, before creation, should fail"), bWasGetSuccessful, false);


		RBBBSimAccessor.CreateEntry<int32>(Integer32TestEntryName, Integer32TestSettings);
		static const FName UnsignedInteger32TestEntryName = TEXT("UnsignedInteger32TestEntry");
		static const FName FloatTestEntryName = TEXT("FloatTestEntry");
		static const FName DoubleTestEntryName = TEXT("DoubleTestEntry");
		CHECK(RBBBSimAccessor.CreateEntry<uint32>(UnsignedInteger32TestEntryName, Integer32TestSettings));
		CHECK(RBBBSimAccessor.CreateEntry<float>(FloatTestEntryName, Integer32TestSettings));
		CHECK(RBBBSimAccessor.CreateEntry<double>(DoubleTestEntryName, Integer32TestSettings));

		{
			RBBB->BeginSimulationFrame(CurrentSimTime);
		

			bWasSetSuccessful = RBBBSimAccessor.TrySet(Integer32TestEntryName, 32);
			CHECK(RBBBSimAccessor.TrySet(UnsignedInteger32TestEntryName, uint32(64)));
			CHECK(RBBBSimAccessor.TrySet(FloatTestEntryName, 1.0f));
			CHECK(RBBBSimAccessor.TrySet(DoubleTestEntryName, 2.0));
			bWasGetSuccessful = RBBBSimAccessor.TryGet(Integer32TestEntryName, Int32Val);

			CHECK_EQUALS(TEXT("Verify in-simulation setting of a value indicates success"), bWasSetSuccessful, true);
			CHECK_EQUALS(TEXT("Verify in-simulation getting of a value indicates success"), bWasGetSuccessful, true);
			CHECK_EQUALS(TEXT("Verify in-simulation getting of a value matches"), Int32Val, 32);

			// Test that the value CANNOT yet be retrieved from an external accessor
			bWasGetSuccessful = RBBBExternalAccessor.TryGet(Integer32TestEntryName, Int32Val);
			CHECK_EQUALS(TEXT("Verify premature external retrieval of value, before end of first sim frame, should fail"), bWasGetSuccessful, false);

			RBBB->EndSimulationFrame();
		}

		// Test that a value can now be retrieved externally
		bWasGetSuccessful = RBBBExternalAccessor.TryGet(Integer32TestEntryName, Int32Val);

		CHECK_EQUALS(TEXT("Verify external getting operation success"), bWasGetSuccessful, true);
		CHECK_EQUALS(TEXT("Verify external getting value matches"), Int32Val, 32);

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
		// Every wrong-type query below logs an error from FindTypedEntry, and the automation framework fails any
		// test that emits an unregistered error. Declaring them up front keeps the negative paths exercised while
		// still failing if the expected count changes. Update the count alongside the queries.
		FAutomationTestFramework::Get().GetCurrentTest()->AddExpectedErrorPlain(
			TEXT("Cannot find blackboard entry named"), EAutomationExpectedErrorFlags::Contains, /*Occurrences=*/10);

		// Type checks must reject layout-compatible but distinct C++ types in both directions, as well as same-size incompatible types
		uint32 UnsignedInteger32Value = 0;
		float FloatValue = 0.0f;
		double DoubleValue = 0.0;

		CHECK_FALSE(RBBBExternalAccessor.TryGet(Integer32TestEntryName, UnsignedInteger32Value));
		CHECK(RBBBExternalAccessor.TryGetRef<uint32>(Integer32TestEntryName) == nullptr);
		CHECK_FALSE(RBBBExternalAccessor.TryGet(UnsignedInteger32TestEntryName, Int32Val));
		CHECK(RBBBExternalAccessor.TryGetRef<int32>(UnsignedInteger32TestEntryName) == nullptr);

		CHECK_FALSE(RBBBExternalAccessor.TryGet(FloatTestEntryName, DoubleValue));
		CHECK(RBBBExternalAccessor.TryGetRef<double>(FloatTestEntryName) == nullptr);
		CHECK_FALSE(RBBBExternalAccessor.TryGet(DoubleTestEntryName, FloatValue));
		CHECK(RBBBExternalAccessor.TryGetRef<float>(DoubleTestEntryName) == nullptr);

		CHECK(RBBBExternalAccessor.TryGet(Integer32TestEntryName, Int32Val));
		CHECK_EQUALS(TEXT("Verify correct int32 retrieval remains valid"), Int32Val, 32);
		CHECK(RBBBExternalAccessor.TryGet(UnsignedInteger32TestEntryName, UnsignedInteger32Value));
		CHECK_EQUALS(TEXT("Verify correct uint32 retrieval remains valid"), UnsignedInteger32Value, uint32(64));
		CHECK(RBBBExternalAccessor.TryGet(FloatTestEntryName, FloatValue));
		CHECK_EQUALS(TEXT("Verify correct float retrieval remains valid"), FloatValue, 1.0f);
		CHECK(RBBBExternalAccessor.TryGet(DoubleTestEntryName, DoubleValue));
		CHECK_EQUALS(TEXT("Verify correct double retrieval remains valid"), DoubleValue, 2.0);

		// These run against an entry that is known-readable, so a failed retrieval can only be caused by the type
		// mismatch. Querying an entry that has no readable value yet would fail regardless and prove nothing.
		float WrongTypeValue = 0.0f;
		CHECK_FALSE(RBBBExternalAccessor.TryGet(Integer32TestEntryName, WrongTypeValue));
		CHECK(RBBBExternalAccessor.TryGetRef<float>(Integer32TestEntryName) == nullptr);

		// The rejected queries must leave the stored value intact.
		Int32Val = -1;
		CHECK(RBBBExternalAccessor.TryGet(Integer32TestEntryName, Int32Val));
		CHECK_EQUALS(TEXT("Verify correct-type retrieval remains valid after wrong-type queries"), Int32Val, 32);
#endif

		{
			AdvanceTimeStepFrame(CurrentSimTime);
			RBBB->BeginSimulationFrame(CurrentSimTime);

			// Test that the value can be retrieved externally while a sim is ongoing, but that the prior value is returned
			bWasSetSuccessful = RBBBSimAccessor.TrySet(Integer32TestEntryName, 64);

			bWasGetSuccessful = RBBBExternalAccessor.TryGet(Integer32TestEntryName, Int32Val);

			CHECK_EQUALS(TEXT("Verify external getting value remains the same from the prior frame until the sim frame ends"), Int32Val, 32);


			RBBB->EndSimulationFrame();

			bWasGetSuccessful = RBBBExternalAccessor.TryGet(Integer32TestEntryName, Int32Val);

			CHECK_EQUALS(TEXT("Verify external getting value reads the most recent value after the sim frame ends"), Int32Val, 64);

		}


		// Test predictive use
		AdvanceTimeStepFrame(CurrentSimTime);

		FRollbackBlackboardSimWrapper RBBBPredictiveAccessor(*RBBB, /*bPredictiveMode*/ true);

		const int32 NumFramesToPredict = 10;

		FMoverTimeStep PredictionTime = CurrentSimTime;

		int32 ExternalReadValue = -1;
		int32 EarlyPredictReadValue = -2;
		int32 LatePredictReadValue = -3;
		int32 FinalPredictReadValue = -4;


		const int32 LastNonPredictedValue = 222;
		RBBBExternalAccessor.TrySet(Integer32TestEntryName, LastNonPredictedValue);

		int32 LastWrittenPredictValue = LastNonPredictedValue;

		RBBB->BeginPrediction();

		for (int32 i=0; i < NumFramesToPredict; ++i)
		{
			AdvanceTimeStepFrame(PredictionTime);

			bool bDidRead(false), bDidWrite(false);

			// Check that EXTERNAL reader is never polluted by predicted writes
			bDidRead = RBBBExternalAccessor.TryGet(Integer32TestEntryName, ExternalReadValue);
			CHECK(bDidRead);
			CHECK_EQUALS(TEXT("Verify external getting value reads the most recent true value (not predicted, early)"), ExternalReadValue, LastNonPredictedValue);

			RBBB->BeginPredictionFrame(PredictionTime);
			{
				bDidRead = RBBBPredictiveAccessor.TryGet(Integer32TestEntryName, EarlyPredictReadValue);
				CHECK(bDidRead);
				CHECK_EQUALS(TEXT("Verify early predicted read the most recent true value (predicted, early-prediction)"), EarlyPredictReadValue, LastWrittenPredictValue);

				// Advance predicted value and write it
				LastWrittenPredictValue = LastWrittenPredictValue + (i*10);
				bDidWrite = RBBBPredictiveAccessor.TrySet(Integer32TestEntryName, LastWrittenPredictValue);	// predictive SET
				CHECK(bDidWrite);

				// Test that the predictive read is the new value but the external accessor is unaffected
				bDidRead = RBBBPredictiveAccessor.TryGet(Integer32TestEntryName, LatePredictReadValue);
				CHECK(bDidRead);
				CHECK_EQUALS(TEXT("Verify late predicted read gets the most recent predicted value (predicted, late-prediction)"), LatePredictReadValue, LastWrittenPredictValue);

				bDidRead = RBBBExternalAccessor.TryGet(Integer32TestEntryName, ExternalReadValue);
				CHECK(bDidRead);
				CHECK_EQUALS(TEXT("Verify external getting value reads the most recent true value (not predicted, late-prediction)"), ExternalReadValue, LastNonPredictedValue);
			}

			bDidRead = RBBBPredictiveAccessor.TryGet(Integer32TestEntryName, FinalPredictReadValue);
			CHECK(bDidRead);
			CHECK_EQUALS(TEXT("Verify late predicted read gets the final predicted value (predicted, post-prediction)"), FinalPredictReadValue, LastWrittenPredictValue);

			bDidRead = RBBBExternalAccessor.TryGet(Integer32TestEntryName, ExternalReadValue);
			CHECK(bDidRead);
			CHECK_EQUALS(TEXT("Verify external getting value reads the most recent true value (not predicted, post-predicted frame)"), ExternalReadValue, LastNonPredictedValue);

		}

		RBBB->EndPrediction();
	}
}
