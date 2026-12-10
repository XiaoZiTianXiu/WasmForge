// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2EInlineAssertions.h"

#include "E2E/MTFEnv.h"
#include "E2E/MTFOpDispatcher.h"
#include "E2E/MTFOpMacros.h"
#include "E2E/MTFRoles.h"
#include "MTFReport.h"

#include "Misc/AutomationTest.h"

void UMTFInline_AssertSurfaces::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("intentional fail"));

	Server->RunInline(MTF_OP(TEXT("AssertSurfacesIntentionalFail")), [](UWorld* World)
	{
		TEST_ASSERT_FALSE(TEXT("intentional fail"), true);
	});
}

void UMTFInline_AssertEqualIntFormatsOperands::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("actual=7 expected=5"));

	Server->RunInline(MTF_OP(TEXT("AssertEqualIntFormatsOperands")), [](UWorld* World)
	{
		TEST_ASSERT_EQUAL_INT(TEXT("op-side equality"), 7, 5);
	});
}

void UMTFInline_OrderingPreserved::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("first failure"));
	AddExpectedError(TEXT("second failure"));
	AddExpectedError(TEXT("third failure"));

	Server->RunInline(MTF_OP(TEXT("OrderingPreservedThreeFailures")), [](UWorld* World)
	{
		TEST_ASSERT_FALSE(TEXT("first failure"), true);
		TEST_ASSERT_FALSE(TEXT("second failure"), true);
		TEST_ASSERT_FALSE(TEXT("third failure"), true);
	});
}

void UMTFInline_TickUntilInline_AssertFires::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("tick assertion"));

	const bool bSatisfied = Env->TickUntilInline(Server, MTF_OP(TEXT("first-tick-satisfies")), [](UWorld* World) -> bool
	{
		TEST_ASSERT_FALSE(TEXT("tick assertion"), true);
		return true;
	});

	TEST_ASSERT_TRUE(TEXT("TickUntilInline returned true"), bSatisfied);
}

void UMTFInline_RequireWireSeverity::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("require severity probe"));

	Server->RunInline(MTF_OP(TEXT("RequireWireSeverityProbe")), [](UWorld* World)
	{
		TEST_REQUIRE_FALSE(TEXT("require severity probe"), true);
	});

	TEST_ASSERT_TRUE(TEXT("HasFatalFailure after wire-replayed Require"), HasFatalFailure());
}

void UMTFInline_OpInRequireCondition::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	// Guards the eval-once contract: an MTF_OP in a TEST_REQUIRE_* condition must register exactly once. Before the fix the macro re-expanded Cond under CA_ASSUME, registered the op twice, and aborted this module at load.
	TEST_REQUIRE_TRUE(TEXT("MTF_OP dispatches from inside a TEST_REQUIRE_TRUE condition"),
		Server->RunInline(MTF_OP(TEXT("OpInRequireConditionReturnsTrue")), [](UWorld* World) -> bool
		{
			return true;
		}));
}

MTF_DEFINE_SERVER_OPERATION(UMTFInline_OpHandler, bool, FireAssertFalse)

bool UMTFInline_OpHandler::FireAssertFalse_Impl()
{
	TEST_ASSERT_FALSE(TEXT("path 3 _impl fire"), true);
	return true;
}

namespace MTFInline_PathTwoToken
{
	TServerOpToken<bool> FireAssertFalseToken = ::MTF::DefineServerOp<+[](UWorld*) -> bool
	{
		TEST_ASSERT_FALSE(TEXT("path 2 token fire"), true);
		return true;
	}>(TEXT("MTFInline.Path2.FireAssertFalse"));
}

void UMTFInline_Path2_TokenInvoke_AssertFires::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("path 2 token fire"));

	Server->Invoke(MTFInline_PathTwoToken::FireAssertFalseToken);
}

void UMTFInline_Path3_UClassImpl_AssertFires::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("path 3 _impl fire"));

	UMTFInline_OpHandler* Ops = RequireServerOps<UMTFInline_OpHandler>(Server);
	if (HasFatalFailure())
	{
		return;
	}

	Ops->FireAssertFalse();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMTFInline_LogNoScopeNoCrash, "Project.Functional Tests.ModularTestFramework.E2E.MTFInline_LogNoScopeNoCrash", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMTFInline_LogNoScopeNoCrash::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("outside any test or op scope"));

	UE::MTF::Report::AssertTrue(ANSI_TO_TCHAR(__FILE__), __LINE__, TEXT("no-scope probe"), true);

	return true;
}
