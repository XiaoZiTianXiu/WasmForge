// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFAcc_SuiteLifecycleOrder.h"
#include "Misc/AutomationTest.h"
#include "ModularTestRunner.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFAcc_SuiteLifecycleOrder)

TArray<FString>& FMTFLifecycleOrderRecorder::Get()
{
	static TArray<FString> Events;
	return Events;
}

FText UMTFAcc_LifecycleOrderFixtureSuite::GetDisplayName_Implementation() const
{
	return NSLOCTEXT("MTFAcc", "LifecycleOrderFixtureA", "LifecycleOrderFixtureA");
}

void UMTFAcc_LifecycleOrderFixtureSuite::SetupTestSuite_Implementation()
{
	// A later pass (RunCount > 1) replays the sequence; reset so per-pass assertions hold.
	if (FMTFLifecycleOrderRecorder::Get().Contains(TEXT("SuiteTeardown")))
	{
		FMTFLifecycleOrderRecorder::Get().Reset();
	}

	FMTFLifecycleOrderRecorder::Get().Add(TEXT("SuiteSetup"));
}

void UMTFAcc_LifecycleOrderFixtureSuite::TeardownTestSuite_Implementation()
{
	FMTFLifecycleOrderRecorder::Get().Add(TEXT("SuiteTeardown"));
}

void UMTFAcc_LifecycleOrderFixtureSuite::OnBeforeTest(UModularTest* Test)
{
	FMTFLifecycleOrderRecorder::Get().Add(TEXT("OnBeforeTest"));
}

void UMTFAcc_LifecycleOrderFixtureSuite::OnAfterTest(UModularTest* Test)
{
	FMTFLifecycleOrderRecorder::Get().Add(TEXT("OnAfterTest"));
}

TSubclassOf<UModularTestSuite> UMTFAcc_LifecycleOrderPlainTest::GetTestSuite_Implementation() const
{
	return UMTFAcc_LifecycleOrderFixtureSuite::StaticClass();
}

void UMTFAcc_LifecycleOrderPlainTest::RunTest_Implementation(UModularTestSuite* Suite)
{
	FMTFLifecycleOrderRecorder::Get().Add(TEXT("PlainTest"));
}

TSubclassOf<UModularTestSuite> UMTFAcc_LifecycleOrderSpec::GetTestSuite_Implementation() const
{
	return UMTFAcc_LifecycleOrderFixtureSuite::StaticClass();
}

void UMTFAcc_LifecycleOrderSpec::Define()
{
	Describe(TEXT("SpecBody"), [this]()
	{
		It(TEXT("records a spec event"), [this]()
		{
			FMTFLifecycleOrderRecorder::Get().Add(TEXT("SpecIt"));
		});
	});
}

FText UMTFAcc_LifecycleCollisionSuite::GetDisplayName_Implementation() const
{
	return NSLOCTEXT("MTFAcc", "LifecycleOrderCollision", "LifecycleOrderCollision");
}

FText UMTFAcc_LifecycleCollisionNamedSetupTest::GetDisplayName_Implementation() const
{
	return NSLOCTEXT("MTFAcc", "SuiteSetup", "SuiteSetup");
}

TSubclassOf<UModularTestSuite> UMTFAcc_LifecycleCollisionNamedSetupTest::GetTestSuite_Implementation() const
{
	return UMTFAcc_LifecycleCollisionSuite::StaticClass();
}

void UMTFAcc_LifecycleCollisionNamedSetupTest::RunTest_Implementation(UModularTestSuite* Suite)
{
}

FText UMTFAcc_LifecycleOrderVerifySuite::GetDisplayName_Implementation() const
{
	return NSLOCTEXT("MTFAcc", "LifecycleOrderFixtureZVerify", "LifecycleOrderFixtureZVerify");
}

void UMTFAcc_LifecycleOrderVerifySuite::SetupTestSuite_Implementation()
{
	FMTFLifecycleOrderRecorder::Get().Add(TEXT("VerifySuiteSetup"));
}

TSubclassOf<UModularTestSuite> UMTFAcc_LifecycleOrderVerifySpec::GetTestSuite_Implementation() const
{
	return UMTFAcc_LifecycleOrderVerifySuite::StaticClass();
}

