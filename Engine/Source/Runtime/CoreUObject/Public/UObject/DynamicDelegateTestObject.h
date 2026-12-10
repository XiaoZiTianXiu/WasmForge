// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_TESTS

#include "UObject/Object.h"
#include "UObject/ScriptMacros.h"

#include "DynamicDelegateTestObject.generated.h"

USTRUCT()
struct FTestPayloadStruct
{
	GENERATED_BODY()

	UPROPERTY()
	int32 X = 0;

	UPROPERTY()
	int32 Y = 0;

	UPROPERTY()
	int32 Z = 0;

	bool operator==(const FTestPayloadStruct&) const = default;
};

UENUM()
enum class ETestScopedEnum : uint8
{
	Value1,
	Value2
};

UENUM()
namespace ETestUnscopedEnum
{
	enum Type : int
	{
		E1,
		E2
	};
}

// For each reflected type T below, this header declares a flat trio of
// delegate types per the test plan:
//   - retval:           T Func()
//   - single in:        void Func(T Val)
//   - sandwich in:      void Func(uint8 First, T Val, FString Str)
//   - single out:       void Func(T& Val)
//   - sandwich out:     void Func(uint8 First, T& Val, FString Str)
// The retval shape has unicast only (multicast can't have a retval). All other
// shapes have unicast + multicast variants. Out variants are skipped for types
// UHT does not allow as out-params (raw UObject*, const UObject*) — those slots
// are commented out in their type's section.
//
// Naming: F<TestDD|TestDMD><Ret|In|InSandwich|Out|OutSandwich><TypeToken>
// where TypeToken is one of:
//   Int16, Byte, Int64, Bool, Float, Double, Str, Name, Text, Vector, Struct,
//   ScopedEnum, UnscopedEnum, IntArray, IntSet, OptionalInt, RawObjPtr,
//   TestObjPtr, WeakObjPtr, SoftClassPtr.

// ---- Int16 ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (int16, FTestDDRetInt16);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInInt16,           int16, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInInt16,          int16, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichInt16,   uint8, First, int16, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichInt16,  uint8, First, int16, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutInt16,          int16&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutInt16,         int16&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichInt16,  uint8, First, int16&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichInt16, uint8, First, int16&, Val, FString, Str);

// ---- Byte (uint8) ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (uint8, FTestDDRetByte);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInByte,           uint8, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInByte,          uint8, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichByte,   uint8, First, uint8, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichByte,  uint8, First, uint8, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutByte,          uint8&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutByte,         uint8&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichByte,  uint8, First, uint8&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichByte, uint8, First, uint8&, Val, FString, Str);

// ---- Int64 ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (int64, FTestDDRetInt64);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInInt64,           int64, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInInt64,          int64, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichInt64,   uint8, First, int64, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichInt64,  uint8, First, int64, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutInt64,          int64&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutInt64,         int64&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichInt64,  uint8, First, int64&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichInt64, uint8, First, int64&, Val, FString, Str);

// ---- Bool ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (bool, FTestDDRetBool);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInBool,           bool, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInBool,          bool, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichBool,   uint8, First, bool, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichBool,  uint8, First, bool, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutBool,          bool&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutBool,         bool&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichBool,  uint8, First, bool&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichBool, uint8, First, bool&, Val, FString, Str);

// ---- Float ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (float, FTestDDRetFloat);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInFloat,           float, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInFloat,          float, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichFloat,   uint8, First, float, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichFloat,  uint8, First, float, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutFloat,          float&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutFloat,         float&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichFloat,  uint8, First, float&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichFloat, uint8, First, float&, Val, FString, Str);

// ---- Double ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (double, FTestDDRetDouble);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInDouble,           double, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInDouble,          double, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichDouble,   uint8, First, double, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichDouble,  uint8, First, double, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutDouble,          double&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutDouble,         double&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichDouble,  uint8, First, double&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichDouble, uint8, First, double&, Val, FString, Str);

// ---- Str (FString) ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (FString, FTestDDRetStr);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInStr,           FString, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInStr,          FString, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichStr,   uint8, First, FString, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichStr,  uint8, First, FString, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutStr,          FString&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutStr,         FString&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichStr,  uint8, First, FString&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichStr, uint8, First, FString&, Val, FString, Str);

// ---- Name (FName) ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (FName, FTestDDRetName);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInName,           FName, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInName,          FName, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichName,   uint8, First, FName, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichName,  uint8, First, FName, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutName,          FName&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutName,         FName&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichName,  uint8, First, FName&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichName, uint8, First, FName&, Val, FString, Str);

// ---- Text (FText) ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (FText, FTestDDRetText);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInText,           FText, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInText,          FText, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichText,   uint8, First, FText, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichText,  uint8, First, FText, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutText,          FText&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutText,         FText&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichText,  uint8, First, FText&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichText, uint8, First, FText&, Val, FString, Str);

// ---- Vector (FVector) ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (FVector, FTestDDRetVector);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInVector,           FVector, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInVector,          FVector, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichVector,   uint8, First, FVector, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichVector,  uint8, First, FVector, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutVector,          FVector&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutVector,         FVector&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichVector,  uint8, First, FVector&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichVector, uint8, First, FVector&, Val, FString, Str);

// ---- Struct (FTestPayloadStruct) ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (FTestPayloadStruct, FTestDDRetStruct);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInStruct,           FTestPayloadStruct, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInStruct,          FTestPayloadStruct, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichStruct,   uint8, First, FTestPayloadStruct, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichStruct,  uint8, First, FTestPayloadStruct, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutStruct,          FTestPayloadStruct&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutStruct,         FTestPayloadStruct&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichStruct,  uint8, First, FTestPayloadStruct&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichStruct, uint8, First, FTestPayloadStruct&, Val, FString, Str);

