// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "PyTestInterface.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Misc/Variant.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/SubclassOf.h"
#include "UObject/ObjectPtr.h"
#include "UObject/ScriptInterface.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "PyTest.generated.h"

/**
 * Delegate to allow testing of the various script delegate features that are exposed to Python wrapped types.
 */
DECLARE_DYNAMIC_DELEGATE_RetVal_OneParam(int32, FPyTestDelegate, int32, InValue);

/**
 * Multicast delegate to allow testing of the various script delegate features that are exposed to Python wrapped types.
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPyTestMulticastDelegate, FString, InStr);

/**
 * Delegate for slate pre/post tick event.
 */
DECLARE_DYNAMIC_DELEGATE_OneParam(FPyTestSlateTickDelegate, float, InDeltaTime);

/**
 * Enum to allow testing of the various UEnum features that are exposed to Python wrapped types.
 */
UENUM(BlueprintType)
enum class EPyTestEnum : uint8
{
	One UMETA(DisplayName = "Says One but my value is Zero"),
	Two,
};

/**
 * Struct to allow testing of the various UStruct features that are exposed to Python wrapped types.
 */
USTRUCT(BlueprintType)
struct FPyTestStruct
{
	GENERATED_BODY()

public:
	FPyTestStruct();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	bool Bool;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	int32 Int;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	float Float;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	EPyTestEnum Enum;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FString String;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FName Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FText Text;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TFieldPath<FProperty> FieldPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TFieldPath<FStructProperty> StructFieldPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TArray<FString> StringArray;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TSet<FString> StringSet;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TMap<FString, int32> StringIntMap;

	UPROPERTY(meta=(DeprecatedProperty, DeprecationMessage="LegacyInt is deprecated. Please use Int instead."))
	int32 LegacyInt_DEPRECATED;

	UPROPERTY(EditInstanceOnly, Category = "Python|Internal")
	bool BoolInstanceOnly;

	UPROPERTY(EditDefaultsOnly, Category = "Python|Internal")
	bool BoolDefaultsOnly;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Python|Internal")
	mutable bool BoolMutable = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TOptional<int32> OptionalInt;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TOptional<FString> OptionalString;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	bool bEditConditionEnabled = false;

	/** Only editable when bEditConditionEnabled is true, to test that the element editors use the same editor property-access gate as set_editor_property */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal", meta = (EditCondition = "bEditConditionEnabled"))
	int32 EditConditionInt = 0;

	/** Only editable on instances, to test that writes to a container within a copy are gated against the object the copy is written back to */
	UPROPERTY(EditInstanceOnly, Category = "Python|Internal")
	TArray<int32> IntArrayInstanceOnly;
};

/**
 * Struct to allow testing of inheritance on Python wrapped types.
 */
USTRUCT(BlueprintType)
struct FPyTestChildStruct : public FPyTestStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	int32 ChildInt = 0;
};

/**
 * Enum to allow testing that PythonType exposes an enum to Python without BlueprintType.
 */
UENUM(meta=(PythonType))
enum class EPyTestPythonTypeEnum : uint8
{
	One,
	Two,
};

/**
 * Struct to allow testing that PythonType exposes a struct to Python without BlueprintType.
 */
USTRUCT(meta=(PythonType))
struct FPyTestPythonTypeStruct
{
	GENERATED_BODY()
};

/**
 * Struct to allow testing that PythonType wins over NotBlueprintType on the same type.
 */
USTRUCT(NotBlueprintType, meta=(PythonType))
struct FPyTestPythonTypeNotBlueprintTypeStruct
{
	GENERATED_BODY()
};

/**
 * Struct to allow testing that PythonType on a parent wins over NotBlueprintType on a child.
 */
USTRUCT(NotBlueprintType)
struct FPyTestNotBlueprintTypeChildStruct : public FPyTestPythonTypeStruct
{
	GENERATED_BODY()
};

/**
 * Struct with no exposed properties, to allow testing that a NotBlueprintType child hides itself from a BlueprintType parent.
 */
USTRUCT(BlueprintType)
struct FPyTestBlueprintTypeParentStruct
{
	GENERATED_BODY()
};

/**
 * Struct to allow testing that NotBlueprintType, with no PythonType on the type or its parents, hides it from Python even when a parent is BlueprintType.
 */
