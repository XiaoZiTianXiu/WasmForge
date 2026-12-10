// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFAcc_EditorOpHandler.h"

#include "E2E/MTFEnv.h"
#include "E2E/MTFOpRegistry.h"
#include "E2E/MTFRoles.h"
#include "Engine/World.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFAcc_EditorOpHandler)

int32 UMTFAcc_EditorOpHandler_TestOps::DoubleValue(int32 Value) const
{
	return Value * 2;
}

TSubclassOf<UModularTestSuite> UMTFAcc_EditorOpHandler_GetOps::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFAcc_EditorOpHandler_GetOps::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFAcc_EditorOpHandler_TestOps* EditorOps = Env->GetEditorOps<UMTFAcc_EditorOpHandler_TestOps>();
	TEST_REQUIRE_VALID(TEXT("Editor ops resolved from Env"), EditorOps);

	const int32 Result = EditorOps->DoubleValue(21);
	TEST_ASSERT_EQUAL_INT(TEXT("Editor op DoubleValue(21) returns 42"), Result, 42);

#if WITH_EDITOR
	UWorld* EditorWorld = EditorOps->GetEditorWorld();
	TEST_ASSERT_VALID(TEXT("GetEditorWorld returns editor world"), EditorWorld);
#endif

	UMTFAcc_EditorOpHandler_TestOps* SameOps = Env->GetEditorOps<UMTFAcc_EditorOpHandler_TestOps>();
	TEST_ASSERT_TRUE(TEXT("GetEditorOps returns cached instance on second call"), SameOps == EditorOps);

	UMTFEditorOpHandler* NullOps = Env->GetEditorOpsByClass(nullptr);
	TEST_ASSERT_TRUE(TEXT("GetEditorOpsByClass(nullptr) returns nullptr"), NullOps == nullptr);
}

TSubclassOf<UModularTestSuite> UMTFAcc_EditorOpHandler_ClearHandlers::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFAcc_EditorOpHandler_ClearHandlers::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	UMTFAcc_EditorOpHandler_TestOps* DefaultOps = Env->GetEditorOps<UMTFAcc_EditorOpHandler_TestOps>();
	UMTFAcc_PersistentEditorOps* PersistentOps = Env->GetEditorOps<UMTFAcc_PersistentEditorOps>();
	TEST_REQUIRE_VALID(TEXT("Default editor ops resolved"), DefaultOps);
	TEST_REQUIRE_VALID(TEXT("Persistent editor ops resolved"), PersistentOps);

	Env->ClearEditorHandlers();

	UMTFAcc_EditorOpHandler_TestOps* DefaultAfterClear = Env->GetEditorOps<UMTFAcc_EditorOpHandler_TestOps>();
	TEST_ASSERT_TRUE(TEXT("Default handler reallocated after ClearEditorHandlers"), DefaultAfterClear != DefaultOps);

	UMTFAcc_PersistentEditorOps* PersistentAfterClear = Env->GetEditorOps<UMTFAcc_PersistentEditorOps>();
	TEST_ASSERT_TRUE(TEXT("Persistent handler survived ClearEditorHandlers"), PersistentAfterClear == PersistentOps);
}

TSubclassOf<UModularTestSuite> UMTFAcc_EditorOpHandler_AbstractRejected::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFAcc_EditorOpHandler_AbstractRejected::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* /*Server*/, UMTFClientRole* /*Client*/)
{
	AddExpectedError(TEXT("GetEditorOpsByClass: .* is abstract"), -1);

	UMTFEditorOpHandler* AbstractOps = Env->GetEditorOpsByClass(UMTFAcc_AbstractEditorOps::StaticClass());
	TEST_ASSERT_TRUE(TEXT("GetEditorOpsByClass returns nullptr for abstract subclass"), AbstractOps == nullptr);
}
