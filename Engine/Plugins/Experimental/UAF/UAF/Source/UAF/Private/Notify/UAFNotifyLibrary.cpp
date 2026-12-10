// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Notify/UAFNotifyLibrary.h"

#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimTypes.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Class.h"
#include "UObject/PropertyVisitor.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFNotifyLibrary)

namespace UE::UAF::Notify
{
	void ForEachBindable(const UObject& InNotify, FNotifyBindableVisitor InVisitor)
	{
		// Authored notify values never nest this deep; the bound keeps a self-referential struct from recursing forever.
		constexpr int32 MaxVisitDepth = 32;

		InNotify.GetClass()->Visit(const_cast<UObject*>(&InNotify),
			[&InVisitor](const FPropertyVisitorContext& Context) -> EPropertyVisitorControlFlow
			{
				const FProperty* Property = Context.Path.Top().Property;
				const void* Data = Context.Data.PropertyData;

				// Referenced objects (the handler, curves) hold their own values, not this notify's.
				if (CastField<FObjectPropertyBase>(Property) != nullptr || CastField<FInterfaceProperty>(Property) != nullptr)
				{
					return EPropertyVisitorControlFlow::StepOver;
				}

				if (Context.Path.Num() > MaxVisitDepth)
				{
					return EPropertyVisitorControlFlow::StepOver;
				}

				const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
				if (StructProperty == nullptr || Data == nullptr)
				{
					return EPropertyVisitorControlFlow::StepInto;
				}

				// The visitor steps into an FInstancedStruct's members but never reports the value it holds.
				const UScriptStruct* ValueType = StructProperty->Struct;
				const void* ValueMemory = Data;
				if (ValueType == TBaseStructure<FInstancedStruct>::Get())
				{
					const FInstancedStruct& Instanced = *static_cast<const FInstancedStruct*>(Data);
					ValueType = Instanced.GetScriptStruct();
					ValueMemory = Instanced.GetMemory();
				}

				if (ValueType != nullptr && ValueMemory != nullptr && ValueType->IsChildOf(FBindableValueBase::StaticStruct()))
				{
					if (!InVisitor(*static_cast<const FBindableValueBase*>(ValueMemory), *Property))
					{
						return EPropertyVisitorControlFlow::Stop;
					}
				}

				// A bindable's own members can hold further bindables: a struct constant or a function argument.
				return EPropertyVisitorControlFlow::StepInto;
			});
	}

	bool IsBoundToVariable(const UObject& InNotify, FName InVariableName)
	{
		if (InVariableName.IsNone())
		{
			return false;
		}

		bool bIsBound = false;
		ForEachBindable(InNotify, [InVariableName, &bIsBound](const FBindableValueBase& InBindable, const FProperty& /*InProperty*/)
		{
			const FUAFPropertyBinding* Binding = InBindable.GetBinding();
			const bool bReadsVariable = Binding != nullptr
				&& (Binding->SourceType == EUAFBindingSourceType::Variable || Binding->SourceType == EUAFBindingSourceType::SubProperty)
				&& Binding->SourceVariable.GetName() == InVariableName;

			bIsBound = bReadsVariable;
			return !bIsBound;
		});

		return bIsBound;
	}
}

void UUAFNotifyLibrary::GetNotifyWindowsBoundToVariable(const UAnimSequenceBase* Animation, const FUAFInputVariableReference& TargetVariable, TSubclassOf<UAnimNotifyState> NotifyClass, TArray<FUAFNotifyWindow>& OutWindows)
{
	OutWindows.Reset();

	const FName TargetVariableName = TargetVariable.GetName();
	if (Animation == nullptr || TargetVariableName.IsNone())
	{
		return;
	}

	for (const FAnimNotifyEvent& NotifyEvent : Animation->Notifies)
	{
		UAnimNotifyState* NotifyState = NotifyEvent.NotifyStateClass;
		if (NotifyState == nullptr || (NotifyClass != nullptr && !NotifyState->IsA(NotifyClass)))
		{
			continue;
		}

		if (!UE::UAF::Notify::IsBoundToVariable(*NotifyState, TargetVariableName))
		{
			continue;
		}

		FUAFNotifyWindow& Window = OutWindows.AddDefaulted_GetRef();
		Window.NotifyState = NotifyState;
		Window.StartTime = NotifyEvent.GetTime();
		Window.EndTime = Window.StartTime + NotifyEvent.GetDuration();
	}
}

bool UUAFNotifyLibrary::IsNotifyBoundToVariable(const UObject* Notify, FName VariableName)
{
	return Notify != nullptr && UE::UAF::Notify::IsBoundToVariable(*Notify, VariableName);
}
