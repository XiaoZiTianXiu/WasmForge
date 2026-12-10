// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFOpMarshalTests.h"

#include "E2E/MTFActorHandle.h"
#include "E2E/MTFOpMarshal.h"
#include "ModularTestSuite.h"
#include "Misc/Guid.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "UObject/Object.h"
#include "UObject/SoftObjectPath.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFOpMarshalTests)

namespace
{
	template <typename T>
	bool MarshalRoundtrip(const T& Input, T& Output, FString& OutError)
	{
		TArray<uint8> Bytes;
		UE::MTF::Private::MarshalValue(Bytes, Input);
		return UE::MTF::Private::UnmarshalValue(Bytes, Output, OutError);
	}
}

void UMTFOpMarshal_PrimitiveRoundtrip::RunTest_Implementation(UModularTestSuite* Suite)
{
	FString Error;

	int32 IntOut = 0;
	TEST_REQUIRE_TRUE(TEXT("int32 marshal"), MarshalRoundtrip<int32>(int32(-12345), IntOut, Error));
	TEST_ASSERT_EQUAL_INT(TEXT("int32 value"), IntOut, -12345);

	int64 LongOut = 0;
	TEST_REQUIRE_TRUE(TEXT("int64 marshal"), MarshalRoundtrip<int64>(int64(0x1122334455667788LL), LongOut, Error));
	TEST_ASSERT_TRUE(TEXT("int64 value"), LongOut == int64(0x1122334455667788LL));

	float FloatOut = 0.0f;
	TEST_REQUIRE_TRUE(TEXT("float marshal"), MarshalRoundtrip<float>(3.14159f, FloatOut, Error));
	TEST_ASSERT_EQUAL_FLOAT(TEXT("float value"), FloatOut, 3.14159f);

	double DoubleOut = 0.0;
	TEST_REQUIRE_TRUE(TEXT("double marshal"), MarshalRoundtrip<double>(2.7182818284590451, DoubleOut, Error));
	TEST_ASSERT_TRUE(TEXT("double value"), FMath::IsNearlyEqual(DoubleOut, 2.7182818284590451));

	bool BoolOut = false;
	TEST_REQUIRE_TRUE(TEXT("bool marshal"), MarshalRoundtrip<bool>(true, BoolOut, Error));
	TEST_ASSERT_TRUE(TEXT("bool value"), BoolOut);

	FString StringOut;
	TEST_REQUIRE_TRUE(TEXT("FString marshal"), MarshalRoundtrip<FString>(FString(TEXT("hello world")), StringOut, Error));
	TEST_ASSERT_EQUAL_STRING(TEXT("FString value"), *StringOut, TEXT("hello world"));

	FName NameOut;
	TEST_REQUIRE_TRUE(TEXT("FName marshal"), MarshalRoundtrip<FName>(FName(TEXT("MarshalProbe")), NameOut, Error));
	TEST_ASSERT_EQUAL_NAME(TEXT("FName value"), NameOut, FName(TEXT("MarshalProbe")));
}

void UMTFOpMarshal_EngineTypeRoundtrip::RunTest_Implementation(UModularTestSuite* Suite)
{
	FString Error;

	const FVector VectorIn(1.0, 2.0, 3.0);
	FVector VectorOut;
	TEST_REQUIRE_TRUE(TEXT("FVector marshal"), MarshalRoundtrip<FVector>(VectorIn, VectorOut, Error));
	TEST_ASSERT_TRUE(TEXT("FVector value"), VectorOut == VectorIn);

	const FRotator RotatorIn(45.0, 90.0, 180.0);
	FRotator RotatorOut;
	TEST_REQUIRE_TRUE(TEXT("FRotator marshal"), MarshalRoundtrip<FRotator>(RotatorIn, RotatorOut, Error));
	TEST_ASSERT_TRUE(TEXT("FRotator value"), RotatorOut == RotatorIn);

	const FQuat QuatIn(0.1, 0.2, 0.3, 0.927);
	FQuat QuatOut;
	TEST_REQUIRE_TRUE(TEXT("FQuat marshal"), MarshalRoundtrip<FQuat>(QuatIn, QuatOut, Error));
	TEST_ASSERT_TRUE(TEXT("FQuat value"), QuatOut.Equals(QuatIn, KINDA_SMALL_NUMBER));

	const FTransform TransformIn(FRotator(10.0, 20.0, 30.0), FVector(100.0, 200.0, 300.0), FVector(2.0, 2.0, 2.0));
	FTransform TransformOut;
	TEST_REQUIRE_TRUE(TEXT("FTransform marshal"), MarshalRoundtrip<FTransform>(TransformIn, TransformOut, Error));
	TEST_ASSERT_TRUE(TEXT("FTransform value"), TransformOut.Equals(TransformIn, KINDA_SMALL_NUMBER));

	const FGuid GuidIn = FGuid::NewGuid();
	FGuid GuidOut;
	TEST_REQUIRE_TRUE(TEXT("FGuid marshal"), MarshalRoundtrip<FGuid>(GuidIn, GuidOut, Error));
	TEST_ASSERT_TRUE(TEXT("FGuid value"), GuidOut == GuidIn);
}