USTRUCT(NotBlueprintType)
struct FPyTestNotBlueprintTypeStruct : public FPyTestBlueprintTypeParentStruct
{
	GENERATED_BODY()

public:
	UPROPERTY()
	int32 Value = 0;
};

/**
 * Struct to allow testing of the PythonType, PythonReadOnly, and PythonReadWrite meta-data.
 */
USTRUCT(meta=(PythonType))
struct FPyTestPythonMetaDataStruct
{
	GENERATED_BODY()

public:
	UPROPERTY(meta=(PythonReadWrite))
	int32 ReadWriteOnly = 0;

	UPROPERTY(meta=(PythonReadOnly))
	int32 ReadOnlyOnly = 0;

	UPROPERTY(meta=(PythonReadWrite))
	bool bEditConditionGate = false;

	UPROPERTY(meta=(PythonReadWrite, EditCondition="bEditConditionGate"))
	int32 GatedByEditCondition = 0;

	UPROPERTY()
	int32 Untagged = 0;
};

/**
 * Struct to allow testing that a property with PythonReadOnly/PythonReadWrite exports its struct, as BlueprintReadWrite would (without PythonType or BlueprintType).
 */
USTRUCT()
struct FPyTestPythonMetaDataOnlyStruct
{
	GENERATED_BODY()

public:
	UPROPERTY(meta=(PythonReadWrite))
	int32 Value = 0;
};

/**
 * Struct to allow testing that objects referenced from structs held by Python are kept alive.
 */
USTRUCT(BlueprintType)
struct FPyTestObjectRefStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TObjectPtr<UObject> Object;
};

/**
 * Struct to allow testing of sets of structs.
 */
USTRUCT(BlueprintType)
struct FPyTestHashableStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	int32 Int = 0;

	UPROPERTY(EditInstanceOnly, Category = "Python|Internal")
	bool BoolInstanceOnly = false;

	UPROPERTY(EditDefaultsOnly, Category = "Python|Internal")
	bool BoolDefaultsOnly = false;

	bool operator==(const FPyTestHashableStruct& InOther) const
	{
		return Int == InOther.Int
			&& BoolInstanceOnly == InOther.BoolInstanceOnly
			&& BoolDefaultsOnly == InOther.BoolDefaultsOnly;
	}

	friend uint32 GetTypeHash(const FPyTestHashableStruct& InStruct)
	{
		return ::GetTypeHash(InStruct.Int);
	}
};

template<>
struct TStructOpsTypeTraits<FPyTestHashableStruct> : public TStructOpsTypeTraitsBase2<FPyTestHashableStruct>
{
	enum
	{
		WithIdenticalViaEquality = true,
	};
};

/**
 * Function library containing methods that should be hoisted onto the test struct in Python.
 */
