// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFBindableTypes.h"

#include "UAFTestVars.generated.h"

UENUM()
enum class EUAFTestEnum : uint8
{
	ValueA = 0,
	ValueB = 1,
	ValueC = 2,
};

UENUM(Flags)
enum class EUAFTestFlagsEnum : uint8
{
	None = 0,
	FlagA = 1 << 0,
	FlagB = 1 << 1,
	FlagC = 1 << 2,
};
ENUM_CLASS_FLAGS(EUAFTestFlagsEnum);

/** Old-style enum for TEnumAsByte / FByteProperty testing. */
UENUM()
namespace EUAFTestByteEnum
{
	enum Type : uint8
	{
		ByteA = 0,
		ByteB = 1,
		ByteC = 2,
	};
}

/** Enum with a wider-than-byte underlying type. */
UENUM()
enum class EUAFTestWideEnum : int32
{
	Negative = -1,
	Small = 3,
	Large = 70000,
};

/** Enum with an unsigned underlying type and a value above the signed range. */
UENUM()
enum class EUAFTestUnsignedEnum : uint16
{
	Small = 1,
	Large = 40000,
};

/** Struct holding a wide enum between guard fields. */
USTRUCT()
struct FUAFWideEnumStruct
{
	GENERATED_BODY()

	UPROPERTY()
	uint8 Before = 0;

	UPROPERTY()
	EUAFTestWideEnum EnumVal = EUAFTestWideEnum::Large;

	UPROPERTY()
	uint8 After = 0;
};

/** Struct with adjacent small fields for testing SubProperty overread safety. */
USTRUCT()
struct FUAFPackedByteStruct
{
	GENERATED_BODY()

	UPROPERTY()
	uint8 Val1 = 0;

	UPROPERTY()
	uint8 Val2 = 0;

	UPROPERTY()
	EUAFTestEnum EnumVal = EUAFTestEnum::ValueA;

	UPROPERTY()
	float FloatVal = 0.0f;
};

/** Struct whose first field shares a name with FAnimNextVariableReference, for FBindableStruct legacy text tests. */
USTRUCT()
struct FUAFNameFirstTestStruct
{
	GENERATED_BODY()

	UPROPERTY()
	FName Name;

	UPROPERTY()
	int32 Value = 0;
};

/** Nested struct for FBindableStruct SubProperty binding tests. */
USTRUCT()
struct FUAFNestedTestStruct
{
	GENERATED_BODY()

	UPROPERTY()
	FVector Vec = FVector::ZeroVector;

	UPROPERTY()
	FQuat Quat = FQuat::Identity;

	UPROPERTY()
	FTransform Transform = FTransform::Identity;
};

/**
 * Minimal USTRUCT used only in UAF LLT unit tests.
 * Provides a set of typed properties that cover the common resolved types
 * (bool, float, double, int32, FVector, FQuat) so that FBindableXxx runtime resolution
 * tests can exercise variable and sub-property binding against a live FUAFAssetInstance.
 */
USTRUCT()
struct FUAFTestVars
{
	GENERATED_BODY()

	UPROPERTY()
	bool bBool = false;

	UPROPERTY()
	float FloatVal = 0.0f;

	UPROPERTY()
	double DoubleVal = 0.0;

	UPROPERTY()
	int32 IntVal = 0;

	UPROPERTY()
	FVector VectorVar = FVector::ZeroVector;

	UPROPERTY()
	FQuat QuatVar = FQuat::Identity;

	UPROPERTY()
	FTransform TransformVar = FTransform::Identity;

	UPROPERTY()
	FUAFNestedTestStruct NestedVar;

	UPROPERTY()
	int64 Int64Val = 0;

	UPROPERTY()
	uint8 ByteVal = 0;

	UPROPERTY()
	FName NameVar;

	UPROPERTY()
	EUAFTestEnum EnumVar = EUAFTestEnum::ValueA;

	UPROPERTY()
	TEnumAsByte<EUAFTestByteEnum::Type> EnumAsByteVar = EUAFTestByteEnum::ByteA;

	UPROPERTY()
	TObjectPtr<UObject> ObjectVar = nullptr;

	UPROPERTY()
	FUAFPackedByteStruct PackedByteVar;
};