// ---- ScopedEnum (ETestScopedEnum) ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (ETestScopedEnum, FTestDDRetScopedEnum);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInScopedEnum,           ETestScopedEnum, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInScopedEnum,          ETestScopedEnum, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichScopedEnum,   uint8, First, ETestScopedEnum, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichScopedEnum,  uint8, First, ETestScopedEnum, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutScopedEnum,          ETestScopedEnum&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutScopedEnum,         ETestScopedEnum&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichScopedEnum,  uint8, First, ETestScopedEnum&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichScopedEnum, uint8, First, ETestScopedEnum&, Val, FString, Str);

// ---- UnscopedEnum (ETestUnscopedEnum::Type) ----
// Out-param requires TEnumAsByte<> wrapper per UHT.
DECLARE_DYNAMIC_DELEGATE_RetVal               (ETestUnscopedEnum::Type, FTestDDRetUnscopedEnum);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInUnscopedEnum,           ETestUnscopedEnum::Type, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInUnscopedEnum,          ETestUnscopedEnum::Type, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichUnscopedEnum,   uint8, First, ETestUnscopedEnum::Type, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichUnscopedEnum,  uint8, First, ETestUnscopedEnum::Type, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutUnscopedEnum,          TEnumAsByte<ETestUnscopedEnum::Type>&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutUnscopedEnum,         TEnumAsByte<ETestUnscopedEnum::Type>&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichUnscopedEnum,  uint8, First, TEnumAsByte<ETestUnscopedEnum::Type>&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichUnscopedEnum, uint8, First, TEnumAsByte<ETestUnscopedEnum::Type>&, Val, FString, Str);

// ---- IntArray (TArray<int32>) ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (TArray<int32>, FTestDDRetIntArray);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInIntArray,           TArray<int32>, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInIntArray,          TArray<int32>, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichIntArray,   uint8, First, TArray<int32>, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichIntArray,  uint8, First, TArray<int32>, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutIntArray,          TArray<int32>&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutIntArray,         TArray<int32>&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichIntArray,  uint8, First, TArray<int32>&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichIntArray, uint8, First, TArray<int32>&, Val, FString, Str);

// ---- IntSet (TSet<int32>) ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (TSet<int32>, FTestDDRetIntSet);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInIntSet,           TSet<int32>, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInIntSet,          TSet<int32>, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichIntSet,   uint8, First, TSet<int32>, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichIntSet,  uint8, First, TSet<int32>, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutIntSet,          TSet<int32>&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutIntSet,         TSet<int32>&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichIntSet,  uint8, First, TSet<int32>&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichIntSet, uint8, First, TSet<int32>&, Val, FString, Str);

// ---- OptionalInt (TOptional<int32>) ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (TOptional<int32>, FTestDDRetOptionalInt);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInOptionalInt,           TOptional<int32>, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInOptionalInt,          TOptional<int32>, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichOptionalInt,   uint8, First, TOptional<int32>, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichOptionalInt,  uint8, First, TOptional<int32>, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutOptionalInt,          TOptional<int32>&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutOptionalInt,         TOptional<int32>&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichOptionalInt,  uint8, First, TOptional<int32>&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichOptionalInt, uint8, First, TOptional<int32>&, Val, FString, Str);

// ---- RawObjPtr (UObject*) ----
// UHT does not support pointer out-params; out variants are omitted.
DECLARE_DYNAMIC_DELEGATE_RetVal               (UObject*, FTestDDRetRawObjPtr);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInRawObjPtr,           UObject*, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInRawObjPtr,          UObject*, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichRawObjPtr,   uint8, First, UObject*, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichRawObjPtr,  uint8, First, UObject*, Val, FString, Str);

// ---- TestObjPtr (const UDynamicDelegateTestObject*) ----
// UHT does not support pointer out-params; out variants are omitted.
DECLARE_DYNAMIC_DELEGATE_RetVal               (const UDynamicDelegateTestObject*, FTestDDRetTestObjPtr);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInTestObjPtr,           const UDynamicDelegateTestObject*, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInTestObjPtr,          const UDynamicDelegateTestObject*, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichTestObjPtr,   uint8, First, const UDynamicDelegateTestObject*, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichTestObjPtr,  uint8, First, const UDynamicDelegateTestObject*, Val, FString, Str);

// ---- WeakObjPtr (TWeakObjectPtr<UDynamicDelegateTestObject>) ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (TWeakObjectPtr<UDynamicDelegateTestObject>, FTestDDRetWeakObjPtr);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInWeakObjPtr,           TWeakObjectPtr<UDynamicDelegateTestObject>, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInWeakObjPtr,          TWeakObjectPtr<UDynamicDelegateTestObject>, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichWeakObjPtr,   uint8, First, TWeakObjectPtr<UDynamicDelegateTestObject>, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichWeakObjPtr,  uint8, First, TWeakObjectPtr<UDynamicDelegateTestObject>, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutWeakObjPtr,          TWeakObjectPtr<UDynamicDelegateTestObject>&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutWeakObjPtr,         TWeakObjectPtr<UDynamicDelegateTestObject>&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichWeakObjPtr,  uint8, First, TWeakObjectPtr<UDynamicDelegateTestObject>&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichWeakObjPtr, uint8, First, TWeakObjectPtr<UDynamicDelegateTestObject>&, Val, FString, Str);

// ---- SoftClassPtr (TSoftClassPtr<UObject>) ----
DECLARE_DYNAMIC_DELEGATE_RetVal               (TSoftClassPtr<UObject>, FTestDDRetSoftClassPtr);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDInSoftClassPtr,           TSoftClassPtr<UObject>, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDInSoftClassPtr,          TSoftClassPtr<UObject>, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDInSandwichSoftClassPtr,   uint8, First, TSoftClassPtr<UObject>, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDInSandwichSoftClassPtr,  uint8, First, TSoftClassPtr<UObject>, Val, FString, Str);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDOutSoftClassPtr,          TSoftClassPtr<UObject>&, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDOutSoftClassPtr,         TSoftClassPtr<UObject>&, Val);
DECLARE_DYNAMIC_DELEGATE_ThreeParams          (FTestDDOutSandwichSoftClassPtr,  uint8, First, TSoftClassPtr<UObject>&, Val, FString, Str);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FTestDMDOutSandwichSoftClassPtr, uint8, First, TSoftClassPtr<UObject>&, Val, FString, Str);