UCLASS()
class UPyTestStructLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

	UFUNCTION(BlueprintPure, Category = "Python|Internal", meta=(ScriptMethod="IsBoolSet;IsBoolSetOld"))
	static bool IsBoolSet(const FPyTestStruct& InStruct);

	UFUNCTION(BlueprintPure, Category = "Python|Internal", meta=(ScriptMethod, DeprecatedFunction, DeprecationMessage="LegacyIsBoolSet is deprecated. Please use IsBoolSet instead."))
	static bool LegacyIsBoolSet(const FPyTestStruct& InStruct);

	UFUNCTION(BlueprintPure, Category = "Python|Internal", meta=(ScriptConstant="ConstantValue", ScriptConstantHost="/Script/PythonScriptPlugin.PyTestStruct"))
	static int32 GetConstantValue();

	UFUNCTION(BlueprintCallable, Category = "Python|Internal", meta=(ScriptMethod, ScriptMethodSelfReturn, ScriptOperator="+;+="))
	static FPyTestStruct AddInt(const FPyTestStruct& InStruct, const int32 InValue);

	UFUNCTION(BlueprintCallable, Category = "Python|Internal", meta=(ScriptMethod, ScriptMethodSelfReturn, ScriptOperator="+;+="))
	static FPyTestStruct AddFloat(const FPyTestStruct& InStruct, const float InValue);

	UFUNCTION(BlueprintCallable, Category = "Python|Internal", meta=(ScriptMethod, ScriptMethodSelfReturn, ScriptOperator="+;+="))
	static FPyTestStruct AddStr(const FPyTestStruct& InStruct, const FString& InValue);

	UFUNCTION(BlueprintCallable, Category = "Python|Internal", meta=(ScriptMethod, ScriptMethodMutable))
	static void SetBoolMutable(const FPyTestStruct& InStruct);

	UFUNCTION(BlueprintCallable, Category = "Python|Internal", meta=(ScriptMethod, ScriptMethodMutable))
	static void ClearBoolMutable(const FPyTestStruct& InStruct);

	UFUNCTION(BlueprintCallable, Category = "Python|Internal", meta=(ScriptMethod, ScriptMethodMutable))
	static void SetBoolMutableViaRef(UPARAM(ref) FPyTestStruct& InStruct);

	UFUNCTION(BlueprintCallable, Category = "Python|Internal", meta=(ScriptMethod, ScriptMethodMutable))
	static void ClearBoolMutableViaRef(UPARAM(ref) FPyTestStruct& InStruct);

	UFUNCTION(BlueprintCallable, Category = "Python|Internal", meta=(ScriptMethod, ScriptMethodMutable, ScriptMethodNotifyOwner))
	static void SetBoolMutableNotifyOwner(UPARAM(ref) FPyTestStruct& InStruct);

	UFUNCTION(BlueprintCallable, Category = "Python|Internal", meta=(ScriptMethod, ScriptMethodMutable, ScriptMethodNotifyOwner))
	static void ClearBoolMutableNotifyOwner(UPARAM(ref) FPyTestStruct& InStruct);
};

/**
 * Struct to allow testing of class sparse data on a Python exposed type.
 */
USTRUCT(BlueprintType)
struct FPyTestClassSparseData
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Python|Internal")
	int32 IntFromSparseData = 0;

	UPROPERTY(EditDefaultsOnly, Category = "Python|Internal")
	bool bSparseEditConditionEnabled = false;

	/** Only editable when bSparseEditConditionEnabled is true, to test that writes to sparse class data are gated against the sparse class data */
	UPROPERTY(EditDefaultsOnly, Category = "Python|Internal", meta = (EditCondition = "bSparseEditConditionEnabled"))
	TArray<int32> SparseEditConditionArray;
};

/**
 * Object to allow testing of the various UObject features that are exposed to Python wrapped types.
 */
UCLASS(Blueprintable, SparseClassDataTypes = PyTestClassSparseData)
class UPyTestObject : public UObject, public IPyTestChildInterface, public IPyTestOtherInterface
{
	GENERATED_BODY()

public:
	UPyTestObject();

	UPROPERTY(meta=(PythonReadWrite))
	int32 PythonReadWriteInt = 0;

	UPROPERTY(meta=(PythonReadOnly))
	int32 PythonReadOnlyInt = 0;

	UPROPERTY(meta=(PythonReadWrite))
	FVariant VariantProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	bool Bool;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	int32 Int;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	float Float;

	/** Properties of each numeric type, to test conversions at the limits of each type */
	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	int8 Int8 = 0;

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	uint8 UInt8 = 0;

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	int16 Int16 = 0;

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	uint16 UInt16 = 0;

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	uint32 UInt32 = 0;

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	int64 Int64 = 0;

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	uint64 UInt64 = 0;

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	double Double = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	EPyTestEnum Enum;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FString String;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FName Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FText Text;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TFieldPath<FProperty> FieldPath = TFieldPath<FProperty>(FPyTestStruct::StaticStruct()->FindPropertyByName(TEXT("StringArray")));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TFieldPath<FStructProperty> StructFieldPath = TFieldPath<FStructProperty>(CastField<FStructProperty>(UPyTestObject::GetClass()->FindPropertyByName(TEXT("Struct"))));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TArray<FString> StringArray;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TSet<FString> StringSet;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TMap<FString, int32> StringIntMap;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FPyTestDelegate Delegate;

	UPROPERTY(EditAnywhere, BlueprintAssignable, Category = "Python|Internal")
	FPyTestMulticastDelegate MulticastDelegate;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FPyTestStruct Struct;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Python|Internal")
	FPyTestStruct ReadOnlyStruct;

