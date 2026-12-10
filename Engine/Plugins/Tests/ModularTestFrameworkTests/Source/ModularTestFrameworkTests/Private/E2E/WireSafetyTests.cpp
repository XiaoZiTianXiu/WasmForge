// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WireSafetyTests.h"

#include "E2E/MTFWireSafety.h"
#include "ModularTestSuite.h"
#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WireSafetyTests)

UObject* UMTFWireSafety_TargetClass::ReturnRawUObject()
{
	return nullptr;
}

bool UMTFWireSafety_TargetClass::TakeRawUObject(UObject* Obj)
{
	return false;
}

bool UMTFWireSafety_TargetClass::TakeOutParam(FMTFWireSafety_TestPayload& OutResult)
{
	return false;
}

bool UMTFWireSafety_TargetClass::TakeConstStruct(const FMTFWireSafety_TestPayload& InPayload)
{
	return false;
}

bool UMTFWireSafety_TargetClass::TakeSubclassOf(TSubclassOf<AActor> Cls)
{
	return false;
}

FActorHandle UMTFWireSafety_TargetClass::TakeAndReturnActorHandle(const FActorHandle& Handle)
{
	return Handle;
}

void UMTFWireSafety_RejectRawUObject::RunTest_Implementation(UModularTestSuite* Suite)
{
	UClass* TargetClass = UMTFWireSafety_TargetClass::StaticClass();

	UFunction* RawReturn = TargetClass->FindFunctionByName(TEXT("ReturnRawUObject"));
	TEST_REQUIRE_VALID(TEXT("ReturnRawUObject UFunction found"), RawReturn);

	FString ReturnError;
	const bool bReturnAccepted = UE::MTF::ValidateUFunctionWireSafety(RawReturn, ReturnError);
	TEST_ASSERT_FALSE(TEXT("Walker rejects raw UObject* return"), bReturnAccepted);
	TEST_ASSERT_TRUE(TEXT("Reject error names raw UObject ref"), ReturnError.Contains(TEXT("raw UObject ref is not wire-safe")));

	UFunction* RawParam = TargetClass->FindFunctionByName(TEXT("TakeRawUObject"));
	TEST_REQUIRE_VALID(TEXT("TakeRawUObject UFunction found"), RawParam);

	FString ParamError;
	const bool bParamAccepted = UE::MTF::ValidateUFunctionWireSafety(RawParam, ParamError);
	TEST_ASSERT_FALSE(TEXT("Walker rejects raw UObject* param"), bParamAccepted);
	TEST_ASSERT_TRUE(TEXT("Reject error names raw UObject ref"), ParamError.Contains(TEXT("raw UObject ref is not wire-safe")));

	UFunction* SafeStruct = TargetClass->FindFunctionByName(TEXT("TakeConstStruct"));
	TEST_REQUIRE_VALID(TEXT("TakeConstStruct UFunction found"), SafeStruct);

	FString SafeError;
	const bool bSafeAccepted = UE::MTF::ValidateUFunctionWireSafety(SafeStruct, SafeError);
	TEST_ASSERT_TRUE(TEXT("Walker accepts const USTRUCT input"), bSafeAccepted);

	UFunction* SafeSubclass = TargetClass->FindFunctionByName(TEXT("TakeSubclassOf"));
	TEST_REQUIRE_VALID(TEXT("TakeSubclassOf UFunction found"), SafeSubclass);

	FString SubclassError;
	const bool bSubclassAccepted = UE::MTF::ValidateUFunctionWireSafety(SafeSubclass, SubclassError);
	TEST_ASSERT_TRUE(TEXT("Walker accepts TSubclassOf<AActor>"), bSubclassAccepted);

	UFunction* SafeHandle = TargetClass->FindFunctionByName(TEXT("TakeAndReturnActorHandle"));
	TEST_REQUIRE_VALID(TEXT("TakeAndReturnActorHandle UFunction found"), SafeHandle);

	FString HandleError;
	const bool bHandleAccepted = UE::MTF::ValidateUFunctionWireSafety(SafeHandle, HandleError);
	TEST_ASSERT_TRUE(TEXT("Walker accepts FActorHandle (STRUCT_SerializeNative)"), bHandleAccepted);
}

void UMTFWireSafety_RejectOutParam::RunTest_Implementation(UModularTestSuite* Suite)
{
	UClass* TargetClass = UMTFWireSafety_TargetClass::StaticClass();

	UFunction* OutParam = TargetClass->FindFunctionByName(TEXT("TakeOutParam"));
	TEST_REQUIRE_VALID(TEXT("TakeOutParam UFunction found"), OutParam);

	FString OutError;
	const bool bAccepted = UE::MTF::ValidateUFunctionWireSafety(OutParam, OutError);
	TEST_ASSERT_FALSE(TEXT("Walker rejects mutable out-param"), bAccepted);
	TEST_ASSERT_TRUE(TEXT("Reject error names out-param"), OutError.Contains(TEXT("is an out-param: currently supports return value only")));
}