// Shape-only delegates used as bind targets for payload tests. Together with
// the sandwich delegates above they cover every split point of the
// FuncInSandwich<T>(uint8, T, FString) signature: () / (uint8) / (uint8, T) /
// (uint8, T, FString) at the delegate signature, with the missing tail filled
// in via payload args at bind time.
DECLARE_DYNAMIC_DELEGATE                      (FTestDDPayload0);
DECLARE_DYNAMIC_MULTICAST_DELEGATE            (FTestDMDPayload0);
DECLARE_DYNAMIC_DELEGATE_OneParam             (FTestDDPayload1,             uint8, First);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam   (FTestDMDPayload1,            uint8, First);

DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2Int16,        uint8, First, int16, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2Int16,       uint8, First, int16, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2Byte,         uint8, First, uint8, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2Byte,        uint8, First, uint8, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2Int64,        uint8, First, int64, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2Int64,       uint8, First, int64, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2Bool,         uint8, First, bool, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2Bool,        uint8, First, bool, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2Float,        uint8, First, float, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2Float,       uint8, First, float, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2Double,       uint8, First, double, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2Double,      uint8, First, double, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2Str,          uint8, First, FString, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2Str,         uint8, First, FString, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2Name,         uint8, First, FName, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2Name,        uint8, First, FName, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2Text,         uint8, First, FText, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2Text,        uint8, First, FText, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2Vector,       uint8, First, FVector, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2Vector,      uint8, First, FVector, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2Struct,       uint8, First, FTestPayloadStruct, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2Struct,      uint8, First, FTestPayloadStruct, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2ScopedEnum,   uint8, First, ETestScopedEnum, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2ScopedEnum,  uint8, First, ETestScopedEnum, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2UnscopedEnum, uint8, First, ETestUnscopedEnum::Type, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2UnscopedEnum,uint8, First, ETestUnscopedEnum::Type, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2IntArray,     uint8, First, TArray<int32>, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2IntArray,    uint8, First, TArray<int32>, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2IntSet,       uint8, First, TSet<int32>, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2IntSet,      uint8, First, TSet<int32>, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2OptionalInt,  uint8, First, TOptional<int32>, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2OptionalInt, uint8, First, TOptional<int32>, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2RawObjPtr,    uint8, First, UObject*, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2RawObjPtr,   uint8, First, UObject*, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2TestObjPtr,   uint8, First, const UDynamicDelegateTestObject*, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2TestObjPtr,  uint8, First, const UDynamicDelegateTestObject*, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2WeakObjPtr,   uint8, First, TWeakObjectPtr<UDynamicDelegateTestObject>, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2WeakObjPtr,  uint8, First, TWeakObjectPtr<UDynamicDelegateTestObject>, Val);
DECLARE_DYNAMIC_DELEGATE_TwoParams            (FTestDDPayload2SoftClassPtr, uint8, First, TSoftClassPtr<UObject>, Val);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams  (FTestDMDPayload2SoftClassPtr,uint8, First, TSoftClassPtr<UObject>, Val);

// Dynamic delegates used as carriers for migration-path tests (Step 3b CL 2).
// FTestDynamicDelegateMigration is the canonical (int32 Int) carrier — used by every per-type
// scenario whose delegate signature has an int prefix and a T tail bound as payload.
// FTestDynamicDelegateMigrationNoArg is a zero-param carrier used by the full-signature
// reorder scenario (test 4) and the loaded-shorter-than-target scenario (test 8), both of
// which need the *entire* function signature in the payload.
DECLARE_DYNAMIC_DELEGATE         (FTestDynamicDelegateMigrationNoArg);
DECLARE_DYNAMIC_DELEGATE_OneParam(FTestDynamicDelegateMigration, int32, Int);

UCLASS()
class UDynamicDelegateTestObject : public UObject
{
	GENERATED_BODY()

public:
	UDynamicDelegateTestObject();

	// ---- Int16 ----
	UFUNCTION() int16 FuncRetInt16();
	UFUNCTION() int16 ConstFuncRetInt16() const;
	UFUNCTION() void  FuncInInt16(int16 Val);
	UFUNCTION() void  ConstFuncInInt16(int16 Val) const;
	UFUNCTION() void  FuncInSandwichInt16(uint8 First, int16 Val, FString Str);
	UFUNCTION() void  ConstFuncInSandwichInt16(uint8 First, int16 Val, FString Str) const;
	UFUNCTION() void  FuncOutInt16(int16& Val);
	UFUNCTION() void  ConstFuncOutInt16(int16& Val) const;
	UFUNCTION() void  FuncOutSandwichInt16(uint8 First, int16& Val, FString Str);
	UFUNCTION() void  ConstFuncOutSandwichInt16(uint8 First, int16& Val, FString Str) const;

	// ---- Byte ----
	UFUNCTION() uint8 FuncRetByte();
	UFUNCTION() uint8 ConstFuncRetByte() const;
	UFUNCTION() void  FuncInByte(uint8 Val);
	UFUNCTION() void  ConstFuncInByte(uint8 Val) const;
	UFUNCTION() void  FuncInSandwichByte(uint8 First, uint8 Val, FString Str);
	UFUNCTION() void  ConstFuncInSandwichByte(uint8 First, uint8 Val, FString Str) const;
	UFUNCTION() void  FuncOutByte(uint8& Val);
	UFUNCTION() void  ConstFuncOutByte(uint8& Val) const;
	UFUNCTION() void  FuncOutSandwichByte(uint8 First, uint8& Val, FString Str);
	UFUNCTION() void  ConstFuncOutSandwichByte(uint8 First, uint8& Val, FString Str) const;

	// ---- Int64 ----
	UFUNCTION() int64 FuncRetInt64();
	UFUNCTION() int64 ConstFuncRetInt64() const;
	UFUNCTION() void  FuncInInt64(int64 Val);
	UFUNCTION() void  ConstFuncInInt64(int64 Val) const;
	UFUNCTION() void  FuncInSandwichInt64(uint8 First, int64 Val, FString Str);
	UFUNCTION() void  ConstFuncInSandwichInt64(uint8 First, int64 Val, FString Str) const;
	UFUNCTION() void  FuncOutInt64(int64& Val);
	UFUNCTION() void  ConstFuncOutInt64(int64& Val) const;
	UFUNCTION() void  FuncOutSandwichInt64(uint8 First, int64& Val, FString Str);
	UFUNCTION() void  ConstFuncOutSandwichInt64(uint8 First, int64& Val, FString Str) const;