	UPROPERTY(meta=(PythonReadOnly))
	FPyTestStruct PythonReadOnlyStruct;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TArray<FPyTestStruct> StructArray;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Python|Internal")
	TArray<FPyTestStruct> ReadOnlyStructArray;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Python|Internal")
	TArray<FPyTestStruct> DefaultsOnlyStructArray;

	// Static arrays aren't supported by Blueprint, so this is only accessible via get_editor_property
	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	FPyTestStruct StructFixedArray[2];

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TMap<FString, FPyTestStruct> StructMap;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TSet<FPyTestHashableStruct> StructSet;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FPyTestChildStruct ChildStruct;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FInstancedStruct InstancedStruct;

	UPROPERTY(EditInstanceOnly, Category = "Python|Internal")
	bool BoolInstanceOnly;

	UPROPERTY(EditDefaultsOnly, Category = "Python|Internal")
	bool BoolDefaultsOnly;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TOptional<int32> OptionalInt;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TOptional<FString> OptionalString;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	bool bEditConditionEnabled = false;

	/** Only editable when bEditConditionEnabled is true, to test that the element editors use the same editor property-access gate as set_editor_property */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal", meta = (EditCondition = "bEditConditionEnabled"))
	int32 EditConditionInt = 0;

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	TOptional<FPyTestStruct> OptionalStruct;

	/** Number of change notifications received (only updated in editor builds) */
	UPROPERTY(Transient, VisibleAnywhere, BlueprintReadOnly, Category = "Python|Internal")
	int32 ChangeNotifyCount;

	/** Member property of the last change notification received (only updated in editor builds) */
	UPROPERTY(Transient, VisibleAnywhere, BlueprintReadOnly, Category = "Python|Internal")
	FName LastChangeNotifyPropertyName;

	/** Element index of the last change notification received, or INDEX_NONE if it had no element index (only updated in editor builds) */
	UPROPERTY(Transient, VisibleAnywhere, BlueprintReadOnly, Category = "Python|Internal")
	int32 LastChangeNotifyIndex;