void UMTFOpMarshal_ContainerRoundtrip::RunTest_Implementation(UModularTestSuite* Suite)
{
	FString Error;

	const TArray<int32> IntsIn = { 1, 2, 3, 4, 5 };
	TArray<int32> IntsOut;
	TEST_REQUIRE_TRUE(TEXT("TArray<int32> marshal"), MarshalRoundtrip<TArray<int32>>(IntsIn, IntsOut, Error));
	TEST_REQUIRE_EQUAL_INT(TEXT("TArray<int32> count"), IntsOut.Num(), IntsIn.Num());

	for (int32 Index = 0; Index < IntsIn.Num(); ++Index)
	{
		TEST_ASSERT_EQUAL_INT(TEXT("TArray<int32> element"), IntsOut[Index], IntsIn[Index]);
	}

	const TArray<FString> StringsIn = { TEXT("alpha"), TEXT("beta"), TEXT("gamma") };
	TArray<FString> StringsOut;
	TEST_REQUIRE_TRUE(TEXT("TArray<FString> marshal"), MarshalRoundtrip<TArray<FString>>(StringsIn, StringsOut, Error));
	TEST_REQUIRE_EQUAL_INT(TEXT("TArray<FString> count"), StringsOut.Num(), StringsIn.Num());

	for (int32 Index = 0; Index < StringsIn.Num(); ++Index)
	{
		TEST_ASSERT_EQUAL_STRING(TEXT("TArray<FString> element"), *StringsOut[Index], *StringsIn[Index]);
	}

	TMap<FString, int32> MapIn;
	MapIn.Add(TEXT("one"), 1);
	MapIn.Add(TEXT("two"), 2);
	MapIn.Add(TEXT("three"), 3);
	TMap<FString, int32> MapOut;

	// Macro-comma: CTAD avoids the inner-template split.
	TEST_REQUIRE_TRUE(TEXT("TMap marshal"), MarshalRoundtrip(MapIn, MapOut, Error));
	TEST_REQUIRE_EQUAL_INT(TEXT("TMap count"), MapOut.Num(), MapIn.Num());

	for (const TPair<FString, int32>& Entry : MapIn)
	{
		const int32* Found = MapOut.Find(Entry.Key);
		TEST_REQUIRE_TRUE(TEXT("TMap key roundtrip"), Found != nullptr);
		TEST_ASSERT_EQUAL_INT(TEXT("TMap value roundtrip"), *Found, Entry.Value);
	}

	TSet<FName> SetIn = { FName(TEXT("alpha")), FName(TEXT("beta")), FName(TEXT("gamma")) };
	TSet<FName> SetOut;
	TEST_REQUIRE_TRUE(TEXT("TSet marshal"), MarshalRoundtrip<TSet<FName>>(SetIn, SetOut, Error));
	TEST_REQUIRE_EQUAL_INT(TEXT("TSet count"), SetOut.Num(), SetIn.Num());

	for (const FName& Entry : SetIn)
	{
		TEST_ASSERT_TRUE(TEXT("TSet element roundtrip"), SetOut.Contains(Entry));
	}
}

