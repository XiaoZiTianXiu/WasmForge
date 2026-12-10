// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Math/Vector.h"
#include "StateTreeDelegate.h"
#include "StateTreeEditorData.h"
#include "StateTreePropertyRef.h"
#include "StateTreePropertyFunctionBase.h"
#include "StateTreeTypes.h"
#include "StateTreeTaskBase.h"
#include "UObject/Object.h"
#include "StateTreeBindingExtensionTestTypes.generated.h"

class AActor;

UCLASS(HideDropdown, Transient, NotBlueprintable)
class UStateTreeBindingExtensionTestInstance : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = Parameter)
	int32 Value = 17;

	UPROPERTY(EditAnywhere, Category = Parameter)
	int32 TargetValue = 0;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bBoolValue = false;

	UPROPERTY(EditAnywhere, Category = Parameter)
	TObjectPtr<AActor> Actor;

	UPROPERTY()
	int32 UnbindableValue = 0;

	UPROPERTY(EditAnywhere, Category = Parameter)
	FVector Vector = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (BaseStruct = "/Script/CoreUObject.Vector"))
	FStateTreeStructRef StructRef;

	UPROPERTY(EditAnywhere, Category = Parameter)
	FStateTreeDelegateListener Listener;

	UPROPERTY(EditAnywhere, Category = Parameter)
	FStateTreeDelegateDispatcher Dispatcher;

	UPROPERTY(EditAnywhere, Category = Parameter)
	int32 FixedValues[2] = { 7, 42 };

	UPROPERTY(EditAnywhere, Category = Parameter, meta = (RefType = "/Script/CoreUObject.Vector"))
	FStateTreePropertyRef VectorRef;
};

USTRUCT(meta = (Hidden))
struct FStateTreeBindingExtensionTestTask : public FStateTreeTaskBase
{
	GENERATED_BODY()

	virtual const UStruct* GetInstanceDataType() const override
	{
		return UStateTreeBindingExtensionTestInstance::StaticClass();
	}
};

USTRUCT()
struct FStateTreeBindingExtensionTestFunctionInstance
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Input)
	int32 Input = 0;

	UPROPERTY(EditAnywhere, Category = Output)
	int32 Result = 0;
};

USTRUCT(meta = (Hidden))
struct FStateTreeBindingExtensionTestFunction : public FStateTreePropertyFunctionBase
{
	GENERATED_BODY()

	virtual const UStruct* GetInstanceDataType() const override
	{
		return FStateTreeBindingExtensionTestFunctionInstance::StaticStruct();
	}
};

USTRUCT()
struct FStateTreeBindingExtensionTestChangedFunctionInstance
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Input)
	int32 Input = 0;

	UPROPERTY(EditAnywhere, Category = Output)
	FVector Result = FVector::ZeroVector;
};

USTRUCT(meta = (Hidden))
struct FStateTreeBindingExtensionTestChangedFunction : public FStateTreePropertyFunctionBase
{
	GENERATED_BODY()

	virtual const UStruct* GetInstanceDataType() const override
	{
		return FStateTreeBindingExtensionTestChangedFunctionInstance::StaticStruct();
	}
};

UCLASS(HideDropdown, Transient)
class UStateTreeBindingExtensionTestEditorData : public UStateTreeEditorData
{
	GENERATED_BODY()

public:
	mutable int32 PropertyFunctionEnumerations = 0;
	mutable int32 DescriptorLookups = 0;
	mutable int32 DataViewLookups = 0;
	mutable TMap<FGuid, int32> DataViewLookupsByID;

	virtual bool GetBindingDataViewByID(const FGuid StructID, FPropertyBindingDataView& OutDataView) const override
	{
		++DataViewLookups;
		++DataViewLookupsByID.FindOrAdd(StructID);
		return Super::GetBindingDataViewByID(StructID, OutDataView);
	}

	virtual bool GetBindableStructByID(const FGuid StructID, TInstancedStruct<FPropertyBindingBindableStructDescriptor>& OutStructDesc) const override
	{
		++DescriptorLookups;
		return Super::GetBindableStructByID(StructID, OutStructDesc);
	}

	virtual EStateTreeVisitor EnumerateBindablePropertyFunctionNodes(TFunctionRef<EStateTreeVisitor(
		const UScriptStruct*, const FStateTreeBindableStructDesc&, const FStateTreeDataView)> InFunc) const override
	{
		++PropertyFunctionEnumerations;
		const UScriptStruct* Node = FStateTreeBindingExtensionTestFunction::StaticStruct();
		FStateTreeBindableStructDesc Desc;
		Desc.ID = FGuid::NewDeterministicGuid(Node->GetName());
		Desc.Struct = FStateTreeBindingExtensionTestFunctionInstance::StaticStruct();
		Desc.DataSource = EStateTreeBindableStructSource::PropertyFunction;
		Desc.Name = FName("TestFunction");
		return InFunc(Node, Desc, FStateTreeDataView(Desc.Struct, nullptr));
	}
};