	/** If true, the next pre-change notification for StructArray, StructMap or StructSet modifies that container, to allow testing that element editors detect changes made by notification handlers (only used in editor builds) */
	UPROPERTY(Transient, EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	bool bModifyContainerOnPreEditChange;

	/** A property bag, to test editing one in place (and its change notifications) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FInstancedPropertyBag BagProp;

#if WITH_EDITOR
	//~ UObject interface
	virtual void PreEditChange(FProperty* PropertyAboutToChange) override;
	virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent) override;
#endif

	UFUNCTION(BlueprintImplementableEvent, Category = "Python|Internal")
	int32 FuncBlueprintImplementable(const int32 InValue) const;

	UFUNCTION(BlueprintImplementableEvent, Category = "Python|Internal")
	bool FuncBlueprintImplementablePackedGetter(int32& OutValue) const;

	UFUNCTION(BlueprintNativeEvent, Category = "Python|Internal")
	int32 FuncBlueprintNative(const int32 InValue) const;

	UFUNCTION(BlueprintNativeEvent, Category = "Python|Internal")
	void FuncBlueprintNativeRef(UPARAM(ref) FPyTestStruct& InOutStruct) const;

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	int32 CallFuncBlueprintImplementable(const int32 InValue) const;

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	bool CallFuncBlueprintImplementablePackedGetter(int32& OutValue) const;

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	int32 CallFuncBlueprintNative(const int32 InValue) const;

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	void CallFuncBlueprintNativeRef(UPARAM(ref) FPyTestStruct& InOutStruct) const;

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	void FuncTakingPyTestStruct(const FPyTestStruct& InStruct) const;

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	void FuncTakingPyTestChildStruct(const FPyTestChildStruct& InStruct) const;

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	FInstancedStruct FuncTakingInstancedStruct(const FInstancedStruct& InStruct) const;

	UFUNCTION(meta = (PythonCallable), Category = "Python|Internal")
	FVariant FuncTakingVariant(const FVariant& InVariant) const;

	/** @return Variants that hold a value with no Python form: an enum, a network GUID and a custom type */
	UFUNCTION(meta = (PythonCallable), Category = "Python|Internal")
	static TArray<FVariant> GetVariantsWithNoPythonForm();

	UFUNCTION(BlueprintCallable, Category = "Python|Internal", meta=(DeprecatedFunction, DeprecationMessage="LegacyFuncTakingPyTestStruct is deprecated. Please use FuncTakingPyTestStruct instead."))
	void LegacyFuncTakingPyTestStruct(const FPyTestStruct& InStruct) const;

	// Exported to Python via PythonCallable alone, with no BlueprintCallable.
	UFUNCTION(meta=(PythonCallable))
	int32 FuncPythonCallableOnly(const int32 InValue) const;

	/** Has parameters named after function documentation and display meta-data keys, which must not become their defaults. */
	UFUNCTION(Category = "Python|Internal", meta=(PythonCallable, DisplayName="Func Display Name", ShortToolTip="Func short tooltip", Keywords="Func keywords", CompactNodeTitle="Func", InValue="7"))
	void FuncTakingMetaDataNamedParams(const FString& Comment, const FString& ToolTip, const FString& ShortToolTip, const FString& DisplayName, const FString& Category, const FString& Keywords, const FString& CompactNodeTitle, const int32 InValue) const;

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	void FuncTakingPyTestStructDefault(const FPyTestStruct& InStruct = FPyTestStruct());

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	int32 FuncTakingPyTestDelegate(const FPyTestDelegate& InDelegate, const int32 InValue) const;

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	void FuncTakingFieldPath(const TFieldPath<FProperty>& InFieldPath); // UHT couldn't parse any default value for the FieldPath.

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	int32 DelegatePropertyCallback(const int32 InValue) const;

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	void MulticastDelegatePropertyCallback(FString InStr) const;

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	static TArray<int32> ReturnArray();

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	static TSet<int32> ReturnSet();

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	static TMap<int32, bool> ReturnMap();

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	static TFieldPath<FProperty> ReturnFieldPath();

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	static void EmitScriptError();

	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	static void EmitScriptWarning();

	/** Emit a script warning and then a script error from a single call */
	UFUNCTION(BlueprintCallable, Category = "Python|Internal")
	static void EmitScriptWarningThenError();

	UFUNCTION(BlueprintPure, Category = "Python|Internal", meta=(ScriptConstant="ConstantValue"))
	static int32 GetConstantValue();

	virtual int32 FuncInterface(const int32 InValue) const override;
	virtual int32 FuncInterfaceChild(const int32 InValue) const override;
	virtual int32 FuncInterfaceOther(const int32 InValue) const override;
};

/**
 * Object to allow testing of inheritance on Python wrapped types.
 */
UCLASS(Blueprintable)
class UPyTestChildObject : public UPyTestObject
{
	GENERATED_BODY()
};

/**
 * Struct holding an optional reference, to allow testing of the checks applied when Python writes a reference held by a struct that is copied in as a whole.
 */
USTRUCT(BlueprintType)
struct FPyTestOptionalObjectRefStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	TOptional<TObjectPtr<UObject>> Object;
};

/**
 * Struct holding a soft reference, to allow testing of the checks applied when Python writes a soft reference held by a struct that is copied in as a whole.
 */
USTRUCT(BlueprintType)
struct FPyTestSoftObjectRefStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TSoftObjectPtr<UObject> Object;
};

/**
 * Struct with a property that is not exported to Python, to allow testing that it is not found by name either.
 */
USTRUCT(BlueprintType)
struct FPyTestNoExportStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	int32 Shown = 2;

	UPROPERTY(EditAnywhere, Category = "Python|Internal", meta = (ScriptNoExport))
	int32 Hidden = 3;
};

/**
 * Object holding every kind of reference property, and containers of references, to allow testing of the checks applied when Python writes a reference.
 */