	// ---- Bool ----
	UFUNCTION() bool FuncRetBool();
	UFUNCTION() bool ConstFuncRetBool() const;
	UFUNCTION() void FuncInBool(bool Val);
	UFUNCTION() void ConstFuncInBool(bool Val) const;
	UFUNCTION() void FuncInSandwichBool(uint8 First, bool Val, FString Str);
	UFUNCTION() void ConstFuncInSandwichBool(uint8 First, bool Val, FString Str) const;
	UFUNCTION() void FuncOutBool(bool& Val);
	UFUNCTION() void ConstFuncOutBool(bool& Val) const;
	UFUNCTION() void FuncOutSandwichBool(uint8 First, bool& Val, FString Str);
	UFUNCTION() void ConstFuncOutSandwichBool(uint8 First, bool& Val, FString Str) const;

	// ---- Float ----
	UFUNCTION() float FuncRetFloat();
	UFUNCTION() float ConstFuncRetFloat() const;
	UFUNCTION() void  FuncInFloat(float Val);
	UFUNCTION() void  ConstFuncInFloat(float Val) const;
	UFUNCTION() void  FuncInSandwichFloat(uint8 First, float Val, FString Str);
	UFUNCTION() void  ConstFuncInSandwichFloat(uint8 First, float Val, FString Str) const;
	UFUNCTION() void  FuncOutFloat(float& Val);
	UFUNCTION() void  ConstFuncOutFloat(float& Val) const;
	UFUNCTION() void  FuncOutSandwichFloat(uint8 First, float& Val, FString Str);
	UFUNCTION() void  ConstFuncOutSandwichFloat(uint8 First, float& Val, FString Str) const;

	// ---- Double ----
	UFUNCTION() double FuncRetDouble();
	UFUNCTION() double ConstFuncRetDouble() const;
	UFUNCTION() void   FuncInDouble(double Val);
	UFUNCTION() void   ConstFuncInDouble(double Val) const;
	UFUNCTION() void   FuncInSandwichDouble(uint8 First, double Val, FString Str);
	UFUNCTION() void   ConstFuncInSandwichDouble(uint8 First, double Val, FString Str) const;
	UFUNCTION() void   FuncOutDouble(double& Val);
	UFUNCTION() void   ConstFuncOutDouble(double& Val) const;
	UFUNCTION() void   FuncOutSandwichDouble(uint8 First, double& Val, FString Str);
	UFUNCTION() void   ConstFuncOutSandwichDouble(uint8 First, double& Val, FString Str) const;

	// ---- Str ----
	UFUNCTION() FString FuncRetStr();
	UFUNCTION() FString ConstFuncRetStr() const;
	UFUNCTION() void    FuncInStr(FString Val);
	UFUNCTION() void    ConstFuncInStr(FString Val) const;
	UFUNCTION() void    FuncInSandwichStr(uint8 First, FString Val, FString Str);
	UFUNCTION() void    ConstFuncInSandwichStr(uint8 First, FString Val, FString Str) const;
	UFUNCTION() void    FuncOutStr(FString& Val);
	UFUNCTION() void    ConstFuncOutStr(FString& Val) const;
	UFUNCTION() void    FuncOutSandwichStr(uint8 First, FString& Val, FString Str);
	UFUNCTION() void    ConstFuncOutSandwichStr(uint8 First, FString& Val, FString Str) const;

	// ---- Name ----
	UFUNCTION() FName FuncRetName();
	UFUNCTION() FName ConstFuncRetName() const;
	UFUNCTION() void  FuncInName(FName Val);
	UFUNCTION() void  ConstFuncInName(FName Val) const;
	UFUNCTION() void  FuncInSandwichName(uint8 First, FName Val, FString Str);
	UFUNCTION() void  ConstFuncInSandwichName(uint8 First, FName Val, FString Str) const;
	UFUNCTION() void  FuncOutName(FName& Val);
	UFUNCTION() void  ConstFuncOutName(FName& Val) const;
	UFUNCTION() void  FuncOutSandwichName(uint8 First, FName& Val, FString Str);
	UFUNCTION() void  ConstFuncOutSandwichName(uint8 First, FName& Val, FString Str) const;

	// ---- Text ----
	UFUNCTION() FText FuncRetText();
	UFUNCTION() FText ConstFuncRetText() const;
	UFUNCTION() void  FuncInText(FText Val);
	UFUNCTION() void  ConstFuncInText(FText Val) const;
	UFUNCTION() void  FuncInSandwichText(uint8 First, FText Val, FString Str);
	UFUNCTION() void  ConstFuncInSandwichText(uint8 First, FText Val, FString Str) const;
	UFUNCTION() void  FuncOutText(FText& Val);
	UFUNCTION() void  ConstFuncOutText(FText& Val) const;
	UFUNCTION() void  FuncOutSandwichText(uint8 First, FText& Val, FString Str);
	UFUNCTION() void  ConstFuncOutSandwichText(uint8 First, FText& Val, FString Str) const;

	// ---- Vector ----
	UFUNCTION() FVector FuncRetVector();
	UFUNCTION() FVector ConstFuncRetVector() const;
	UFUNCTION() void    FuncInVector(FVector Val);
	UFUNCTION() void    ConstFuncInVector(FVector Val) const;
	UFUNCTION() void    FuncInSandwichVector(uint8 First, FVector Val, FString Str);
	UFUNCTION() void    ConstFuncInSandwichVector(uint8 First, FVector Val, FString Str) const;
	UFUNCTION() void    FuncOutVector(FVector& Val);
	UFUNCTION() void    ConstFuncOutVector(FVector& Val) const;
	UFUNCTION() void    FuncOutSandwichVector(uint8 First, FVector& Val, FString Str);
	UFUNCTION() void    ConstFuncOutSandwichVector(uint8 First, FVector& Val, FString Str) const;

