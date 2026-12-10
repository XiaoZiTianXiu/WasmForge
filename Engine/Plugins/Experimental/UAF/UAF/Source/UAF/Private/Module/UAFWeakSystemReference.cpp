// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/UAFWeakSystemReference.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/ModuleTaskContext.h"
#include "Module/SystemReference.h"

FUAFWeakSystemReference::FUAFWeakSystemReference(const UE::UAF::FSystemReference& InHandle)
	: WeakPtr(InHandle.Ptr)
{
}

void FUAFWeakSystemReference::QueueTask(FName InSystemEventName, TUniqueFunction<void(const UE::UAF::FModuleTaskContext&)>&& InTaskFunction, UE::UAF::ETaskRunLocation InLocation) const
{
	TSharedPtr<FAnimNextModuleInstance> Instance = WeakPtr.Pin();
	if (ensure(Instance.IsValid()))
	{
		Instance->QueueTask(InSystemEventName, MoveTemp(InTaskFunction), InLocation);
	}
}

void FUAFWeakSystemReference::QueueInputTraitEvent(TSharedPtr<FAnimNextTraitEvent> InEvent) const
{
	using namespace UE::UAF;

	// This can be called from any thread, so defer to the module's task queue rather than touching the input event list directly
	QueueTask(NAME_None, [Event = MoveTemp(InEvent)](const FModuleTaskContext& InContext)
	{
		InContext.QueueInputTraitEvent(Event);
	},
	ETaskRunLocation::Before);
}

EPropertyBagResult FUAFWeakSystemReference::SetVariable(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TConstArrayView<uint8> InData) const
{
	TSharedPtr<FAnimNextModuleInstance> Instance = WeakPtr.Pin();
	if (ensure(Instance.IsValid()))
	{
		return Instance->SetInputVariable(InVariable, InType, InData);
	}
	return EPropertyBagResult::PropertyNotFound;
}

EPropertyBagResult FUAFWeakSystemReference::WriteVariable(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TArrayView<uint8>)> InFunction) const
{
	TSharedPtr<FAnimNextModuleInstance> Instance = WeakPtr.Pin();
	if (ensure(Instance.IsValid()))
	{
		return Instance->WriteInputVariable(InVariable, InType, InFunction);
	}
	return EPropertyBagResult::PropertyNotFound;
}

EPropertyBagResult FUAFWeakSystemReference::ReadVariable(const FUAFInputVariableReference& InVariable, const FAnimNextParamType& InType, TFunctionRef<void(TConstArrayView<uint8>)> InFunction) const
{
	TSharedPtr<FAnimNextModuleInstance> Instance = WeakPtr.Pin();
	if (ensure(Instance.IsValid()))
	{
		return Instance->ReadInputVariable(InVariable, InType, InFunction);
	}
	return EPropertyBagResult::PropertyNotFound;
}

EPropertyBagResult FUAFWeakSystemReference::ReadVariable(
	const FUAFOutputVariableReference& InVariable,
	const FAnimNextParamType& InType,
	TFunctionRef<void(TConstArrayView<uint8>)> InFunction) const
{
	TSharedPtr<FAnimNextModuleInstance> Instance = WeakPtr.Pin();
	if (ensure(Instance.IsValid()))
	{
		return Instance->ReadOutputVariable(InVariable, InType, InFunction);
	}
	return EPropertyBagResult::PropertyNotFound;
}

bool FUAFWeakSystemReference::ReadComponent(UScriptStruct* InComponentType, TFunctionRef<void(FConstStructView InComponentStruct)> InFunction) const
{
	TSharedPtr<FAnimNextModuleInstance> Instance = WeakPtr.Pin();
	if (ensure(Instance.IsValid()))
	{
		return Instance->ReadComponentFromExternal(InComponentType, InFunction);
	}
	return false;
}

const UUAFSystem* FUAFWeakSystemReference::GetSystem() const
{
	TSharedPtr<FAnimNextModuleInstance> Instance = WeakPtr.Pin();
	if (ensure(Instance.IsValid()))
	{
		return Instance->GetSystem();
	}
	return nullptr;
}