// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once


#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UObject/Object.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/TopLevelAssetPath.h"
#include "Math/Color.h"
#include "Math/MathFwd.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/PropertyBag.h"
#include "Misc/Variant.h"

#include "JsonSchemaGeneratorTests.generated.h"


// NOTE_JSON_UTILITIES_EDITOR_TEST_BLUEPRINT_DEFAULTS
// Default values for function parameters in the metadata will only be available if a class is
// BlueprintType and a function is a Blueprint function.

UENUM()
enum class EJsonSchemaGeneratorFakeEnum : uint8
{
	Zero = 0,
	One = 1
};

// Old-style namespaced enum, reflected as an FByteProperty (via TEnumAsByte) rather than the
// FEnumProperty an "enum class" produces, for the byte-backed enum map-key schema test.
UENUM()
namespace EJsonSchemaGeneratorFakeByteEnum
{
	enum Type : uint8
	{
		Zero = 0,
		One = 1
	};
}

// Enum whose DisplayNames differ meaningfully from the identifiers, for the enum-DisplayName
// schema-description test. MAX is explicit and not last, with its own DisplayName; Alias follows
// it, sharing Air's value.
UENUM()
enum class EJsonSchemaGeneratorDisplayEnum : uint8
{
	Ground UMETA(DisplayName="Walking"),
	Air UMETA(DisplayName="Flying"),
	Water UMETA(DisplayName="Swimming", Hidden),
	MAX UMETA(DisplayName="Sentinel"),
	Alias = Air,
};

USTRUCT()
struct FJsonSchemaGeneratorDisplayStruct
{
	GENERATED_BODY()

	/**
	 * TestDisplayEnumDesc
	 */
	UPROPERTY(EditAnywhere, Category="Main")
	EJsonSchemaGeneratorDisplayEnum TestDisplayEnum = EJsonSchemaGeneratorDisplayEnum::Ground;
};

UENUM()
enum class EJsonSchemaGeneratorAutoMaxEnum : uint8
{
	Red UMETA(DisplayName="Crimson"),
	Green,
	EJsonSchemaGeneratorAutoMaxEnum_MAX UMETA(DisplayName="Sentinel"),
	Blue,
};

USTRUCT()
struct FJsonSchemaGeneratorAutoMaxStruct
{
	GENERATED_BODY()

	/**
	 * TestAutoMaxEnumDesc
	 */
	UPROPERTY(EditAnywhere, Category="Main")
	EJsonSchemaGeneratorAutoMaxEnum TestAutoMaxEnum = EJsonSchemaGeneratorAutoMaxEnum::Red;
};

USTRUCT()
struct FJsonSchemaGeneratorMaxLengthStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Main", meta=(MaxLength="16"))
	FString TestBoundedString;

	UPROPERTY(EditAnywhere, Category="Main", meta=(MaxLength="16"))
	FText TestBoundedText;

	UPROPERTY(EditAnywhere, Category="Main")
	FString TestUnboundedString;

	UPROPERTY(EditAnywhere, Category="Main", meta=(ClampMin="-5", ClampMax="5"))
	int32 TestBoundedInt = 0;
};

/**
 * TestNestedStructADesc
 */
USTRUCT(BlueprintType) 
struct FJsonSchemaGeneratorFakeNestedStruct
{
	GENERATED_BODY()
	
	/**
	 * TestNestedFloatDesc
	 */ 
	UPROPERTY(EditAnywhere, Category="Nested", meta=(ClampMin="-301", ClampMax="302"))
	float TestNestedStructFloat = 3.0f;
};


/**
 * TestStructDesc
 */
USTRUCT(BlueprintType)
struct FJsonSchemaGeneratorFakeStruct
{
	GENERATED_BODY()
	
	/**
	 * TestFloatDesc
	 */ 
	UPROPERTY(EditAnywhere, Category="Main", meta=(ClampMin="-101.0", ClampMax="102.0"))
	float TestFloat = 1.0f;
	
