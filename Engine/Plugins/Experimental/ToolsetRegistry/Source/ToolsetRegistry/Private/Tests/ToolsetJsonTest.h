// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/Vector.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/UnrealType.h"

#include "AsyncFunctionResult/AsyncFunctionResult.h"

#include "ToolsetJsonTest.generated.h"


UCLASS(BlueprintType, MinimalAPI)
class UToolsetJsonTestObject : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	bool VisibleProperty;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	FVector StructProperty;

	// No CPF_Edit/BlueprintVisible/BlueprintAssignable → AccessProtected for both get and set.
	UPROPERTY()
	bool HiddenProperty;

	// CPF_Edit | CPF_EditConst → accessible for get, ReadOnly for set.
	UPROPERTY(VisibleAnywhere, Category="ToolsetTest")
	bool ReadOnlyProperty;

	// CPF_Edit | CPF_DisableEditOnInstance → accessible for get, CannotEditInstance on non-templates.
	UPROPERTY(EditDefaultsOnly, Category="ToolsetTest")
	bool DefaultsOnlyProperty;

	// CPF_Edit | CPF_DisableEditOnTemplate → accessible for get, CannotEditTemplate on templates (CDOs).
	UPROPERTY(EditInstanceOnly, Category="ToolsetTest")
	bool InstanceOnlyProperty;
};

USTRUCT(BlueprintType)
struct FToolsetJsonTest
{
	GENERATED_BODY()
public:
	UPROPERTY()
	TObjectPtr<UAsyncFunctionResult> TestToolCallAsyncResult;
};

// ---------------------------------------------------------------------------
// Test fixtures for SetObjectProperties container notification tests
// ---------------------------------------------------------------------------

/** Inner struct used for nested container notification tests. */
USTRUCT(BlueprintType)
struct FToolsetLibraryInnerStruct
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TArray<int32> InnerItems;
};

/** Struct used for sibling-property notification tests (plain field + array in same struct). */
USTRUCT(BlueprintType)
struct FToolsetLibraryTestStruct
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	FString Name;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TArray<int32> Items;
};

/**
 * Two-level nested struct used for verifying that the unmatched-key path builder reports
 * the full chain (Outer.Inner.unmatchedKey) and that the per-chain-depth path is collision-free
 * when the same field name appears at multiple struct levels.
 */
USTRUCT(BlueprintType)
struct FToolsetLibraryNestedStruct
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	FString Name;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	FToolsetLibraryTestStruct Inner;
};

/** Inner struct with a transient member, for verifying that conversion to JSON keeps transient members. */
USTRUCT(BlueprintType)
struct FToolsetTransientInnerStruct
{
	GENERATED_BODY()
public:
	UPROPERTY(Transient, BlueprintReadWrite, Category="ToolsetTest")
	int32 TransientValue = 0;
};

/** Struct with a transient member and a nested struct with one, for verifying that conversion to JSON keeps transient members at any depth. */
USTRUCT(BlueprintType)
struct FToolsetTransientStruct
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	int32 Value = 0;

	UPROPERTY(Transient, BlueprintReadWrite, Category="ToolsetTest")
	int32 TransientValue = 0;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	FToolsetTransientInnerStruct Inner;
};

/**
 * Element type of UToolsetContainerTestObject::Codes, whose own static array shares that name. Lets
 * "Codes[1].Codes" test that a leaf's static-array-ness comes from its own segment rather than from
 * a name lookup that would collide with the outer array's subscript.
 */
USTRUCT(BlueprintType)
struct FToolsetLibraryStaticArrayCollisionInner
{
	GENERATED_BODY()
public:
	// UHT rejects BlueprintReadWrite on a static array; CPF_Edit alone satisfies the read gate.
	UPROPERTY(EditAnywhere, Category="ToolsetTest")
	int32 Codes[4] = {0, 0, 0, 0};
};

/**
 * Element type for a struct-element TSet. A set needs GetTypeHash, which rules out the other inner
 * structs here (they hold containers), and a struct element is what makes a set root capable of
 * returning a subtree - the case that distinguishes "a set is elided like an array" from "a set is
 * refused", where an int32 element would bottom out either way.
 */
