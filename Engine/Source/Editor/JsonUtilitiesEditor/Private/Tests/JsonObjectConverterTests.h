// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Variant.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/SubclassOf.h"
#include "UObject/Object.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/WeakObjectPtr.h"

#include "JsonObjectConverterTests.generated.h"

/**
 * A USTRUCT that wraps an instanced TArray<UObject*>. Used to verify that the converter
 * keeps the top-level UObject as the Outer when allocating instanced array elements
 * across an FStructProperty recursion.
 */
USTRUCT()
struct FJsonObjectConverterInstancedArrayContainer
{
	GENERATED_BODY()

	UPROPERTY(Instanced)
	TArray<TObjectPtr<class UJsonObjectConverterTestObject>> TestInstancedArray;
};

/**
 * Test fixture for raw FJsonObjectConverter import/export of instanced subobjects.
 * Has one direct instanced UObject*, one direct instanced TArray, and one USTRUCT
 * member that itself owns an instanced TArray.
 */
UCLASS()
class UJsonObjectConverterTestObject : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(Instanced)
	TObjectPtr<UJsonObjectConverterTestObject> TestInstancedObject;

	UPROPERTY(Instanced)
	TArray<TObjectPtr<UJsonObjectConverterTestObject>> TestInstancedArray;

	UPROPERTY()
	FJsonObjectConverterInstancedArrayContainer TestInstancedObjectContainer;
};

/**
 * Fixture covering the primitive property types the converter handles directly:
 * bool, int32, int64, float, double, FString, FName, byte enum.
 */
UENUM()
enum class EJsonObjectConverterTestEnum : uint8
{
	Alpha = 0,
	Beta = 1,
	Gamma = 2
};

USTRUCT()
struct FJsonObjectConverterPrimitives
{
	GENERATED_BODY()

	UPROPERTY()
	bool TestBool = false;

	UPROPERTY()
	int32 TestInt32 = 0;

	UPROPERTY()
	int64 TestInt64 = 0;

	UPROPERTY()
	float TestFloat = 0.0f;

	UPROPERTY()
	double TestDouble = 0.0;

	UPROPERTY()
	FString TestString;

	UPROPERTY()
	FName TestName;

	UPROPERTY()
	EJsonObjectConverterTestEnum TestEnum = EJsonObjectConverterTestEnum::Alpha;
};

/**
 * Fixture covering the container property types (TArray, TSet, TMap with both FString
 * and FName keys, and TOptional).
 */
USTRUCT()
struct FJsonObjectConverterContainers
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<int32> TestIntArray;

	UPROPERTY()
	TSet<FString> TestStringSet;

	UPROPERTY()
	TMap<FString, int32> TestStringMap;

	UPROPERTY()
	TMap<FName, int32> TestNameMap;

	UPROPERTY()
	TMap<FTopLevelAssetPath, int32> TestTopLevelAssetPathMap;

	UPROPERTY()
	TMap<FSoftObjectPath, int32> TestSoftObjectPathMap;

	UPROPERTY()
	TOptional<int32> TestOptionalInt;

	UPROPERTY()
	TOptional<TArray<FString>> TestOptionalStringArray;

	UPROPERTY()
	TOptional<TSet<FString>> TestOptionalStringSet;

	UPROPERTY()
	TOptional<TMap<FString, int32>> TestOptionalStringMap;
};

/**
 * Fixture for importing JSON strings into integer and bool properties: one field per width the
 * range checks depend on, plus a bool.
 */
USTRUCT()
struct FJsonObjectConverterStrictScalars
{
	GENERATED_BODY()

	UPROPERTY()
	uint8 TestUInt8 = 0;

	UPROPERTY()
	int8 TestInt8 = 0;

	UPROPERTY()
	int32 TestInt32 = 0;

	UPROPERTY()
	int64 TestInt64 = 0;

	UPROPERTY()
	uint64 TestUInt64 = 0;

	UPROPERTY()
	bool TestBool = false;
};

/**
 * A payload struct that gets stored inside an FInstancedStruct to exercise the
 * converter's polymorphic _structType discriminator branch.
 */
USTRUCT()
struct FJsonObjectConverterInstancedPayload
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Value = 0;

	UPROPERTY()
	FString Tag;
};

/**
 * Holder for the polymorphic FInstancedStruct test.
 */
USTRUCT()
struct FJsonObjectConverterInstancedStructHolder
{
	GENERATED_BODY()

	UPROPERTY()
	FInstancedStruct Instance;
};

/** A second payload, so an import can name a type other than the one an FInstancedStruct holds. */
USTRUCT()
struct FJsonObjectConverterOtherInstancedPayload
{
	GENERATED_BODY()

	UPROPERTY()
	FString Label;

	UPROPERTY()
	int32 Count = 7;
};

/** The base a TInstancedStruct is restricted to. */
USTRUCT()
struct FJsonObjectConverterInstancedBase
{
	GENERATED_BODY()

	UPROPERTY()
	int32 BaseValue = 0;
};

USTRUCT()
struct FJsonObjectConverterInstancedDerived : public FJsonObjectConverterInstancedBase
{
	GENERATED_BODY()

	UPROPERTY()
	FString Extra;
};

/** Holder for the TInstancedStruct tests: UHT records the base struct as the property's BaseStruct metadata. */
USTRUCT()
struct FJsonObjectConverterTypedInstancedStructHolder
{
	GENERATED_BODY()

	UPROPERTY()
	TInstancedStruct<FJsonObjectConverterInstancedBase> Typed;

	UPROPERTY()
	TArray<TInstancedStruct<FJsonObjectConverterInstancedBase>> TypedArray;
};