	// ---- Struct ----
	UFUNCTION() FTestPayloadStruct FuncRetStruct();
	UFUNCTION() FTestPayloadStruct ConstFuncRetStruct() const;
	UFUNCTION() void               FuncInStruct(FTestPayloadStruct Val);
	UFUNCTION() void               ConstFuncInStruct(FTestPayloadStruct Val) const;
	UFUNCTION() void               FuncInSandwichStruct(uint8 First, FTestPayloadStruct Val, FString Str);
	UFUNCTION() void               ConstFuncInSandwichStruct(uint8 First, FTestPayloadStruct Val, FString Str) const;
	UFUNCTION() void               FuncOutStruct(FTestPayloadStruct& Val);
	UFUNCTION() void               ConstFuncOutStruct(FTestPayloadStruct& Val) const;
	UFUNCTION() void               FuncOutSandwichStruct(uint8 First, FTestPayloadStruct& Val, FString Str);
	UFUNCTION() void               ConstFuncOutSandwichStruct(uint8 First, FTestPayloadStruct& Val, FString Str) const;

	// ---- ScopedEnum ----
	UFUNCTION() ETestScopedEnum FuncRetScopedEnum();
	UFUNCTION() ETestScopedEnum ConstFuncRetScopedEnum() const;
	UFUNCTION() void            FuncInScopedEnum(ETestScopedEnum Val);
	UFUNCTION() void            ConstFuncInScopedEnum(ETestScopedEnum Val) const;
	UFUNCTION() void            FuncInSandwichScopedEnum(uint8 First, ETestScopedEnum Val, FString Str);
	UFUNCTION() void            ConstFuncInSandwichScopedEnum(uint8 First, ETestScopedEnum Val, FString Str) const;
	UFUNCTION() void            FuncOutScopedEnum(ETestScopedEnum& Val);
	UFUNCTION() void            ConstFuncOutScopedEnum(ETestScopedEnum& Val) const;
	UFUNCTION() void            FuncOutSandwichScopedEnum(uint8 First, ETestScopedEnum& Val, FString Str);
	UFUNCTION() void            ConstFuncOutSandwichScopedEnum(uint8 First, ETestScopedEnum& Val, FString Str) const;

	// ---- UnscopedEnum (out-params use TEnumAsByte<>) ----
	UFUNCTION() ETestUnscopedEnum::Type FuncRetUnscopedEnum();
	UFUNCTION() ETestUnscopedEnum::Type ConstFuncRetUnscopedEnum() const;
	UFUNCTION() void                    FuncInUnscopedEnum(ETestUnscopedEnum::Type Val);
	UFUNCTION() void                    ConstFuncInUnscopedEnum(ETestUnscopedEnum::Type Val) const;
	UFUNCTION() void                    FuncInSandwichUnscopedEnum(uint8 First, ETestUnscopedEnum::Type Val, FString Str);
	UFUNCTION() void                    ConstFuncInSandwichUnscopedEnum(uint8 First, ETestUnscopedEnum::Type Val, FString Str) const;
	UFUNCTION() void                    FuncOutUnscopedEnum(TEnumAsByte<ETestUnscopedEnum::Type>& Val);
	UFUNCTION() void                    ConstFuncOutUnscopedEnum(TEnumAsByte<ETestUnscopedEnum::Type>& Val) const;
	UFUNCTION() void                    FuncOutSandwichUnscopedEnum(uint8 First, TEnumAsByte<ETestUnscopedEnum::Type>& Val, FString Str);
	UFUNCTION() void                    ConstFuncOutSandwichUnscopedEnum(uint8 First, TEnumAsByte<ETestUnscopedEnum::Type>& Val, FString Str) const;

	// ---- IntArray ----
	UFUNCTION() TArray<int32> FuncRetIntArray();
	UFUNCTION() TArray<int32> ConstFuncRetIntArray() const;
	UFUNCTION() void          FuncInIntArray(TArray<int32> Val);
	UFUNCTION() void          ConstFuncInIntArray(TArray<int32> Val) const;
	UFUNCTION() void          FuncInSandwichIntArray(uint8 First, TArray<int32> Val, FString Str);
	UFUNCTION() void          ConstFuncInSandwichIntArray(uint8 First, TArray<int32> Val, FString Str) const;
	UFUNCTION() void          FuncOutIntArray(TArray<int32>& Val);
	UFUNCTION() void          ConstFuncOutIntArray(TArray<int32>& Val) const;
	UFUNCTION() void          FuncOutSandwichIntArray(uint8 First, TArray<int32>& Val, FString Str);
	UFUNCTION() void          ConstFuncOutSandwichIntArray(uint8 First, TArray<int32>& Val, FString Str) const;

	// ---- IntSet ----
	UFUNCTION() TSet<int32> FuncRetIntSet();
	UFUNCTION() TSet<int32> ConstFuncRetIntSet() const;
	UFUNCTION() void        FuncInIntSet(TSet<int32> Val);
	UFUNCTION() void        ConstFuncInIntSet(TSet<int32> Val) const;
	UFUNCTION() void        FuncInSandwichIntSet(uint8 First, TSet<int32> Val, FString Str);
	UFUNCTION() void        ConstFuncInSandwichIntSet(uint8 First, TSet<int32> Val, FString Str) const;
	UFUNCTION() void        FuncOutIntSet(TSet<int32>& Val);
	UFUNCTION() void        ConstFuncOutIntSet(TSet<int32>& Val) const;
	UFUNCTION() void        FuncOutSandwichIntSet(uint8 First, TSet<int32>& Val, FString Str);
	UFUNCTION() void        ConstFuncOutSandwichIntSet(uint8 First, TSet<int32>& Val, FString Str) const;

