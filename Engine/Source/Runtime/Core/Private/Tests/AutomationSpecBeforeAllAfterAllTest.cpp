// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FAutomationSpecBeforeAllAfterAllTest, "System.Core.Misc.AutomationSpecBeforeAllAfterAll", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
	int32 BeforeOnlyCount = 0;

	bool bAfterOnlyFired = false;

	int32 BothBeforeAllCount = 0;
	bool bBothAfterAllFired = false;

	FString OrderMarks;

	int32 RootLevelBeforeAllCount = 0;
	bool bRootLevelAfterAllFired = false;

	FDelegateHandle SessionResetHandle;

public:
	virtual ~FAutomationSpecBeforeAllAfterAllTest() override;
END_DEFINE_SPEC(FAutomationSpecBeforeAllAfterAllTest)

FAutomationSpecBeforeAllAfterAllTest::~FAutomationSpecBeforeAllAfterAllTest()
{
	FAutomationTestFramework::Get().OnBeforeAllTestsEvent.Remove(SessionResetHandle);
}

void FAutomationSpecBeforeAllAfterAllTest::Define()
{
	// Registered at most once per instance - Define() can re-run (see Redefine()), and nothing
	// else would remove a repeated registration.
	if (!SessionResetHandle.IsValid())
	{
		SessionResetHandle = FAutomationTestFramework::Get().OnBeforeAllTestsEvent.AddLambda([this]
		{
			BeforeOnlyCount = 0;
			bAfterOnlyFired = false;
			BothBeforeAllCount = 0;
			bBothAfterAllFired = false;
			OrderMarks.Empty();
			RootLevelBeforeAllCount = 0;
			bRootLevelAfterAllFired = false;
		});
	}

	// Called directly here, not nested in a Describe(), so this binds to the whole spec class's
	// own section rather than a named child scope - a distinct path worth covering on its own.
	BeforeAll([this] { RootLevelBeforeAllCount++; });
	AfterAll([this] { bRootLevelAfterAllFired = true; });

	Describe(TEXT("a nested scope under root-level BeforeAll/AfterAll"), [this]
	{
		It(TEXT("first"), [this]
		{
			TestEqual(TEXT("Root-level BeforeAll ran before this It"), RootLevelBeforeAllCount, 1);
		});

		It(TEXT("second"), [this]
		{
			TestEqual(TEXT("Root-level BeforeAll didn't run again"), RootLevelBeforeAllCount, 1);
			TestFalse(TEXT("Root-level AfterAll hasn't fired yet"), bRootLevelAfterAllFired);
			FAutomationTestFramework::Get().TriggerOnLeavingTestSection(GetBeautifiedTestName() + TEXT(".a nested scope under root-level BeforeAll/AfterAll"));
			FAutomationTestFramework::Get().TriggerOnLeavingTestSection(GetBeautifiedTestName());
			TestTrue(TEXT("Root-level AfterAll fired once the whole spec section was left"), bRootLevelAfterAllFired);
		});
	});

	// A scope can define BeforeAll with no AfterAll. It should fire exactly once no matter how
	// many of its Its actually run.
	Describe(TEXT("a batch with just BeforeAll"), [this]
	{
		BeforeAll([this] { BeforeOnlyCount++; });

		It(TEXT("first"), [this]
		{
			TestEqual(TEXT("BeforeAll ran once"), BeforeOnlyCount, 1);
		});

		It(TEXT("second"), [this]
		{
			TestEqual(TEXT("BeforeAll didn't run again for this It"), BeforeOnlyCount, 1);
		});
	});

	// A scope can define AfterAll with no BeforeAll. It fires when the section is left -
	// simulated directly via TriggerOnLeavingTestSection, the same public entry point the real
	// dispatch loop uses (AutomationWorkerModule::TriggerSectionNotifications).
	Describe(TEXT("a batch with just AfterAll"), [this]
	{
		AfterAll([this] { bAfterOnlyFired = true; });

		It(TEXT("first"), [this]
		{
			TestFalse(TEXT("AfterAll hasn't fired while this scope is still active"), bAfterOnlyFired);
		});

		It(TEXT("second"), [this]
		{
			TestFalse(TEXT("AfterAll still hasn't fired"), bAfterOnlyFired);
			FAutomationTestFramework::Get().TriggerOnLeavingTestSection(GetBeautifiedTestName() + TEXT(".a batch with just AfterAll"));
			TestTrue(TEXT("AfterAll fired once the section was left"), bAfterOnlyFired);
		});
	});

	// Both hooks together: BeforeAll before any It, AfterAll after the section is left.
	Describe(TEXT("a batch with both BeforeAll and AfterAll"), [this]
	{
		BeforeAll([this] { BothBeforeAllCount++; });
		AfterAll([this]
		{
			bBothAfterAllFired = true;
			TestEqual(TEXT("BeforeAll already ran exactly once"), BothBeforeAllCount, 1);
		});

		It(TEXT("first"), [this]
		{
			TestEqual(TEXT("BeforeAll ran before this It"), BothBeforeAllCount, 1);
		});

		It(TEXT("second"), [this]
		{
			TestEqual(TEXT("BeforeAll didn't run again"), BothBeforeAllCount, 1);
			FAutomationTestFramework::Get().TriggerOnLeavingTestSection(GetBeautifiedTestName() + TEXT(".a batch with both BeforeAll and AfterAll"));
			TestTrue(TEXT("AfterAll fired once the section was left"), bBothAfterAllFired);
		});
	});

	// Multiple BeforeAll()/AfterAll() calls in one scope run BeforeAll forward and AfterAll in
	// reverse, like a stack.
	Describe(TEXT("a batch with multiple BeforeAll/AfterAll calls"), [this]
	{
		BeforeAll([this] { OrderMarks += TEXT("1"); });
		BeforeAll([this] { OrderMarks += TEXT("2"); });
		AfterAll([this] { OrderMarks += TEXT("3"); });
		AfterAll([this] { OrderMarks += TEXT("4"); });

		It(TEXT("first"), [this]
		{
			TestEqual(TEXT("Both BeforeAlls ran, in registration order"), OrderMarks, TEXT("12"));
			FAutomationTestFramework::Get().TriggerOnLeavingTestSection(GetBeautifiedTestName() + TEXT(".a batch with multiple BeforeAll/AfterAll calls"));
			TestEqual(TEXT("Both AfterAlls ran, in reverse registration order"), OrderMarks, TEXT("1243"));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