UCLASS()
class UPyTestReferenceObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TObjectPtr<UObject> ObjectProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TSubclassOf<UObject> ClassProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TSoftObjectPtr<UObject> SoftObjectProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TSoftClassPtr<UObject> SoftClassProp;

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	TWeakObjectPtr<UObject> WeakObjectProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TScriptInterface<IPyTestInterface> InterfaceProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FPyTestObjectRefStruct StructProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TArray<TObjectPtr<UObject>> ObjectArray;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TArray<FPyTestObjectRefStruct> StructArray;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TSet<TObjectPtr<UObject>> ObjectSet;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TMap<FString, TObjectPtr<UObject>> ObjectMap;

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	TObjectPtr<UObject> FixedObjectArray[2];

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	TOptional<TObjectPtr<UObject>> OptionalObjectProp;

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	FPyTestOptionalObjectRefStruct OptionalStructProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FInstancedStruct InstancedStructProp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Python|Internal")
	FInstancedStruct ReadOnlyInstancedStructProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TArray<FInstancedStruct> InstancedStructArray;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Python|Internal")
	TArray<TObjectPtr<UObject>> ReadOnlyObjectArray;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Python|Internal")
	TSet<TObjectPtr<UObject>> ReadOnlyObjectSet;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Python|Internal")
	TMap<FString, TObjectPtr<UObject>> ReadOnlyObjectMap;

	UPROPERTY(VisibleAnywhere, Category = "Python|Internal")
	TObjectPtr<UObject> ReadOnlyFixedObjectArray[2];

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FSoftObjectPath SoftObjectPathProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FSoftClassPath SoftClassPathProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TArray<FSoftObjectPath> SoftObjectPathArray;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FPyTestSoftObjectRefStruct SoftStructProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FInstancedPropertyBag BagProp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Python|Internal")
	FInstancedPropertyBag ReadOnlyBagProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal", meta = (FixedLayout))
	FInstancedPropertyBag FixedLayoutBagProp;

	/** Not exported to Python, though editable, so not found by name either */
	UPROPERTY(EditAnywhere, Category = "Python|Internal", meta = (ScriptNoExport))
	int32 NoExportProp = 1;

	UPROPERTY(EditAnywhere, Category = "Python|Internal")
	FPyTestNoExportStruct NoExportStructProp;
};

/**
 * Object to test deprecation of Python wrapped types.
 */
UCLASS(Blueprintable, deprecated, meta=(DeprecationMessage="LegacyPyTestObject is deprecated. Please use PyTestObject instead."))
class UDEPRECATED_LegacyPyTestObject : public UPyTestObject
{
	GENERATED_BODY()
};

/**
 * Function library containing methods that should be hoisted onto the test object in Python.
 */
UCLASS()
class UPyTestObjectLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

	UFUNCTION(BlueprintPure, Category = "Python|Internal", meta=(ScriptMethod="IsBoolSet"))
	static bool IsBoolSet(const UPyTestObject* InObj);

	UFUNCTION(BlueprintPure, Category = "Python|Internal", meta=(ScriptConstant="OtherConstantValue", ScriptConstantHost="/Script/PythonScriptPlugin.PyTestObject"))
	static int32 GetOtherConstantValue();
};

/**
 * This class along with UPyTestVectorDelegate verify that 2 UObjects with the same delegate name/type, do not collide.
 */
UCLASS(Blueprintable)
class UPyTestStructDelegate : public UObject
{
	GENERATED_BODY()

public:
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnNameCollisionDelegate, const FPyTestStruct&, PyStruct);

	/** Called when a new item is selected in the combobox. */
	UPROPERTY(BlueprintAssignable, Category = "Python|Internal")
	FOnNameCollisionDelegate OnNameCollisionTestDelegate; // Same prop name and type name as UPyTestVectorDelegate::FOnNameCollisionTestDelegate, but different params.
};

/**
 * This class along with UPyTestStructDelegate verify that 2 UObjects with the same delegate name/type, do not collide.
 */
UCLASS(Blueprintable)
class UPyTestVectorDelegate : public UObject
{
	GENERATED_BODY()

public:
	DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnNameCollisionDelegate, const FVector2D&, Vec);

	/** Called when a new item is selected in the combobox. */
	UPROPERTY(BlueprintAssignable, Category = "Python|Internal")
	FOnNameCollisionDelegate OnNameCollisionTestDelegate; // Same prop name and type name as UPyTestStructDelegate::FOnNameCollisionTestDelegate, but different params.
};