void UMTFOpMarshal_RefTypeRoundtrip::RunTest_Implementation(UModularTestSuite* Suite)
{
	FString Error;

	const TSubclassOf<UObject> SubclassIn = UObject::StaticClass();
	TSubclassOf<UObject> SubclassOut;
	TEST_REQUIRE_TRUE(TEXT("TSubclassOf marshal"), MarshalRoundtrip<TSubclassOf<UObject>>(SubclassIn, SubclassOut, Error));
	TEST_ASSERT_TRUE(TEXT("TSubclassOf value"), SubclassOut.Get() == SubclassIn.Get());

	const FSoftObjectPath SoftPathIn(TEXT("/Engine/Maps/Templates/Template_Default"));
	FSoftObjectPath SoftPathOut;
	TEST_REQUIRE_TRUE(TEXT("FSoftObjectPath marshal"), MarshalRoundtrip<FSoftObjectPath>(SoftPathIn, SoftPathOut, Error));
	TEST_ASSERT_EQUAL_STRING(TEXT("FSoftObjectPath value"), *SoftPathOut.ToString(), *SoftPathIn.ToString());
}

void UMTFOpMarshal_UStructDefaultRoundtrip::RunTest_Implementation(UModularTestSuite* Suite)
{
	FString Error;

	FMTFOpMarshal_DefaultStruct In;
	In.Number = 42;
	In.Text = TEXT("default-ustruct-probe");
	In.Numbers.Add(10);
	In.Numbers.Add(20);
	In.Numbers.Add(30);

	FMTFOpMarshal_DefaultStruct Out;
	TEST_REQUIRE_TRUE(TEXT("Default USTRUCT marshal"), MarshalRoundtrip<FMTFOpMarshal_DefaultStruct>(In, Out, Error));
	TEST_ASSERT_EQUAL_INT(TEXT("Default USTRUCT Number"), Out.Number, In.Number);
	TEST_ASSERT_EQUAL_STRING(TEXT("Default USTRUCT Text"), *Out.Text, *In.Text);
	TEST_REQUIRE_EQUAL_INT(TEXT("Default USTRUCT Numbers count"), Out.Numbers.Num(), In.Numbers.Num());

	for (int32 Index = 0; Index < In.Numbers.Num(); ++Index)
	{
		TEST_ASSERT_EQUAL_INT(TEXT("Default USTRUCT Numbers element"), Out.Numbers[Index], In.Numbers[Index]);
	}
}

void UMTFOpMarshal_UStructHandRolledRoundtrip::RunTest_Implementation(UModularTestSuite* Suite)
{
	FString Error;

	FMTFOpMarshal_HandRolledStruct In;
	In.First = 7;
	In.Second = TEXT("hand-rolled-probe");
	In.Third = 1.41421356;

	FMTFOpMarshal_HandRolledStruct Out;
	TEST_REQUIRE_TRUE(TEXT("HandRolled USTRUCT marshal"), MarshalRoundtrip<FMTFOpMarshal_HandRolledStruct>(In, Out, Error));
	TEST_ASSERT_EQUAL_INT(TEXT("HandRolled First"), Out.First, In.First);
	TEST_ASSERT_EQUAL_STRING(TEXT("HandRolled Second"), *Out.Second, *In.Second);
	TEST_ASSERT_TRUE(TEXT("HandRolled Third"), FMath::IsNearlyEqual(Out.Third, In.Third));
}

void UMTFOpMarshal_ArgsTupleRoundtrip::RunTest_Implementation(UModularTestSuite* Suite)
{
	TArray<uint8> Bytes;
	UE::MTF::Private::MarshalArgs(Bytes, int32(99), FString(TEXT("packed-args")), FVector(7.0, 8.0, 9.0));

	TTuple<int32, FString, FVector> Out;
	FString Error;
	TEST_REQUIRE_TRUE(TEXT("UnmarshalArgsTuple"), UE::MTF::Private::UnmarshalArgsTuple(Bytes, Out, Error));

	TEST_ASSERT_EQUAL_INT(TEXT("ArgsTuple int32"), Out.Get<0>(), 99);
	TEST_ASSERT_EQUAL_STRING(TEXT("ArgsTuple FString"), *Out.Get<1>(), TEXT("packed-args"));
	TEST_ASSERT_TRUE(TEXT("ArgsTuple FVector"), Out.Get<2>() == FVector(7.0, 8.0, 9.0));
}