/** 10-property struct used by bulk-resolution performance benchmarks. */
USTRUCT()
struct FUAFPerfVars10
{
	GENERATED_BODY()

	// Float targets/sources for variable-binding benchmark
	UPROPERTY()
	float f0 = 0.f;

	UPROPERTY()
	float f1 = 0.f;

	UPROPERTY()
	float f2 = 0.f;

	UPROPERTY()
	float f3 = 0.f;

	UPROPERTY()
	float f4 = 0.f;

	UPROPERTY()
	float f5 = 0.f;

	UPROPERTY()
	float f6 = 0.f;

	UPROPERTY()
	float f7 = 0.f;

	UPROPERTY()
	float f8 = 0.f;

	UPROPERTY()
	float f9 = 0.f;

	// Vector sources for subproperty-binding benchmark (bind .X → f0..f9)
	UPROPERTY()
	FVector v0 = FVector::ZeroVector;

	UPROPERTY()
	FVector v1 = FVector::ZeroVector;

	UPROPERTY()
	FVector v2 = FVector::ZeroVector;

	UPROPERTY()
	FVector v3 = FVector::ZeroVector;

	UPROPERTY()
	FVector v4 = FVector::ZeroVector;

	UPROPERTY()
	FVector v5 = FVector::ZeroVector;

	UPROPERTY()
	FVector v6 = FVector::ZeroVector;

	UPROPERTY()
	FVector v7 = FVector::ZeroVector;

	UPROPERTY()
	FVector v8 = FVector::ZeroVector;

	UPROPERTY()
	FVector v9 = FVector::ZeroVector;

	// Bool sources for FBindableBool direct binding benchmark
	UPROPERTY()
	bool bBool0 = false;

	UPROPERTY()
	bool bBool1 = false;

	UPROPERTY()
	bool bBool2 = false;

	UPROPERTY()
	bool bBool3 = false;

	UPROPERTY()
	bool bBool4 = false;

	UPROPERTY()
	bool bBool5 = false;

	UPROPERTY()
	bool bBool6 = false;

	UPROPERTY()
	bool bBool7 = false;

	UPROPERTY()
	bool bBool8 = false;

	UPROPERTY()
	bool bBool9 = false;

	// Double sources for FBindableDouble direct binding benchmark
	UPROPERTY()
	double d0 = 0.0;

	UPROPERTY()
	double d1 = 0.0;

	UPROPERTY()
	double d2 = 0.0;

	UPROPERTY()
	double d3 = 0.0;

	UPROPERTY()
	double d4 = 0.0;

	UPROPERTY()
	double d5 = 0.0;

	UPROPERTY()
	double d6 = 0.0;

	UPROPERTY()
	double d7 = 0.0;

	UPROPERTY()
	double d8 = 0.0;

	UPROPERTY()
	double d9 = 0.0;

	// Int32 sources for FBindableInt32 direct binding benchmark
	UPROPERTY()
	int32 i0 = 0;

	UPROPERTY()
	int32 i1 = 0;

	UPROPERTY()
	int32 i2 = 0;

	UPROPERTY()
	int32 i3 = 0;

	UPROPERTY()
	int32 i4 = 0;

	UPROPERTY()
	int32 i5 = 0;

	UPROPERTY()
	int32 i6 = 0;

	UPROPERTY()
	int32 i7 = 0;

	UPROPERTY()
	int32 i8 = 0;

	UPROPERTY()
	int32 i9 = 0;

	// Int64 sources for FBindableInt64 direct binding benchmark
	UPROPERTY()
	int64 l0 = 0;

	UPROPERTY()
	int64 l1 = 0;

	UPROPERTY()
	int64 l2 = 0;

	UPROPERTY()
	int64 l3 = 0;

	UPROPERTY()
	int64 l4 = 0;

	UPROPERTY()
	int64 l5 = 0;

	UPROPERTY()
	int64 l6 = 0;

	UPROPERTY()
	int64 l7 = 0;

	UPROPERTY()
	int64 l8 = 0;

	UPROPERTY()
	int64 l9 = 0;

	// Byte sources for FBindableByte direct binding benchmark
	UPROPERTY()
	uint8 u0 = 0;