// A name filter may exclude a fixture bucket this asserts on, so each It verifies its fixture registered this run first.
static bool IsLifecycleFixtureRegistered(const FString& PathMarker)
{
	TArray<FAutomationTestInfo> AllTests;
	FAutomationTestFramework::Get().GetValidTestNames(AllTests);

	for (const FAutomationTestInfo& Info : AllTests)
	{
		if (Info.GetFullTestPath().Contains(PathMarker))
		{
			return true;
		}
	}

	return false;
}

void UMTFAcc_LifecycleOrderVerifySpec::Define()
{
	Describe(TEXT("Suite lifecycle as tests"), [this]()
	{
		// The editor's P4 change-watcher can fire during test discovery; the slow GetValidTestNames Its hold capture open long enough to catch it.
		BeforeEach([this]()
		{
			AddExpectedError(TEXT("P4 workspace was not found when using P4Opened"), -1);
		});

		It(TEXT("dispatched SuiteSetup before every test and SuiteTeardown after"), [this]()
		{
			if (!IsLifecycleFixtureRegistered(TEXT("LifecycleOrderFixtureA")))
			{
				AddMessage(TEXT("Fixture bucket not selected by this run's filter; nothing to verify."));
				return;
			}

			if (UE::MTF::IsEnvRecycleRequested(*GetDefault<UMTFAcc_LifecycleOrderFixtureSuite>()))
			{
				AddMessage(TEXT("Env recycle forced; shared-bucket lifecycle is not the mode under test; nothing to verify."));
				return;
			}

			const TArray<FString>& Events = FMTFLifecycleOrderRecorder::Get();

			const int32 SetupIndex = Events.IndexOfByKey(TEXT("SuiteSetup"));
			const int32 PlainIndex = Events.IndexOfByKey(TEXT("PlainTest"));
			const int32 SpecIndex = Events.IndexOfByKey(TEXT("SpecIt"));
			const int32 TeardownIndex = Events.IndexOfByKey(TEXT("SuiteTeardown"));

			TEST_ASSERT_TRUE(TEXT("SuiteSetup recorded"), SetupIndex != INDEX_NONE);
			TEST_ASSERT_TRUE(TEXT("PlainTest recorded"), PlainIndex != INDEX_NONE);
			TEST_ASSERT_TRUE(TEXT("Spec It recorded"), SpecIndex != INDEX_NONE);
			TEST_ASSERT_TRUE(TEXT("SuiteTeardown recorded"), TeardownIndex != INDEX_NONE);

			TEST_ASSERT_TRUE(TEXT("SuiteSetup ran before the plain test"), SetupIndex < PlainIndex);
			TEST_ASSERT_TRUE(TEXT("SuiteSetup ran before the spec It"), SetupIndex < SpecIndex);
			TEST_ASSERT_TRUE(TEXT("SuiteTeardown ran after the plain test"), TeardownIndex > PlainIndex);
			TEST_ASSERT_TRUE(TEXT("SuiteTeardown ran after the spec It"), TeardownIndex > SpecIndex);

			const int32 SetupCount = Events.FilterByPredicate([](const FString& Event) { return Event == TEXT("SuiteSetup"); }).Num();
			TEST_ASSERT_EQUAL_INT(TEXT("SetupTestSuite invoked exactly once"), SetupCount, 1);
		});

		It(TEXT("fired OnBeforeTest and OnAfterTest per real test only"), [this]()
		{
			if (!IsLifecycleFixtureRegistered(TEXT("LifecycleOrderFixtureA")))
			{
				AddMessage(TEXT("Fixture bucket not selected by this run's filter; nothing to verify."));
				return;
			}

			if (UE::MTF::IsEnvRecycleRequested(*GetDefault<UMTFAcc_LifecycleOrderFixtureSuite>()))
			{
				AddMessage(TEXT("Env recycle forced; shared-bucket lifecycle is not the mode under test; nothing to verify."));
				return;
			}

			const TArray<FString>& Events = FMTFLifecycleOrderRecorder::Get();

			const int32 BeforeCount = Events.FilterByPredicate([](const FString& Event) { return Event == TEXT("OnBeforeTest"); }).Num();
			const int32 AfterCount = Events.FilterByPredicate([](const FString& Event) { return Event == TEXT("OnAfterTest"); }).Num();
			const int32 RealTestCount = 2;

			TEST_ASSERT_EQUAL_INT(TEXT("OnBeforeTest count equals real test count"), BeforeCount, RealTestCount);
			TEST_ASSERT_EQUAL_INT(TEXT("OnAfterTest count equals real test count"), AfterCount, RealTestCount);
		});

		It(TEXT("registered lifecycle paths with banded priorities"), [this]()
		{
			if (!IsLifecycleFixtureRegistered(TEXT("LifecycleOrderFixtureA")))
			{
				AddMessage(TEXT("Fixture bucket not selected by this run's filter; nothing to verify."));
				return;
			}

			TArray<FAutomationTestInfo> AllTests;
			FAutomationTestFramework::Get().GetValidTestNames(AllTests);

			int32 SetupPriority = MAX_int32;
			int32 TeardownPriority = MAX_int32;
			int32 PlainTestPriority = MAX_int32;
			for (const FAutomationTestInfo& Info : AllTests)
			{
				const FString& Path = Info.GetFullTestPath();
				if (!Path.Contains(TEXT("LifecycleOrderFixtureA")))
				{
					continue;
				}

				if (Path.EndsWith(TEXT(".SuiteSetup")))
				{
					SetupPriority = Info.GetSortPriority();
				}
				else if (Path.EndsWith(TEXT(".SuiteTeardown")))
				{
					TeardownPriority = Info.GetSortPriority();
				}
				else if (Path.Contains(TEXT("LifecycleOrderPlainTest")))
				{
					PlainTestPriority = Info.GetSortPriority();
				}
			}

			TEST_ASSERT_TRUE(TEXT("SuiteSetup path registered"), SetupPriority != MAX_int32);
			TEST_ASSERT_TRUE(TEXT("SuiteTeardown path registered"), TeardownPriority != MAX_int32);
			TEST_ASSERT_TRUE(TEXT("Plain test path registered"), PlainTestPriority != MAX_int32);
			TEST_ASSERT_EQUAL_INT(TEXT("Setup priority is one below the tests"), SetupPriority, PlainTestPriority - 1);
			TEST_ASSERT_EQUAL_INT(TEXT("Teardown priority is one above the tests"), TeardownPriority, PlainTestPriority + 1);
		});

		It(TEXT("fell back to lazy lifecycle when a real test claims the SuiteSetup path"), [this]()
		{
			if (!IsLifecycleFixtureRegistered(TEXT("LifecycleOrderCollision")))
			{
				AddMessage(TEXT("Collision fixture not selected by this run's filter; nothing to verify."));
				return;
			}

			TArray<FAutomationTestInfo> AllTests;
			FAutomationTestFramework::Get().GetValidTestNames(AllTests);

			int32 SetupPathCount = 0;
			int32 TeardownPathCount = 0;
			for (const FAutomationTestInfo& Info : AllTests)
			{
				const FString& Path = Info.GetFullTestPath();
				if (!Path.Contains(TEXT("LifecycleOrderCollision")))
				{
					continue;
				}

				if (Path.EndsWith(TEXT(".SuiteSetup")))
				{
					++SetupPathCount;
				}
				else if (Path.EndsWith(TEXT(".SuiteTeardown")))
				{
					++TeardownPathCount;
				}
			}

			TEST_ASSERT_EQUAL_INT(TEXT("Exactly one SuiteSetup path - the real test, no synthesized duplicate"), SetupPathCount, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("No synthesized SuiteTeardown for the collided bucket"), TeardownPathCount, 0);
		});

		It(TEXT("a second suite in the same companion sets up only after the first fully tears down"), [this]()
		{
			if (!IsLifecycleFixtureRegistered(TEXT("LifecycleOrderFixtureA")))
			{
				AddMessage(TEXT("Fixture bucket not selected by this run's filter; nothing to verify."));
				return;
			}

			const TArray<FString>& Events = FMTFLifecycleOrderRecorder::Get();

			const int32 FixtureTeardownIndex = Events.IndexOfByKey(TEXT("SuiteTeardown"));
			const int32 VerifySetupIndex = Events.IndexOfByKey(TEXT("VerifySuiteSetup"));

			TEST_ASSERT_TRUE(TEXT("First suite teardown recorded"), FixtureTeardownIndex != INDEX_NONE);
			TEST_ASSERT_TRUE(TEXT("Second suite setup recorded"), VerifySetupIndex != INDEX_NONE);
			TEST_ASSERT_TRUE(TEXT("First suite fully tore down before the second suite set up (no interleave)"), FixtureTeardownIndex < VerifySetupIndex);
		});
	});
}