/* Used to verify if the generated Python stub is correctly type-hinted (if type hint is enabled). The stub is generated
 * in the project intermediate folder when the Python developer mode is enabled (Editor preferences). The type hints can
 * be checked in the stub itself or PythonScriptPlugin/Content/Python/test_type_hints.py can be loaded in a Python IDE that
 * supports type checking and look at the code to verify that there is not problems with the types.
 */
UCLASS(Blueprintable)
class UPyTestTypeHint : public UObject
{
	GENERATED_BODY()

public:
	//
	// Check type hinted init methods.
	//

	UPyTestTypeHint();
	UPyTestTypeHint(bool bParam1, int32 Param2, float Param3, const FString& Param4 = "Hi", const FText& Param5 = FText());

	//
	// Check type hinted constants
	//

	UFUNCTION(BlueprintPure, Category = "Python|Internal", meta=(ScriptConstant="StrConst"))
	static FString GetStringConst();

	UFUNCTION(BlueprintPure, Category = "Python|Internal", meta=(ScriptConstant="IntConst"))
	static int32 GetIntConst();

	//
	// Check type hinted properties (setter/getter)
	//

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	bool BoolProp = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	int32 IntProp = 32;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	float FloatProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	EPyTestEnum EnumProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FString StringProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FName NameProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FText TextProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TFieldPath<FProperty> FieldPathProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FPyTestStruct StructProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TObjectPtr<UPyTestObject> ObjectProp = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TArray<FString> StrArrayProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TArray<FName> NameArrayProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TArray<FText> TextArrayProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TArray<TObjectPtr<UObject>> ObjectArrayProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TSet<FString> SetProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	TMap<int32, FString> MapProp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FPyTestDelegate DelegateProp;

	UPROPERTY(EditAnywhere, BlueprintAssignable, Category = "Python|Internal")
	FPyTestMulticastDelegate MulticastDelegateProp;

	//
	// Check type hinted methods.
	//

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	bool CheckBoolTypeHints(bool bParam1, bool bParam2 = true, bool bParam3 = false);

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	int32 CheckIntegerTypeHints(uint8 Param1, int32 Param2 = 4, int64 Param3 = 5);

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	double CheckFloatTypeHints(float Param1, double Param2, float Param3 = -3.3f, double Param4 = 4.4);

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	EPyTestEnum CheckEnumTypeHints(EPyTestEnum Param1, EPyTestEnum Param2 = EPyTestEnum::One);

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	FString CheckStringTypeHints(const FString& Param1, const FString& Param2 = TEXT("Hi"));

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	FName CheckNameTypeHints(const FName& Param1, const FName& Param2 = FName(TEXT("Hi")));

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	FText CheckTextTypeHints(const FText& Param1, const FText& Param2 = INVTEXT("Hi"));

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	TFieldPath<FProperty> CheckFieldPathTypeHints(const TFieldPath<FProperty> Param1);

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	FPyTestStruct CheckStructTypeHints(const FPyTestStruct& Param1, const FPyTestStruct& Param2 = FPyTestStruct());

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	UPyTestObject* CheckObjectTypeHints(const UPyTestObject* Param1, const UPyTestObject* Param4 = nullptr);

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	TArray<FText> CheckArrayTypeHints(const TArray<FString>& Param1, const TArray<FName>& Param2, const TArray<FText>& Param3, const TArray<UObject*>& Param4);

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	TSet<FName> CheckSetTypeHints(const TSet<FString>& Param1, const TSet<FName>& Param2, const TSet<UObject*>& Param3);

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	TMap<FString, UObject*> CheckMapTypeHints(const TMap<int, FString>& Param1, const TMap<int, FName>& Param2, const TMap<int, FText>& Param3, const TMap<int, UObject*>& Param4);

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	FPyTestDelegate& CheckDelegateTypeHints(const FPyTestDelegate& Param1);

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	static bool CheckStaticFunction(bool Param1, int32 Param2, double Param3, const FString& Param4);

	UFUNCTION(BlueprintPure, Category = "Python|Internal")
	static int CheckTupleReturnType(UPARAM(ref) FString& InOutString);

	//
	// Members to facilitate testing particular Python API.
	//

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Python|Internal")
	FPyTestSlateTickDelegate SlateTickDelegate;
};