/**
 * Holder for the FInstancedPropertyBag tests. The converter has a hard-coded special path
 * for FInstancedPropertyBag (a sibling of its FInstancedStruct path), so we need the bag
 * to live as a UPROPERTY inside a containing struct to exercise that branch.
 */
USTRUCT()
struct FJsonObjectConverterPropertyBag
{
	GENERATED_BODY()

	UPROPERTY()
	FInstancedPropertyBag Bag;
};

/** An FVariant member, which converts to and from a plain JSON value. */
USTRUCT()
struct FJsonObjectConverterVariant
{
	GENERATED_BODY()

	UPROPERTY()
	FVariant TestVariant;
};

/** A function that takes and returns an FVariant, called through JSON as a tool function is. */
UCLASS()
class UJsonObjectConverterVariantFunctionObject : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	FVariant EchoVariant(const FVariant& InVariant) const
	{
		return InVariant;
	}
};

/**
 * Fixture for CheckFlags / SkipFlags filtering tests. Each field carries a different
 * property-flag combination so the converter's filter behavior can be observed.
 */
USTRUCT()
struct FJsonObjectConverterFiltered
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = None)
	int32 EditableField = 1;

	UPROPERTY(Transient)
	int32 TransientField = 2;

	UPROPERTY()
	int32 PlainField = 3;
};

/**
 * Fixture covering the reference / pointer property variants the raw converter
 * handles via path-string export/import: hard TObjectPtr, TSoftObjectPtr,
 * TWeakObjectPtr, TSubclassOf, TSoftClassPtr, and the two path structs
 * (FSoftObjectPath, FSoftClassPath). Same set as FReferenceConverterTest in the
 * toolset registry, so this characterises what the engine path produces before
 * any custom callback rewrites the shape.
 */
USTRUCT()
struct FJsonObjectConverterReferences
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UJsonObjectConverterTestObject> TestObject;

	UPROPERTY()
	TSoftObjectPtr<UJsonObjectConverterTestObject> TestSoftObject;

	UPROPERTY()
	TWeakObjectPtr<UJsonObjectConverterTestObject> TestWeakObject;

	UPROPERTY()
	TSubclassOf<UJsonObjectConverterTestObject> TestSubclass;

	UPROPERTY()
	TSoftClassPtr<UJsonObjectConverterTestObject> TestSoftClass;

	UPROPERTY()
	FSoftObjectPath TestSoftObjectPath;

	UPROPERTY()
	FSoftClassPath TestSoftClassPath;
};

/**
 * Fixtures for EJsonObjectConversionFlags::OmitStructMemberDefaults. Most defaults are
 * deliberately non-zero so that "omitted" cannot be confused with "zero-valued".
 */
USTRUCT()
struct FJsonObjectConverterDefaultsInner
{
	GENERATED_BODY()

	UPROPERTY()
	int32 TestA = 1;

	UPROPERTY()
	int32 TestB = 2;
};

USTRUCT()
struct FJsonObjectConverterDefaultsOuter
{
	GENERATED_BODY()

	UPROPERTY()
	int32 TestCount = 5;

	UPROPERTY()
	FString TestLabel = TEXT("Default");

	UPROPERTY()
	FJsonObjectConverterDefaultsInner TestInner;

	UPROPERTY()
	TArray<FJsonObjectConverterDefaultsInner> TestInnerArray;

	UPROPERTY()
	TOptional<int32> TestOptionalInt;
};

/** Defaults its nested structs to values that differ from FJsonObjectConverterDefaultsInner's own. */
USTRUCT()
struct FJsonObjectConverterDefaultsOverride
{
	GENERATED_BODY()

	FJsonObjectConverterDefaultsOverride()
	{
		TestInner.TestA = 9;
		TestStaticInners[1].TestA = 9;
		TestInnerArray.AddDefaulted_GetRef().TestA = 9;
	}

	UPROPERTY()
	FJsonObjectConverterDefaultsInner TestInner;

	UPROPERTY()
	FJsonObjectConverterDefaultsInner TestStaticInners[2];

	UPROPERTY()
	TArray<FJsonObjectConverterDefaultsInner> TestInnerArray;

	// Rebuilt from default-constructed values on import, so never affected by the overrides above.
	UPROPERTY()
	TMap<FString, FJsonObjectConverterDefaultsInner> TestInnerMap;
};

/** A UObject whose constructor overrides a nested struct's defaults. */
UCLASS()
class UJsonObjectConverterDefaultsObject : public UObject
{
	GENERATED_BODY()
public:
	UJsonObjectConverterDefaultsObject()
	{
		TestInner.TestA = 9;
	}

	UPROPERTY()
	FJsonObjectConverterDefaultsInner TestInner;
};

/** Declares the bounds that EJsonObjectImportFlags::EnforceDeclaredBounds checks. */
USTRUCT()
struct FJsonObjectConverterBounds
{
	GENERATED_BODY()

	UPROPERTY(meta = (ClampMin = "0", ClampMax = "10"))
	int32 Count = 5;

	UPROPERTY(meta = (ClampMin = "0.5"))
	float Scale = 1.0f;

	UPROPERTY(meta = (MaxLength = "4"))
	FString Label;

	UPROPERTY(meta = (ClampMin = "0", ClampMax = "10"))
	TArray<int32> Counts;

	UPROPERTY(meta = (MaxLength = "4"))
	TSet<FString> Labels;

	UPROPERTY(meta = (ClampMax = "200"))
	uint8 Small = 0;

	UPROPERTY()
	int32 Unbounded = 0;

	UPROPERTY()
	uint8 UnboundedByte = 0;

	UPROPERTY()
	uint64 UnboundedWide = 0;

	UPROPERTY()
	TArray<int32> UnboundedInts;

	UPROPERTY()
	EJsonObjectConverterTestEnum Mode = EJsonObjectConverterTestEnum::Alpha;
};
