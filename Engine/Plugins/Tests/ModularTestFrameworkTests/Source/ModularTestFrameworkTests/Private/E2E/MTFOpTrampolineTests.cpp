// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFOpTrampolineTests.h"

#include "E2E/MTFOpMarshal.h"
#include "E2E/MTFOpTrampoline.h"
#include "ModularTestSuite.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFOpTrampolineTests)

namespace
{
	int32 GVoidProbeCounter = 0;
}

void UMTFOpTrampoline_VoidLambda::RunTest_Implementation(UModularTestSuite* Suite)
{
	using FLambda = decltype([](UWorld*, int32 Increment)
	{
		GVoidProbeCounter += Increment;
	});

	UE::MTF::FOpTrampolineFn Trampoline = UE::MTF::Private::MakeTrampolineFor<FLambda>();
	TEST_REQUIRE_TRUE(TEXT("Trampoline non-null"), Trampoline != nullptr);

	GVoidProbeCounter = 0;
	TArray<uint8> ArgBytes;
	UE::MTF::Private::MarshalArgs(ArgBytes, int32(7));

	TArray<uint8> ReplyBytes;
	FString Error;
	Trampoline(nullptr, ArgBytes, ReplyBytes, Error);

	TEST_ASSERT_TRUE(TEXT("Trampoline error empty"), Error.IsEmpty());
	TEST_ASSERT_EQUAL_INT(TEXT("Void trampoline invoked lambda"), GVoidProbeCounter, 7);
	TEST_ASSERT_EQUAL_INT(TEXT("Void trampoline reply empty"), ReplyBytes.Num(), 0);
}

void UMTFOpTrampoline_IntReturn::RunTest_Implementation(UModularTestSuite* Suite)
{
	using FLambda = decltype([](UWorld*, int32 Left, int32 Right) -> int32
	{
		return Left + Right;
	});

	UE::MTF::FOpTrampolineFn Trampoline = UE::MTF::Private::MakeTrampolineFor<FLambda>();
	TEST_REQUIRE_TRUE(TEXT("Trampoline non-null"), Trampoline != nullptr);

	TArray<uint8> ArgBytes;
	UE::MTF::Private::MarshalArgs(ArgBytes, int32(40), int32(2));

	TArray<uint8> ReplyBytes;
	FString Error;
	Trampoline(nullptr, ArgBytes, ReplyBytes, Error);

	TEST_ASSERT_TRUE(TEXT("Trampoline error empty"), Error.IsEmpty());

	int32 Result = 0;
	FString DecodeError;
	TEST_REQUIRE_TRUE(TEXT("Reply unmarshal succeeds"), UE::MTF::Private::UnmarshalValue(ReplyBytes, Result, DecodeError));
	TEST_ASSERT_EQUAL_INT(TEXT("Int trampoline result"), Result, 42);
}

void UMTFOpTrampoline_UStructReturn::RunTest_Implementation(UModularTestSuite* Suite)
{
	using FLambda = decltype([](UWorld*, int32 Left, int32 Right, FString Tag) -> FMTFOpTrampoline_ResultStruct
	{
		FMTFOpTrampoline_ResultStruct Result;
		Result.Sum = Left + Right;
		Result.Tag = MoveTemp(Tag);
		return Result;
	});

	UE::MTF::FOpTrampolineFn Trampoline = UE::MTF::Private::MakeTrampolineFor<FLambda>();
	TEST_REQUIRE_TRUE(TEXT("Trampoline non-null"), Trampoline != nullptr);

	TArray<uint8> ArgBytes;
	UE::MTF::Private::MarshalArgs(ArgBytes, int32(10), int32(20), FString(TEXT("ustruct-probe")));

	TArray<uint8> ReplyBytes;
	FString Error;
	Trampoline(nullptr, ArgBytes, ReplyBytes, Error);

	TEST_ASSERT_TRUE(TEXT("Trampoline error empty"), Error.IsEmpty());

	FMTFOpTrampoline_ResultStruct Result;
	FString DecodeError;
	TEST_REQUIRE_TRUE(TEXT("Reply unmarshal succeeds"), UE::MTF::Private::UnmarshalValue(ReplyBytes, Result, DecodeError));
	TEST_ASSERT_EQUAL_INT(TEXT("USTRUCT trampoline Sum"), Result.Sum, 30);
	TEST_ASSERT_EQUAL_STRING(TEXT("USTRUCT trampoline Tag"), *Result.Tag, TEXT("ustruct-probe"));
}

void UMTFOpTrampoline_NoArgs::RunTest_Implementation(UModularTestSuite* Suite)
{
	using FLambda = decltype([](UWorld*) -> int32
	{
		return 1234;
	});

	UE::MTF::FOpTrampolineFn Trampoline = UE::MTF::Private::MakeTrampolineFor<FLambda>();
	TEST_REQUIRE_TRUE(TEXT("Trampoline non-null"), Trampoline != nullptr);

	TArray<uint8> ArgBytes;
	UE::MTF::Private::MarshalArgs(ArgBytes);

	TArray<uint8> ReplyBytes;
	FString Error;
	Trampoline(nullptr, ArgBytes, ReplyBytes, Error);

	TEST_ASSERT_TRUE(TEXT("Trampoline error empty"), Error.IsEmpty());

	int32 Result = 0;
	FString DecodeError;
	TEST_REQUIRE_TRUE(TEXT("Reply unmarshal succeeds"), UE::MTF::Private::UnmarshalValue(ReplyBytes, Result, DecodeError));
	TEST_ASSERT_EQUAL_INT(TEXT("No-arg trampoline result"), Result, 1234);
}