	UPROPERTY()
	uint8 u1 = 0;

	UPROPERTY()
	uint8 u2 = 0;

	UPROPERTY()
	uint8 u3 = 0;

	UPROPERTY()
	uint8 u4 = 0;

	UPROPERTY()
	uint8 u5 = 0;

	UPROPERTY()
	uint8 u6 = 0;

	UPROPERTY()
	uint8 u7 = 0;

	UPROPERTY()
	uint8 u8 = 0;

	UPROPERTY()
	uint8 u9 = 0;

	// FName sources for FBindableName direct binding benchmark
	UPROPERTY()
	FName nm0;

	UPROPERTY()
	FName nm1;

	UPROPERTY()
	FName nm2;

	UPROPERTY()
	FName nm3;

	UPROPERTY()
	FName nm4;

	UPROPERTY()
	FName nm5;

	UPROPERTY()
	FName nm6;

	UPROPERTY()
	FName nm7;

	UPROPERTY()
	FName nm8;

	UPROPERTY()
	FName nm9;

	// Enum sources for FBindableEnum direct binding benchmark
	UPROPERTY()
	EUAFTestEnum en0 = EUAFTestEnum::ValueA;

	UPROPERTY()
	EUAFTestEnum en1 = EUAFTestEnum::ValueA;

	UPROPERTY()
	EUAFTestEnum en2 = EUAFTestEnum::ValueA;

	UPROPERTY()
	EUAFTestEnum en3 = EUAFTestEnum::ValueA;

	UPROPERTY()
	EUAFTestEnum en4 = EUAFTestEnum::ValueA;

	UPROPERTY()
	EUAFTestEnum en5 = EUAFTestEnum::ValueA;

	UPROPERTY()
	EUAFTestEnum en6 = EUAFTestEnum::ValueA;

	UPROPERTY()
	EUAFTestEnum en7 = EUAFTestEnum::ValueA;

	UPROPERTY()
	EUAFTestEnum en8 = EUAFTestEnum::ValueA;

	UPROPERTY()
	EUAFTestEnum en9 = EUAFTestEnum::ValueA;

	// Quat sources for FBindableQuat direct binding benchmark
	UPROPERTY()
	FQuat q0 = FQuat::Identity;

	UPROPERTY()
	FQuat q1 = FQuat::Identity;

	UPROPERTY()
	FQuat q2 = FQuat::Identity;

	UPROPERTY()
	FQuat q3 = FQuat::Identity;

	UPROPERTY()
	FQuat q4 = FQuat::Identity;

	UPROPERTY()
	FQuat q5 = FQuat::Identity;

	UPROPERTY()
	FQuat q6 = FQuat::Identity;

	UPROPERTY()
	FQuat q7 = FQuat::Identity;

	UPROPERTY()
	FQuat q8 = FQuat::Identity;

	UPROPERTY()
	FQuat q9 = FQuat::Identity;

	// FUAFNestedTestStruct sources for FBindableVector sub-property benchmark (bind .Vec)
	UPROPERTY()
	FUAFNestedTestStruct ns0;

	UPROPERTY()
	FUAFNestedTestStruct ns1;

	UPROPERTY()
	FUAFNestedTestStruct ns2;

	UPROPERTY()
	FUAFNestedTestStruct ns3;

	UPROPERTY()
	FUAFNestedTestStruct ns4;

	UPROPERTY()
	FUAFNestedTestStruct ns5;

	UPROPERTY()
	FUAFNestedTestStruct ns6;

	UPROPERTY()
	FUAFNestedTestStruct ns7;

	UPROPERTY()
	FUAFNestedTestStruct ns8;

	UPROPERTY()
	FUAFNestedTestStruct ns9;
};

// ---------------------------------------------------------------------------
// SerializeFromMismatchedTag — test structs
// ---------------------------------------------------------------------------

/** Old-format struct with plain value types. Property names must match the new-format struct. */
USTRUCT()
struct FUAFBindableMismatchOldFormat
{
    GENERATED_BODY()

    UPROPERTY()
    bool bBoolVal = true;

    UPROPERTY()
    float FloatVal = 42.5f;

    UPROPERTY()
    double DoubleVal = 3.14;