void UMTFOpMarshal_ActorHandleRoundtrip::RunTest_Implementation(UModularTestSuite* Suite)
{
	FString Error;

	// NetID payload roundtrip deferred until NetID wire-up: minting a non-empty FNetIDVariant requires NetDriver context.
	FActorHandle In;
	In.RoleMask = EMTFRoleMask::Server;
	In.bHasServerActor = true;
	In.ServerActorPath = FSoftObjectPath(TEXT("/Engine/Maps/Templates/Template_Default.Template_Default:PersistentLevel.Probe"));

	FActorHandle Out;
	TEST_REQUIRE_TRUE(TEXT("FActorHandle marshal"), MarshalRoundtrip(In, Out, Error));
	TEST_ASSERT_TRUE(TEXT("FActorHandle RoleMask"), Out.RoleMask == In.RoleMask);
	TEST_ASSERT_TRUE(TEXT("FActorHandle bHasServerActor"), Out.bHasServerActor == In.bHasServerActor);
	TEST_ASSERT_EQUAL_STRING(TEXT("FActorHandle ServerActorPath"), *Out.ServerActorPath.ToString(), *In.ServerActorPath.ToString());
}

// Destination-reset behavior comes from T's load operator (TArray::Empty, FString::Empty,
// FSoftObjectPath::Reset), not from the marshal layer. Pre-populated outputs verify that.
void UMTFOpMarshal_EmptyContainerRoundtrip::RunTest_Implementation(UModularTestSuite* Suite)
{
	FString Error;

	const TArray<int32> EmptyArrayIn;
	TArray<int32> EmptyArrayOut;
	EmptyArrayOut.Add(99);
	TEST_REQUIRE_TRUE(TEXT("Empty TArray marshal"), MarshalRoundtrip<TArray<int32>>(EmptyArrayIn, EmptyArrayOut, Error));
	TEST_ASSERT_EQUAL_INT(TEXT("Empty TArray count"), EmptyArrayOut.Num(), 0);

	const FString EmptyStringIn;
	FString EmptyStringOut(TEXT("preset"));
	TEST_REQUIRE_TRUE(TEXT("Empty FString marshal"), MarshalRoundtrip<FString>(EmptyStringIn, EmptyStringOut, Error));
	TEST_ASSERT_TRUE(TEXT("Empty FString length"), EmptyStringOut.IsEmpty());

	const FSoftObjectPath EmptyPathIn;
	FSoftObjectPath EmptyPathOut(TEXT("/Engine/Maps/Templates/Template_Default"));
	TEST_REQUIRE_TRUE(TEXT("Default FSoftObjectPath marshal"), MarshalRoundtrip<FSoftObjectPath>(EmptyPathIn, EmptyPathOut, Error));
	TEST_ASSERT_TRUE(TEXT("Default FSoftObjectPath null"), EmptyPathOut.IsNull());
}

// Layer detects truncation only. Garbage bytes that happen to fit a type's binary footprint will
// decode silently as a value of that type with no IsError() flag. A future change must add per-op shape
// framing if drift detection is needed.
void UMTFOpMarshal_NegativePath::RunTest_Implementation(UModularTestSuite* Suite)
{
	TArray<uint8> Bytes;
	UE::MTF::Private::MarshalArgs(Bytes, int32(42), FString(TEXT("packed")));

	TTuple<int32, FString, FVector> Undersized;
	FString Error;
	const bool bUndersizedResult = UE::MTF::Private::UnmarshalArgsTuple(Bytes, Undersized, Error);
	TEST_ASSERT_FALSE(TEXT("UnmarshalArgsTuple rejects undersized stream"), bUndersizedResult);
	TEST_ASSERT_FALSE(TEXT("UnmarshalArgsTuple undersized error message"), Error.IsEmpty());

	TArray<uint8> Truncated;
	Truncated.Add(0xFF);
	int32 TruncatedOut = 0;
	FString TruncatedError;
	const bool bTruncatedResult = UE::MTF::Private::UnmarshalValue(Truncated, TruncatedOut, TruncatedError);
	TEST_ASSERT_FALSE(TEXT("UnmarshalValue rejects truncated bytes"), bTruncatedResult);
	TEST_ASSERT_FALSE(TEXT("UnmarshalValue truncated error message"), TruncatedError.IsEmpty());
}