USTRUCT(BlueprintType)
struct FToolsetLibraryHashableStruct
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	int32 Id = 0;

	bool operator==(const FToolsetLibraryHashableStruct& Other) const { return Id == Other.Id; }
};

FORCEINLINE uint32 GetTypeHash(const FToolsetLibraryHashableStruct& Value)
{
	return ::GetTypeHash(Value.Id);
}

/** One captured PostEditChangeChainProperty event. */
struct FRecordedChangeEvent
{
	EPropertyChangeType::Type ChangeType = EPropertyChangeType::Unspecified;
	/** GetName() of the innermost active property in the chain. */
	FString ActivePropertyName;
	/** GetName() of the outermost (UObject member) property in the chain. */
	FString MemberPropertyName;
	/** Element index per container property name, from the event's ArrayIndicesPerObject map. */
	TMap<FString, int32> ElementIndices;
};

/**
 * Mode enum reused by the EditCondition fixture and by the container's EnumField wrong-type
 * tests. Declared here (above its first use) so EnumField can reference it.
 */
UENUM()
enum class EToolsetEditCondMode : uint8
{
	Off,
	On,
};

/** A map value holding a property bag, so a bag can be set through a container element and a struct field. */
USTRUCT(BlueprintType)
struct FToolsetLibraryBagHolderStruct
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	FInstancedPropertyBag Properties;
};

/** Test UObject that records every PostEditChangeChainProperty call for inspection. */
UCLASS(MinimalAPI)
class UToolsetContainerTestObject : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TArray<int32> IntArray;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TSet<int32> IntSet;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TSet<FToolsetLibraryHashableStruct> StructSet;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TMap<FString, int32> IntMap;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TMap<FString, FToolsetLibraryInnerStruct> StructMap;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	FToolsetLibraryTestStruct StructProp;

	/** Overridden as a whole on any object that tracks overrides, as a prefab component's always-overridden properties are. */
	UPROPERTY(BlueprintReadWrite, ExperimentalAlwaysOverriden, Category="ToolsetTest")
	FToolsetLibraryTestStruct AlwaysOverriddenStruct;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TArray<FToolsetLibraryInnerStruct> OuterArray;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	FToolsetLibraryNestedStruct NestedStruct;

	// Container whose element type has a nested struct of its own, unlike OuterArray's element. Gives
	// a depth test something to prune below a container's element type.
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TArray<FToolsetLibraryNestedStruct> NestedStructArray;

	/**
	 * Bare object reference used to exercise the ReferenceConverter rejection path through
	 * SetObjectProperties (i.e. to verify the GConverterRejectedInput RAII guard via the
	 * end-to-end API). The property must be BlueprintReadWrite so PropertyAccessUtil grants
	 * write access; the converter's class-resolution branch then runs and can reject.
	 */
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TObjectPtr<UObject> RefObj;

	// FTransform has a registered FToolsetJsonConverter (FToolsetTransformConverter), so
	// ToolsetJson serializes it via its {translation, rotation (a rotator), scale3D} schema
	// rather than the native FProperty layout, whose rotation is a quaternion. Used to verify that struct properties /
	// container elements with a custom importer skip field-by-field recursion.
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	FTransform TransformProp;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TArray<FTransform> TransformArray;

	// FLinearColor has a registered FToolsetJsonConverter (FToolsetColorConverter), used to verify
	// that color shape typos surface a converter-sourced diagnostic with the (...) elision sentinel.
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	FLinearColor LinearColorProp = FLinearColor::Black;

	// Scalar fields for tests that feed a property a JSON value of the wrong type.
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	bool BoolFlag = false;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	int32 IntField = 0;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	uint8 ByteField = 0;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	int64 Int64Field = 0;

	// UHT rejects BlueprintReadWrite on uint64; CPF_Edit alone satisfies the write gate.
	UPROPERTY(EditAnywhere, Category="ToolsetTest")
	uint64 UInt64Field = 0;

	// Keywords give the listing name filter a second name to match that the wire key does not carry.
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest", meta=(Keywords="Magnitude"))
	float FloatField = 0.f;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	EToolsetEditCondMode EnumField = EToolsetEditCondMode::Off;

	// Static C-array: bounded by ArrayDim rather than a FScriptArrayHelper, so it exercises the
	// resolver's other bounds check. UHT rejects BlueprintReadWrite here; CPF_Edit alone satisfies
	// the read gate.
	UPROPERTY(EditAnywhere, Category="ToolsetTest")
	int32 FixedArray[4];

	// Shares its name with the static array inside its own element type, so "Codes[1].Codes" must
	// return that inner array whole rather than one scalar misread from this array's subscript.
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TArray<FToolsetLibraryStaticArrayCollisionInner> Codes;

	// FInstancedStruct: the converter recurses into the contained struct type rather than handing
	// it to a registered converter, so unknown keys inside it are reported. (Instanced
	// FObjectProperty is NOT - the ReferenceConverter intercepts all object properties.)
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	FInstancedStruct InstancedStructProp;

	// FInstancedPropertyBag: the converter writes the bag's own properties, so its values are set by name.
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	FInstancedPropertyBag PropertyBagProp;

	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TMap<FString, FToolsetLibraryBagHolderStruct> BagHolderMap;

	// Its keys are written to JSON with hyphens, unlike their export text.
	UPROPERTY(BlueprintReadWrite, Category="ToolsetTest")
	TMap<FGuid, FToolsetLibraryTestStruct> GuidKeyedMap;

	TArray<FRecordedChangeEvent> RecordedNotifications;

	void ResetNotifications() { RecordedNotifications.Reset(); }