    UPROPERTY()
    int32 Int32Val = 123;

    UPROPERTY()
    int64 Int64Val = 9876543210LL;

    UPROPERTY()
    uint8 ByteVal = 7;

    UPROPERTY()
    FName NameVal = TEXT("TestName");

    UPROPERTY()
    FVector VectorVal = FVector(1.0, 2.0, 3.0);

    UPROPERTY()
    FQuat QuatVal = FQuat(0.0, 0.0, 0.707, 0.707);

    UPROPERTY()
    FTransform TransformVal = FTransform(FQuat::Identity, FVector(10.0, 20.0, 30.0));

    UPROPERTY()
    EUAFTestEnum EnumVal = EUAFTestEnum::ValueB;

    UPROPERTY()
    FUAFNestedTestStruct StructVal;

    UPROPERTY()
    TObjectPtr<UObject> ObjectVal = nullptr;
        
	UPROPERTY()
	TEnumAsByte<EUAFTestByteEnum::Type> ByteEnumVal = EUAFTestByteEnum::ByteB;
};

/** New-format struct — FBindableXxx types with matching property names. */
USTRUCT()
struct FUAFBindableMismatchNewFormat
{
    GENERATED_BODY()

    UPROPERTY()
    FBindableBool bBoolVal;

    UPROPERTY()
    FBindableFloat FloatVal;

    UPROPERTY()
    FBindableDouble DoubleVal;

    UPROPERTY()
    FBindableInt32 Int32Val;

    UPROPERTY()
    FBindableInt64 Int64Val;

    UPROPERTY()
    FBindableByte ByteVal;

    UPROPERTY()
    FBindableName NameVal;

    UPROPERTY()
    FBindableVector VectorVal;

    UPROPERTY()
    FBindableQuat QuatVal;

    UPROPERTY()
    FBindableTransform TransformVal;

    UPROPERTY()
    FBindableEnum EnumVal;

    UPROPERTY()
    FBindableStruct StructVal;

    UPROPERTY()
    FBindableObject ObjectVal;

	UPROPERTY()
	FBindableEnum ByteEnumVal;
};

/** Incompatible old-format struct — property types that should NOT convert successfully.
 *  e.g. float → FBindableStruct, int32 → FBindableObject. */
USTRUCT()
struct FUAFBindableMismatchIncompatible
{
    GENERATED_BODY()

    UPROPERTY()
    float StructVal = 99.f;

    UPROPERTY()
    int32 ObjectVal = 42;

    UPROPERTY()
    bool EnumVal = true;
};

// ---------------------------------------------------------------------------
// SerializeFromMismatchedTag — LWC precision variant test structs
// ---------------------------------------------------------------------------

/** Old-format struct with explicit float-precision math types (LWC off). */
USTRUCT()
struct FUAFBindableMismatchLWCFloat
{
    GENERATED_BODY()

    UPROPERTY()
    FVector3f VectorVal = FVector3f(1.0f, 2.0f, 3.0f);

    UPROPERTY()
    FQuat4f QuatVal = FQuat4f(0.0f, 0.0f, 0.707f, 0.707f);

    UPROPERTY()
    FTransform3f TransformVal = FTransform3f(FQuat4f::Identity, FVector3f(10.0f, 20.0f, 30.0f));
};

/** Old-format struct with explicit double-precision math types (LWC on). */
USTRUCT()
struct FUAFBindableMismatchLWCDouble
{
    GENERATED_BODY()

    UPROPERTY()
    FVector3d VectorVal = FVector3d(1.0, 2.0, 3.0);

    UPROPERTY()
    FQuat4d QuatVal = FQuat4d(0.0, 0.0, 0.707, 0.707);

    UPROPERTY()
    FTransform3d TransformVal = FTransform3d(FQuat4d::Identity, FVector3d(10.0, 20.0, 30.0));
};

/** New-format struct with bindable math types — matching property names for LWC tests. */
USTRUCT()
struct FUAFBindableMismatchLWCNewFormat
{
    GENERATED_BODY()

    UPROPERTY()
    FBindableVector VectorVal;

    UPROPERTY()
    FBindableQuat QuatVal;

    UPROPERTY()
    FBindableTransform TransformVal;
};