	/**
	 * TestIntDesc
	 */ 
	UPROPERTY(EditAnywhere, Category="Main", meta=(ClampMin="-201", ClampMax="202"))
	int32 TestInt = 2;

	/**
	 * TestBoolDesc
	 */ 
	UPROPERTY(EditAnywhere, Category="Main")
	bool TestBool = true;

	/**
	 * TestStringDesc
	 */ 
	UPROPERTY(EditAnywhere, Category="Main")
	FString TestString = "DefaultString";
	
	/**
	 * TestNameDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	FName TestName = "DefaultName";

	/**
	 * TestEnumDesc
	 */ 
	UPROPERTY(EditAnywhere, Category="Main")
	EJsonSchemaGeneratorFakeEnum TestEnum = EJsonSchemaGeneratorFakeEnum::One;

	/**
	 * TestObjectDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	TObjectPtr<AActor> TestObject;

	/**
	 * TestSoftObjectDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	TSoftObjectPtr<AActor> TestSoftObject;

	/**
	 * TestClassDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	TObjectPtr<UClass> TestClass;

	/**
	 * TestSoftClassDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	TSoftClassPtr<UClass> TestSoftClass;
	
	/**
	 * TestNestedStructDesc
	 */
	UPROPERTY(EditAnywhere, Category="Main")
	FJsonSchemaGeneratorFakeNestedStruct TestNestedStruct;

	/**
	 * TestArrayDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	TArray<float> TestArray;

	/**
	 * TestSetDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	TSet<float> TestSet;

	/**
	 * TestMapDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	TMap<FString, float> TestMap;

	/**
	 * TestNameMapDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	TMap<FName, float> TestNameMap;

	/**
	 * TestEnumMapDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	TMap<EJsonSchemaGeneratorFakeEnum, float> TestEnumMap;

	/**
	 * TestTopLevelAssetPathMapDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	TMap<FTopLevelAssetPath, float> TestTopLevelAssetPathMap;

	/**
	 * TestSoftObjectPathMapDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	TMap<FSoftObjectPath, float> TestSoftObjectPathMap;

	/**
	 * TestByteEnumMapDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	TMap<TEnumAsByte<EJsonSchemaGeneratorFakeByteEnum::Type>, float> TestByteEnumMap;

	/**
	 * TestFixedArrayDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main")
	float TestFixedArray[3] = {};

	/**
	 * TestEditFixedArrayDesc
	 */
	UPROPERTY(EditAnywhere, EditFixedSize, Category = "Main")
	TArray<float> TestEditFixedArray;

	/**
	 * TestEditFixedSetDesc
	 */
	UPROPERTY(EditAnywhere, EditFixedSize, Category = "Main")
	TSet<float> TestEditFixedSet;

	/**
	 * TestEditFixedMapDesc
	 */
	UPROPERTY(EditAnywhere, EditFixedSize, Category = "Main")
	TMap<FString, float> TestEditFixedMap;
};

/**
 * A simple inner struct used as the concrete type inside FInstancedStruct tests.
 */
USTRUCT()
struct FJsonSchemaGeneratorInstancedInnerStruct
{
	GENERATED_BODY()

	UPROPERTY()
	float FloatValue = 42.0f;

	UPROPERTY()
	FString StringValue = TEXT("hello");
};

/**
 * Wrapper struct that holds an FInstancedStruct for converter and schema tests.
 */
USTRUCT()
struct FJsonSchemaGeneratorInstancedStructWrapper
{
	GENERATED_BODY()

	UPROPERTY()
	FInstancedStruct InstancedStructField;

	/**
	 * TestDocumentedInstancedStructDesc
	 */
	UPROPERTY()
	FInstancedStruct DocumentedInstancedStructField;

	UPROPERTY()
	TOptional<FInstancedStruct> OptionalInstancedStructField;
};

/**
 * Wrapper struct that holds an FInstancedPropertyBag for converter and schema tests.
 */
