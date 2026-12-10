// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Engine/GeneratedBlueprintDelegateBinding.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GeneratedBlueprintDelegateBinding)

void UGeneratedBlueprintBinding::BindDynamicDelegates(UObject* InInstance) const
{
	if (!InInstance)
	{
		return;
	}

	for(const FGeneratedBlueprintDelegateBinding& Binding : GeneratedBlueprintBindings)
	{
		if (FMulticastDelegateProperty* MulticastDelegateProp = FindFProperty<FMulticastDelegateProperty>(InInstance->GetClass(), Binding.DelegatePropertyName))
		{
			// Get the function we want to bind
			if (UFunction* FunctionToBind = InInstance->GetClass()->FindFunctionByName(Binding.FunctionNameToBind))
			{
				// Bind function on the instance to this delegate
				FScriptDelegate Delegate;
				Delegate.BindUFunction(InInstance, Binding.FunctionNameToBind);
				MulticastDelegateProp->AddDelegate(MoveTemp(Delegate), InInstance);
			}
		}
	}
}

void UGeneratedBlueprintBinding::UnbindDynamicDelegates(UObject* InInstance) const
{
	if (!InInstance)
	{
		return;
	}

	for (const FGeneratedBlueprintDelegateBinding& Binding : GeneratedBlueprintBindings)
	{
		if (FMulticastDelegateProperty* MulticastDelegateProp = FindFProperty<FMulticastDelegateProperty>(InInstance->GetClass(), Binding.DelegatePropertyName))
		{
			// Unbind function on the instance to this delegate
			FScriptDelegate Delegate;
			Delegate.BindUFunction(InInstance, Binding.FunctionNameToBind);
			MulticastDelegateProp->RemoveDelegate(Delegate, InInstance);
		}
	}
}

void UGeneratedBlueprintBinding::UnbindDynamicDelegatesForProperty(UObject* InInstance, const FObjectProperty* InObjectProperty) const
{
	// Intentionally left un-implimented. We operate on the entire object, so we aren't interested in individual property unbinds like component removal would be
	Super::UnbindDynamicDelegatesForProperty(InInstance, InObjectProperty);
}