#if WITH_EDITOR
	virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& Event) override;
#endif
};

/**
 * Fixture exercising the property-set access gate: a CanEditChange C++ override plus EditCondition
 * metadata in bool and enum forms. bGateEnabled drives both the EditCondition expressions and the
 * CanEditChange decision for GatedByCanEditChange.
 */
UCLASS(MinimalAPI)
class UToolsetEditCondTestObject : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category="ToolsetTest")
	bool bGateEnabled = false;

	UPROPERTY(EditAnywhere, Category="ToolsetTest")
	EToolsetEditCondMode Mode = EToolsetEditCondMode::Off;

	/** Editable only while bGateEnabled is true. */
	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(EditCondition="bGateEnabled"))
	int32 GatedByBool = 0;

	/** Editable only while Mode == On. */
	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(EditCondition="Mode == EToolsetEditCondMode::On"))
	int32 GatedByEnum = 0;

	/** Editable only when CanEditChange allows it (mirrors bGateEnabled). */
	UPROPERTY(EditAnywhere, Category="ToolsetTest")
	int32 GatedByCanEditChange = 0;

	/** Always editable; control case. */
	UPROPERTY(EditAnywhere, Category="ToolsetTest")
	int32 AlwaysEditable = 0;

	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(EditCondition="bGateEnabled"))
	TArray<int32> GatedArray;

	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(EditCondition="bGateEnabled"))
	TObjectPtr<UObject> GatedObject;

	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(EditCondition="bGateEnabled"))
	FString GatedString;

	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(EditCondition="bGateEnabled"))
	double GatedDouble = 0.0;

#if WITH_EDITOR
	virtual bool CanEditChange(const FProperty* InProperty) const override;
#endif
};

/** Fixture for the declared-bounds check of SetObjectProperties: ClampMin/ClampMax on numbers, MaxLength on text. */
UCLASS(MinimalAPI)
class UToolsetBoundsTestObject : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(ClampMin="0", ClampMax="10"))
	int32 BoundedInt = 5;

	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(ClampMin="0.5"))
	float MinOnlyFloat = 1.0f;

	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(ClampMax="100"))
	double MaxOnlyDouble = 1.0;

	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(ClampMax="0.1"))
	float DecimalMaxFloat = 0.0f;

	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(MaxLength="8"))
	FString BoundedString;

	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(MaxLength="8"))
	FText BoundedText;

	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(ClampMin="0", ClampMax="10"))
	TArray<int32> BoundedInts;

	UPROPERTY(EditAnywhere, Category="ToolsetTest")
	int32 UnboundedInt = 0;

	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(ClampMin="0", ClampMax="10"))
	TArray<int32> BoundedIntArray;

	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(MaxLength="8"))
	TSet<FString> BoundedStringSet;
};