USTRUCT()
struct FJsonSchemaGeneratorPropertyBagWrapper
{
	GENERATED_BODY()

	UPROPERTY()
	FInstancedPropertyBag PropertyBagField;

	UPROPERTY()
	TOptional<FInstancedPropertyBag> OptionalPropertyBagField;
};

/**
 * TestClassDesc
 */
UCLASS(BlueprintType)
class UJsonSchemaGeneratorFakeClass : public UObject
{
	GENERATED_BODY()

	/**
	 * TestFloatDesc
	 */
	UPROPERTY(EditAnywhere, Category = "Main", meta = (ClampMin = "-101.0", ClampMax = "102.0"))
	float TestFloat = 1.0f;
	
	/** Not Blueprint: FVariant is exposed to script only. */
	UFUNCTION()
	FVariant TestVariantFunc(const FVariant& VariantParam) { return VariantParam; }

	/**
	 * TestFuncDesc	 
	 * @param RequiredParam TestRequiredDesc
	 * @param OptionalParam TestOptionalDesc
	 * @param BoolParam TestBoolDesc
	 * @param FloatParam TestFloatDesc
	 * @param IntParam TestIntDesc
	 * @param EnumParam TestEnumDesc
	 * @param StringParam TestStringDesc
	 * @param NameParam TestNameDesc
	 * @param ObjectParam TestObjectDesc	 
	 * @param LinearColorParam TestLinearColorDesc
	 * @param ColorParam TestColorDesc
	 * @param RotatorParam TestRotatorDesc
	 * @param VectorParam TestVectorDesc
	 * @param EmptyStringParam TestEmptyStringDesc
	 * @param ByteEnumParam TestByteEnumDesc
	 * @return TestReturnDesc
	 */
	UFUNCTION(BlueprintCallable, Category="Main")
	float TestFunc(int RequiredParam, TOptional<float> OptionalParam, bool BoolParam = true, float FloatParam = 1.23f,
		int32 IntParam = 123, EJsonSchemaGeneratorFakeEnum EnumParam = EJsonSchemaGeneratorFakeEnum::One,
		const FString& StringParam = "foo", const FName& NameParam = FName("bar"), const UObject* ObjectParam = nullptr,
		FLinearColor LinearColorParam = FLinearColor(0.1f, 0.2f, 0.3f, 0.4f), FColor ColorParam = FColor(10, 20, 30, 40),
		FRotator RotatorParam = FRotator(20, 10, 30), FVector VectorParam = FVector(1.f, 2.f, 3.f),
		const FString& EmptyStringParam = "",
		TEnumAsByte<EJsonSchemaGeneratorFakeByteEnum::Type> ByteEnumParam = EJsonSchemaGeneratorFakeByteEnum::One)
	{
		// This function is for testing schema generation for a function with
		// simpler parameters. EmptyStringParam covers a parameter whose declared default is the empty
		// string, which must still be treated as optional (not required) and carry a "default" of "".
		// ByteEnumParam's default is an entry name on an FByteProperty, as Python enums' are.
		return 0.0f;
	}

	/**
	 * TestOptionalClassDefaultFuncDesc
	 * @param OptionalClassParam TestOptionalClassDefaultParamDesc
	 */
	UFUNCTION(BlueprintCallable, Category = "Main", meta = (OptionalClassParam = "Actor"))
	void TestOptionalClassDefaultFunc(TOptional<TSubclassOf<AActor>> OptionalClassParam)
	{
	}

	/**
	 * TestOptionalStructFuncDesc
	 * @param OptionalVectorParam TestOptionalVectorParamDesc
	 */
	UFUNCTION(BlueprintCallable, Category = "Main")
	void TestOptionalStructFunc(TOptional<FVector> OptionalVectorParam)
	{
	}