	// ---- OptionalInt ----
	UFUNCTION() TOptional<int32> FuncRetOptionalInt();
	UFUNCTION() TOptional<int32> ConstFuncRetOptionalInt() const;
	UFUNCTION() void             FuncInOptionalInt(TOptional<int32> Val);
	UFUNCTION() void             ConstFuncInOptionalInt(TOptional<int32> Val) const;
	UFUNCTION() void             FuncInSandwichOptionalInt(uint8 First, TOptional<int32> Val, FString Str);
	UFUNCTION() void             ConstFuncInSandwichOptionalInt(uint8 First, TOptional<int32> Val, FString Str) const;
	UFUNCTION() void             FuncOutOptionalInt(TOptional<int32>& Val);
	UFUNCTION() void             ConstFuncOutOptionalInt(TOptional<int32>& Val) const;
	UFUNCTION() void             FuncOutSandwichOptionalInt(uint8 First, TOptional<int32>& Val, FString Str);
	UFUNCTION() void             ConstFuncOutSandwichOptionalInt(uint8 First, TOptional<int32>& Val, FString Str) const;

	// ---- RawObjPtr (UHT: no out-param) ----
	UFUNCTION() UObject* FuncRetRawObjPtr();
	UFUNCTION() UObject* ConstFuncRetRawObjPtr() const;
	UFUNCTION() void     FuncInRawObjPtr(UObject* Val);
	UFUNCTION() void     ConstFuncInRawObjPtr(UObject* Val) const;
	UFUNCTION() void     FuncInSandwichRawObjPtr(uint8 First, UObject* Val, FString Str);
	UFUNCTION() void     ConstFuncInSandwichRawObjPtr(uint8 First, UObject* Val, FString Str) const;

	// ---- TestObjPtr (UHT: no out-param) ----
	UFUNCTION() const UDynamicDelegateTestObject* FuncRetTestObjPtr();
	UFUNCTION() const UDynamicDelegateTestObject* ConstFuncRetTestObjPtr() const;
	UFUNCTION() void                              FuncInTestObjPtr(const UDynamicDelegateTestObject* Val);
	UFUNCTION() void                              ConstFuncInTestObjPtr(const UDynamicDelegateTestObject* Val) const;
	UFUNCTION() void                              FuncInSandwichTestObjPtr(uint8 First, const UDynamicDelegateTestObject* Val, FString Str);
	UFUNCTION() void                              ConstFuncInSandwichTestObjPtr(uint8 First, const UDynamicDelegateTestObject* Val, FString Str) const;

	// ---- WeakObjPtr ----
	UFUNCTION() TWeakObjectPtr<UDynamicDelegateTestObject> FuncRetWeakObjPtr();
	UFUNCTION() TWeakObjectPtr<UDynamicDelegateTestObject> ConstFuncRetWeakObjPtr() const;
	UFUNCTION() void                                       FuncInWeakObjPtr(TWeakObjectPtr<UDynamicDelegateTestObject> Val);
	UFUNCTION() void                                       ConstFuncInWeakObjPtr(TWeakObjectPtr<UDynamicDelegateTestObject> Val) const;
	UFUNCTION() void                                       FuncInSandwichWeakObjPtr(uint8 First, TWeakObjectPtr<UDynamicDelegateTestObject> Val, FString Str);
	UFUNCTION() void                                       ConstFuncInSandwichWeakObjPtr(uint8 First, TWeakObjectPtr<UDynamicDelegateTestObject> Val, FString Str) const;
	UFUNCTION() void                                       FuncOutWeakObjPtr(TWeakObjectPtr<UDynamicDelegateTestObject>& Val);
	UFUNCTION() void                                       ConstFuncOutWeakObjPtr(TWeakObjectPtr<UDynamicDelegateTestObject>& Val) const;
	UFUNCTION() void                                       FuncOutSandwichWeakObjPtr(uint8 First, TWeakObjectPtr<UDynamicDelegateTestObject>& Val, FString Str);
	UFUNCTION() void                                       ConstFuncOutSandwichWeakObjPtr(uint8 First, TWeakObjectPtr<UDynamicDelegateTestObject>& Val, FString Str) const;

	// ---- SoftClassPtr ----
	UFUNCTION() TSoftClassPtr<UObject> FuncRetSoftClassPtr();
	UFUNCTION() TSoftClassPtr<UObject> ConstFuncRetSoftClassPtr() const;
	UFUNCTION() void                   FuncInSoftClassPtr(TSoftClassPtr<UObject> Val);
	UFUNCTION() void                   ConstFuncInSoftClassPtr(TSoftClassPtr<UObject> Val) const;
	UFUNCTION() void                   FuncInSandwichSoftClassPtr(uint8 First, TSoftClassPtr<UObject> Val, FString Str);
	UFUNCTION() void                   ConstFuncInSandwichSoftClassPtr(uint8 First, TSoftClassPtr<UObject> Val, FString Str) const;
	UFUNCTION() void                   FuncOutSoftClassPtr(TSoftClassPtr<UObject>& Val);
	UFUNCTION() void                   ConstFuncOutSoftClassPtr(TSoftClassPtr<UObject>& Val) const;
	UFUNCTION() void                   FuncOutSandwichSoftClassPtr(uint8 First, TSoftClassPtr<UObject>& Val, FString Str);
	UFUNCTION() void                   ConstFuncOutSandwichSoftClassPtr(uint8 First, TSoftClassPtr<UObject>& Val, FString Str) const;

	// ---- Migration test bed (Step 3b CL 2) ----
	// These UFunctions are pure metadata anchors for serialization tests.  Their bodies are empty
	// and they are never actually invoked; tests bind delegates to them, swap FunctionName via
	// BindUFunction, serialize, then deserialize with a different TargetSchema to exercise the
	// migration compatibility path in FDelegatePayloadCoreUObjectOps::CreateForMigration.
	// Type-independent baseline used by test 2 (function lost a tail param at load).
	UFUNCTION() void MigrationFunc_Int(int32 Int);

