// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2EInvokeByNameEdgeTests.h"

#include "E2EAcceptanceTests.h"
#include "E2E/MTFRoles.h"
#include "StructUtils/InstancedStruct.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(E2EInvokeByNameEdgeTests)

TSubclassOf<UModularTestSuite> UMTFAcc_InvokeByName_OpNotFound::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFAcc_InvokeByName_OpNotFound::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("not registered or missing trampoline"), 0);

	TArray<FInstancedStruct> Args;
	FInstancedStruct OutResult = FInstancedStruct::Make<FMTFAcc_RoundtripStruct>();

	const bool bDispatched = Server->InvokeServerOpByName(FName(TEXT("Acc.TokenInvoke.DoesNotExist")), Args, OutResult);
	TEST_ASSERT_FALSE(TEXT("InvokeServerOpByName returns false for unknown op name"), bDispatched);
}

TSubclassOf<UModularTestSuite> UMTFAcc_InvokeByName_TooFewArgs::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFAcc_InvokeByName_TooFewArgs::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("expects 1 args, caller sent 0"), 0);

	TArray<FInstancedStruct> Args;
	FInstancedStruct OutResult = FInstancedStruct::Make<FMTFAcc_RoundtripStruct>();

	const bool bDispatched = Server->InvokeServerOpByName(FName(TEXT("Acc.TokenInvoke.DoubleStruct")), Args, OutResult);
	TEST_ASSERT_FALSE(TEXT("InvokeServerOpByName refuses at bridge entry when caller sends zero args but op expects one"), bDispatched);
}

TSubclassOf<UModularTestSuite> UMTFAcc_InvokeByName_TooManyArgs::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFAcc_InvokeByName_TooManyArgs::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("expects 1 args, caller sent 2"), 0);

	FMTFAcc_RoundtripStruct First;
	First.IntField = 21;
	First.StringField = TEXT("test");

	FMTFAcc_RoundtripStruct Extra;
	Extra.IntField = 99;
	Extra.StringField = TEXT("extra");

	TArray<FInstancedStruct> Args;
	Args.Add(FInstancedStruct::Make(First));
	Args.Add(FInstancedStruct::Make(Extra));

	FInstancedStruct OutResult = FInstancedStruct::Make<FMTFAcc_RoundtripStruct>();

	const bool bDispatched = Server->InvokeServerOpByName(FName(TEXT("Acc.TokenInvoke.DoubleStruct")), Args, OutResult);
	TEST_ASSERT_FALSE(TEXT("InvokeServerOpByName refuses at bridge entry when caller sends extra args"), bDispatched);
}

TSubclassOf<UModularTestSuite> UMTFAcc_InvokeByName_WrongArgType::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFAcc_InvokeByName_WrongArgType::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("declared as 'MTFAcc_RoundtripStruct', caller sent 'MTFAcc_InspectActorResult'"), 0);

	FMTFAcc_InspectActorResult Wrong;
	Wrong.bResolved = true;
	Wrong.ClassName = TEXT("bogus");

	TArray<FInstancedStruct> Args;
	Args.Add(FInstancedStruct::Make(Wrong));

	FInstancedStruct OutResult = FInstancedStruct::Make<FMTFAcc_RoundtripStruct>();

	const bool bDispatched = Server->InvokeServerOpByName(FName(TEXT("Acc.TokenInvoke.DoubleStruct")), Args, OutResult);
	TEST_ASSERT_FALSE(TEXT("InvokeServerOpByName refuses when caller's arg UScriptStruct doesn't match op's declared type"), bDispatched);
}

TSubclassOf<UModularTestSuite> UMTFAcc_InvokeByName_WrongReturnType::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFAcc_InvokeByName_WrongReturnType::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("returns 'MTFAcc_RoundtripStruct', OutResult pre-seeded as 'MTFAcc_InspectActorResult'"), 0);

	FMTFAcc_RoundtripStruct Good;
	Good.IntField = 21;
	Good.StringField = TEXT("test");

	TArray<FInstancedStruct> Args;
	Args.Add(FInstancedStruct::Make(Good));

	FInstancedStruct OutResult = FInstancedStruct::Make<FMTFAcc_InspectActorResult>();

	const bool bDispatched = Server->InvokeServerOpByName(FName(TEXT("Acc.TokenInvoke.DoubleStruct")), Args, OutResult);
	TEST_ASSERT_FALSE(TEXT("InvokeServerOpByName refuses when OutResult pre-seeded with the wrong UScriptStruct"), bDispatched);
}

TSubclassOf<UModularTestSuite> UMTFAcc_InvokeByName_ClientWrongArgType::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void UMTFAcc_InvokeByName_ClientWrongArgType::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	AddExpectedError(TEXT("declared as 'MTFAcc_RoundtripStruct', caller sent 'MTFAcc_InspectActorResult'"), 0);

	FMTFAcc_InspectActorResult Wrong;
	Wrong.bResolved = true;
	Wrong.ClassName = TEXT("bogus");

	TArray<FInstancedStruct> Args;
	Args.Add(FInstancedStruct::Make(Wrong));

	FInstancedStruct OutResult = FInstancedStruct::Make<FMTFAcc_RoundtripStruct>();

	const bool bDispatched = Client->InvokeClientOpByName(FName(TEXT("Acc.TokenInvoke.DoubleStruct.Client")), Args, OutResult);
	TEST_ASSERT_FALSE(TEXT("InvokeClientOpByName refuses when caller's arg UScriptStruct doesn't match op's declared type"), bDispatched);
}