	/**
	 * TestOptionalStructDefaultFuncDesc
	 * @param OptionalVectorParam TestOptionalVectorDefaultParamDesc
	 */
	UFUNCTION(BlueprintCallable, Category = "Main", meta = (CPP_Default_OptionalVectorParam = "1.000000,2.000000,3.000000"))
	void TestOptionalStructDefaultFunc(TOptional<FVector> OptionalVectorParam)
	{
	}

	/**
	 * TestEngineStructFuncDesc
	 * @param Transform TestEngineStructFuncParamTransformDesc
	 * @return TestEngineStructFuncReturnValueDesc
	 */
	UFUNCTION(BlueprintCallable, Category="Main", meta=(		
		CPP_Default_Transform="(Rotation=(X=0.1,Y=0.2,Z=0.3,W=0.4),Translation=(X=1,Y=2,Z=3),Scale3D=(X=10,Y=20,Z=30))"))
	FJsonSchemaGeneratorFakeNestedStruct TestEngineStructFunc(FTransform Transform)
	{
		// This function is for testing schema generation for a function with
		// more complex struct parameters, with defaults.
		// UHT does allow some structs of be initialized in the declaration, like FVector.
		// UHT does not allow most other structs to be initialized in the declaration, like 
		// FTransform or arbitrary structs and for those we  need to use CPP_Default_XXX. 
		// The real purpose of this function is for testing how these defaults end up looking in
		// the generated JSON schema.

		return FJsonSchemaGeneratorFakeNestedStruct();
	}

	/**
	 * TestCustomizedFuncDesc
	 * @param SoftPath TestSoftPathDesc
	 */
	UFUNCTION(BlueprintCallable, Category = "Main", meta = (CPP_Default_SoftPath = "/Engine/StaticMesh.StaticMesh"))
	void TestEngineCustomizedFunc(FSoftClassPath SoftPath)
	{
	}

	/**
	 * TestRuntimeMetadataFuncDesc
	 * @param RequiredParam TestRuntimeRequiredDesc
	 * @param SoftClassParam TestRuntimeSoftClassDesc
	 * @param LimitedParam TestRuntimeLimitedDesc
	 * @param VectorParam TestRuntimeVectorDesc
	 * @param OptionalClassParam TestRuntimeOptionalClassDesc
	*/
	UFUNCTION(BlueprintCallable, Category = "Main", meta = (CPP_Default_SoftClassParam = "/Script/Engine.Actor", CPP_Default_OptionalClassParam = "/Script/Engine.Actor"))
	void TestRuntimeMetadataFunc(int32 RequiredParam, FSoftClassPath SoftClassParam, TOptional<TSubclassOf<AActor>> OptionalClassParam, UPARAM(meta = (ClampMin = "1", ClampMax = "1000")) int32 LimitedParam = 1000, FVector VectorParam = FVector(1.f, 2.f, 3.f))
	{
	}
	
	/**
	 * TestReservedMetadataFuncDesc
	 * @param Tooltip TestReservedTooltipDesc
	 * @param Category TestReservedCategoryDesc
	 * @param Comment TestReservedCommentDesc
	 * @param WorldContext TestReservedWorldContextDesc
	 */
	UFUNCTION(BlueprintCallable, Category="Main", meta=(WorldContext="WorldContext"))
	void TestReservedMetadataFunc(const FString& Tooltip, const FString& Comment, const FString& WorldContext, const FString& Category = "cat")
	{
		// Each parameter name matches a meta-data key this function carries in its own right: Tooltip
		// and Comment from the doc comment above, Category and WorldContext from the UFUNCTION
		// specifier. None may be read as the parameter's declared default, so Tooltip, Comment, and
		// WorldContext stay required and Category reports "cat".
	}

	/**
	 * TestIllegalFuncDesc
	 * @return TestIllegalFuncReturnValueDesc
	 */
	UFUNCTION(BlueprintCallable, Category="Main")
	UObject* TestIllegalFunc(TMap<FVector, float>& Arg)
	{
		// This function is for testing schema generation for a function with some parameters that 
		// can't be represented in the JSON schema.

		return nullptr;
	}
};