	// Per-type migration test bed.  For each reflected type T (Suffix) the test sweep needs six
	// fixed shapes covering the eight migration scenarios:
	//   _Int_TailA_<S>(int32, T ArgA)        — tests 1 / 2 (gained-tail load + drained-tail save),
	//                                          test 3 (renamed-tail save), test 6 (function-not-found
	//                                          drain), test 7 (saved-longer-than-target load).
	//   _Int_TailB_<S>(int32, T ArgB)        — test 3 (renamed-tail load).
	//   _Int_TTT_<S>(int32, T ArgA, T ArgB, T ArgC) — test 7 (saved-longer-than-target save).
	//   _TIntT_AIB_<S>(T ArgA, int32, T ArgB) — test 4 (full-signature reorder save) and test 8
	//                                           (loaded-shorter-than-target save).
	//   _TIntT_BAI_<S>(T ArgB, T ArgA, int32) — test 4 (reorder load — name-keyed migration
	//                                           shuffles values into the right slots).
	//   _TInt_<S>(T Arg, int32)              — test 5 (prefix-type-mismatch save) and test 8
	//                                           (loaded-shorter-than-target load).
	// Bodies are generated via IMPL_MIGRATIONFUNCS_FOR_TYPE in the .cpp; each records into a
	// type-parametric TMigrationCallRecord<T> instance so per-type sweeps can verify post-load state.