/** Instanced sub-object that SetObjectProperties edits through its owner's property. Records its own change notifications. */
UCLASS(MinimalAPI, EditInlineNew)
class UToolsetInstancedTestObject : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category="ToolsetTest")
	int32 Value = 0;

	/** A sub-object of this sub-object, so an edit two levels down has two owners to notify. */
	UPROPERTY(EditAnywhere, Instanced, Category="ToolsetTest")
	TObjectPtr<UToolsetInstancedTestObject> Nested;

	TArray<FRecordedChangeEvent> RecordedNotifications;
	/** Member property name of each PreEditChange received, one per entry expected in RecordedNotifications. */
	TArray<FString> RecordedPreChanges;

#if WITH_EDITOR
	virtual void PreEditChange(FProperty* PropertyAboutToChange) override;
	virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& Event) override;
#endif
};

/** Struct holding a scalar next to an instanced sub-object, so its type contains an instanced object property. */
USTRUCT()
struct FToolsetInstancedHolderTestStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="ToolsetTest")
	int32 Count = 0;

	UPROPERTY(EditAnywhere, Instanced, Category="ToolsetTest")
	TObjectPtr<UToolsetInstancedTestObject> InstancedObject;
};

/** Owns editable instanced sub-objects in every property shape the library handles. Records its own change notifications. */
UCLASS(MinimalAPI)
class UToolsetInstancedOwnerTestObject : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Instanced, Category="ToolsetTest")
	TObjectPtr<UToolsetInstancedTestObject> InstancedObject;

	UPROPERTY(EditAnywhere, Instanced, Category="ToolsetTest")
	TOptional<TObjectPtr<UToolsetInstancedTestObject>> OptionalInstancedObject;

	UPROPERTY(EditAnywhere, Category="ToolsetTest")
	FToolsetInstancedHolderTestStruct Holder;

	UPROPERTY(EditAnywhere, Instanced, Category="ToolsetTest")
	TArray<TObjectPtr<UToolsetInstancedTestObject>> InstancedArray;

	UPROPERTY(EditAnywhere, Instanced, Category="ToolsetTest")
	TMap<FString, TObjectPtr<UToolsetInstancedTestObject>> InstancedMap;

	UPROPERTY(EditAnywhere, Instanced, Category="ToolsetTest")
	TObjectPtr<UToolsetInstancedTestObject> FixedInstanced[2];

	UPROPERTY(EditAnywhere, Category="ToolsetTest")
	TArray<FToolsetInstancedHolderTestStruct> HolderArray;

	UPROPERTY(EditAnywhere, Category="ToolsetTest")
	bool bGatedHolderEnabled = false;

	/** Its instanced sub-object is out of reach of the property flags, as the struct it holds is chosen at runtime. */
	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(EditCondition="bGatedHolderEnabled"))
	FInstancedStruct GatedInstancedHolder;

	UPROPERTY(EditAnywhere, Instanced, Category="ToolsetTest", meta=(EditCondition="bGatedHolderEnabled"))
	TObjectPtr<UToolsetInstancedTestObject> GatedInstancedObject;

	UPROPERTY(EditAnywhere, Category="ToolsetTest", meta=(EditCondition="bGatedHolderEnabled"))
	FToolsetLibraryTestStruct GatedStruct;

	TArray<FRecordedChangeEvent> RecordedNotifications;
	/** Member property name of each PreEditChange received, one per entry expected in RecordedNotifications. */
	TArray<FString> RecordedPreChanges;

#if WITH_EDITOR
	virtual void PreEditChange(FProperty* PropertyAboutToChange) override;
	virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& Event) override;
#endif
};

// EnumConverter-specific fixtures (enums, UToolsetJsonEnumDefaultTestObject, FToolsetBScalarStruct)
// live in EnumConverterTest.h, which includes this file for EToolsetEditCondMode.