	// ---- Int16 ----
	UFUNCTION() void MigrationFunc_Int_TailA_Int16(int32 Int, int16 ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_Int16(int32 Int, int16 ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_Int16  (int32 Int, int16 ArgA, int16 ArgB, int16 ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_Int16(int16 ArgA, int32 Int, int16 ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_Int16(int16 ArgB, int16 ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_Int16     (int16 Arg, int32 Int);

	// ---- Byte (uint8) ----
	UFUNCTION() void MigrationFunc_Int_TailA_Byte(int32 Int, uint8 ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_Byte(int32 Int, uint8 ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_Byte  (int32 Int, uint8 ArgA, uint8 ArgB, uint8 ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_Byte(uint8 ArgA, int32 Int, uint8 ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_Byte(uint8 ArgB, uint8 ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_Byte     (uint8 Arg, int32 Int);

	// ---- Int64 ----
	UFUNCTION() void MigrationFunc_Int_TailA_Int64(int32 Int, int64 ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_Int64(int32 Int, int64 ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_Int64  (int32 Int, int64 ArgA, int64 ArgB, int64 ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_Int64(int64 ArgA, int32 Int, int64 ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_Int64(int64 ArgB, int64 ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_Int64     (int64 Arg, int32 Int);

	// ---- Bool ----
	UFUNCTION() void MigrationFunc_Int_TailA_Bool(int32 Int, bool ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_Bool(int32 Int, bool ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_Bool  (int32 Int, bool ArgA, bool ArgB, bool ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_Bool(bool ArgA, int32 Int, bool ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_Bool(bool ArgB, bool ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_Bool     (bool Arg, int32 Int);

	// ---- Float ----
	UFUNCTION() void MigrationFunc_Int_TailA_Float(int32 Int, float ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_Float(int32 Int, float ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_Float  (int32 Int, float ArgA, float ArgB, float ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_Float(float ArgA, int32 Int, float ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_Float(float ArgB, float ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_Float     (float Arg, int32 Int);

	// ---- Double ----
	UFUNCTION() void MigrationFunc_Int_TailA_Double(int32 Int, double ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_Double(int32 Int, double ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_Double  (int32 Int, double ArgA, double ArgB, double ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_Double(double ArgA, int32 Int, double ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_Double(double ArgB, double ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_Double     (double Arg, int32 Int);

	// ---- Str (FString) ----
	UFUNCTION() void MigrationFunc_Int_TailA_Str(int32 Int, FString ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_Str(int32 Int, FString ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_Str  (int32 Int, FString ArgA, FString ArgB, FString ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_Str(FString ArgA, int32 Int, FString ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_Str(FString ArgB, FString ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_Str     (FString Arg, int32 Int);

	// ---- Name (FName) ----
	UFUNCTION() void MigrationFunc_Int_TailA_Name(int32 Int, FName ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_Name(int32 Int, FName ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_Name  (int32 Int, FName ArgA, FName ArgB, FName ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_Name(FName ArgA, int32 Int, FName ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_Name(FName ArgB, FName ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_Name     (FName Arg, int32 Int);

	// ---- Text (FText) ----
	UFUNCTION() void MigrationFunc_Int_TailA_Text(int32 Int, FText ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_Text(int32 Int, FText ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_Text  (int32 Int, FText ArgA, FText ArgB, FText ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_Text(FText ArgA, int32 Int, FText ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_Text(FText ArgB, FText ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_Text     (FText Arg, int32 Int);

	// ---- Vector (FVector) ----
	UFUNCTION() void MigrationFunc_Int_TailA_Vector(int32 Int, FVector ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_Vector(int32 Int, FVector ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_Vector  (int32 Int, FVector ArgA, FVector ArgB, FVector ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_Vector(FVector ArgA, int32 Int, FVector ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_Vector(FVector ArgB, FVector ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_Vector     (FVector Arg, int32 Int);

	// ---- Struct (FTestPayloadStruct) ----
	UFUNCTION() void MigrationFunc_Int_TailA_Struct(int32 Int, FTestPayloadStruct ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_Struct(int32 Int, FTestPayloadStruct ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_Struct  (int32 Int, FTestPayloadStruct ArgA, FTestPayloadStruct ArgB, FTestPayloadStruct ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_Struct(FTestPayloadStruct ArgA, int32 Int, FTestPayloadStruct ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_Struct(FTestPayloadStruct ArgB, FTestPayloadStruct ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_Struct     (FTestPayloadStruct Arg, int32 Int);

	// ---- ScopedEnum (ETestScopedEnum) ----
	UFUNCTION() void MigrationFunc_Int_TailA_ScopedEnum(int32 Int, ETestScopedEnum ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_ScopedEnum(int32 Int, ETestScopedEnum ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_ScopedEnum  (int32 Int, ETestScopedEnum ArgA, ETestScopedEnum ArgB, ETestScopedEnum ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_ScopedEnum(ETestScopedEnum ArgA, int32 Int, ETestScopedEnum ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_ScopedEnum(ETestScopedEnum ArgB, ETestScopedEnum ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_ScopedEnum     (ETestScopedEnum Arg, int32 Int);

	// ---- UnscopedEnum (ETestUnscopedEnum::Type) ----
	UFUNCTION() void MigrationFunc_Int_TailA_UnscopedEnum(int32 Int, ETestUnscopedEnum::Type ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_UnscopedEnum(int32 Int, ETestUnscopedEnum::Type ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_UnscopedEnum  (int32 Int, ETestUnscopedEnum::Type ArgA, ETestUnscopedEnum::Type ArgB, ETestUnscopedEnum::Type ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_UnscopedEnum(ETestUnscopedEnum::Type ArgA, int32 Int, ETestUnscopedEnum::Type ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_UnscopedEnum(ETestUnscopedEnum::Type ArgB, ETestUnscopedEnum::Type ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_UnscopedEnum     (ETestUnscopedEnum::Type Arg, int32 Int);

	// ---- IntArray (TArray<int32>) ----
	UFUNCTION() void MigrationFunc_Int_TailA_IntArray(int32 Int, TArray<int32> ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_IntArray(int32 Int, TArray<int32> ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_IntArray  (int32 Int, TArray<int32> ArgA, TArray<int32> ArgB, TArray<int32> ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_IntArray(TArray<int32> ArgA, int32 Int, TArray<int32> ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_IntArray(TArray<int32> ArgB, TArray<int32> ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_IntArray     (TArray<int32> Arg, int32 Int);

	// ---- IntSet (TSet<int32>) ----
	UFUNCTION() void MigrationFunc_Int_TailA_IntSet(int32 Int, TSet<int32> ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_IntSet(int32 Int, TSet<int32> ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_IntSet  (int32 Int, TSet<int32> ArgA, TSet<int32> ArgB, TSet<int32> ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_IntSet(TSet<int32> ArgA, int32 Int, TSet<int32> ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_IntSet(TSet<int32> ArgB, TSet<int32> ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_IntSet     (TSet<int32> Arg, int32 Int);

	// ---- OptionalInt (TOptional<int32>) ----
	UFUNCTION() void MigrationFunc_Int_TailA_OptionalInt(int32 Int, TOptional<int32> ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_OptionalInt(int32 Int, TOptional<int32> ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_OptionalInt  (int32 Int, TOptional<int32> ArgA, TOptional<int32> ArgB, TOptional<int32> ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_OptionalInt(TOptional<int32> ArgA, int32 Int, TOptional<int32> ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_OptionalInt(TOptional<int32> ArgB, TOptional<int32> ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_OptionalInt     (TOptional<int32> Arg, int32 Int);

	// ---- RawObjPtr (UObject*) ----
	UFUNCTION() void MigrationFunc_Int_TailA_RawObjPtr(int32 Int, UObject* ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_RawObjPtr(int32 Int, UObject* ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_RawObjPtr  (int32 Int, UObject* ArgA, UObject* ArgB, UObject* ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_RawObjPtr(UObject* ArgA, int32 Int, UObject* ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_RawObjPtr(UObject* ArgB, UObject* ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_RawObjPtr     (UObject* Arg, int32 Int);

	// ---- TestObjPtr (const UDynamicDelegateTestObject*) ----
	UFUNCTION() void MigrationFunc_Int_TailA_TestObjPtr(int32 Int, const UDynamicDelegateTestObject* ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_TestObjPtr(int32 Int, const UDynamicDelegateTestObject* ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_TestObjPtr  (int32 Int, const UDynamicDelegateTestObject* ArgA, const UDynamicDelegateTestObject* ArgB, const UDynamicDelegateTestObject* ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_TestObjPtr(const UDynamicDelegateTestObject* ArgA, int32 Int, const UDynamicDelegateTestObject* ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_TestObjPtr(const UDynamicDelegateTestObject* ArgB, const UDynamicDelegateTestObject* ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_TestObjPtr     (const UDynamicDelegateTestObject* Arg, int32 Int);

	// ---- WeakObjPtr (TWeakObjectPtr<UDynamicDelegateTestObject>) ----
	UFUNCTION() void MigrationFunc_Int_TailA_WeakObjPtr(int32 Int, TWeakObjectPtr<UDynamicDelegateTestObject> ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_WeakObjPtr(int32 Int, TWeakObjectPtr<UDynamicDelegateTestObject> ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_WeakObjPtr  (int32 Int, TWeakObjectPtr<UDynamicDelegateTestObject> ArgA, TWeakObjectPtr<UDynamicDelegateTestObject> ArgB, TWeakObjectPtr<UDynamicDelegateTestObject> ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_WeakObjPtr(TWeakObjectPtr<UDynamicDelegateTestObject> ArgA, int32 Int, TWeakObjectPtr<UDynamicDelegateTestObject> ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_WeakObjPtr(TWeakObjectPtr<UDynamicDelegateTestObject> ArgB, TWeakObjectPtr<UDynamicDelegateTestObject> ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_WeakObjPtr     (TWeakObjectPtr<UDynamicDelegateTestObject> Arg, int32 Int);

	// ---- SoftClassPtr (TSoftClassPtr<UObject>) ----
	UFUNCTION() void MigrationFunc_Int_TailA_SoftClassPtr(int32 Int, TSoftClassPtr<UObject> ArgA);
	UFUNCTION() void MigrationFunc_Int_TailB_SoftClassPtr(int32 Int, TSoftClassPtr<UObject> ArgB);
	UFUNCTION() void MigrationFunc_Int_TTT_SoftClassPtr  (int32 Int, TSoftClassPtr<UObject> ArgA, TSoftClassPtr<UObject> ArgB, TSoftClassPtr<UObject> ArgC);
	UFUNCTION() void MigrationFunc_TIntT_AIB_SoftClassPtr(TSoftClassPtr<UObject> ArgA, int32 Int, TSoftClassPtr<UObject> ArgB);
	UFUNCTION() void MigrationFunc_TIntT_BAI_SoftClassPtr(TSoftClassPtr<UObject> ArgB, TSoftClassPtr<UObject> ArgA, int32 Int);
	UFUNCTION() void MigrationFunc_TInt_SoftClassPtr     (TSoftClassPtr<UObject> Arg, int32 Int);

	void RunTests();
};

#endif // WITH_TESTS

// Forward declaration still needed for .gen.cpp when building without tests
class UDynamicDelegateTestObject;
