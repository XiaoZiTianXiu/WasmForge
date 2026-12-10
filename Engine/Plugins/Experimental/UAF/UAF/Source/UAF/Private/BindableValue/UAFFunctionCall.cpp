// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BindableValue/UAFFunctionCall.h"

#include "BindableValue/UAFBindableTypes.h"
#include "EngineLogs.h"
#include "Misc/MemStack.h"
#include "Misc/NotNull.h"
#include "Script/UAFScriptComponent.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFFunctionCall)

namespace UE::UAF::Private
{
	// The function calls evaluating on this thread, including nested and re-entrant ones.
	struct FFunctionCallDepth
	{
		int32 Depth = 0;

		// Set when a call goes deeper than FUAFFunctionCall::MaxCallDepth, and cleared when the next outermost call starts.
		bool bAborted = false;
	};
	static thread_local FFunctionCallDepth FunctionCallDepth;

	// Resolves a call's arguments into scratch values of their bindables' own types, and holds the values until it is destroyed.
	// The function call converts each value into its input's type.
	class FResolvedArguments
	{
	public:
		~FResolvedArguments()
		{
			for (const FValue& Value : Values)
			{
				if (Value.Property != nullptr)
				{
					Value.Property->DestroyValue(Value.Memory);
				}
				else
				{
					Value.Struct->DestroyStruct(Value.Memory);
				}
			}
		}

		// Resolves InArgument against InInstance and adds it as the input of the same name.
		// Returns false, and reports why, when the argument has no value, has no type, or is a bindable that arguments don't support.
		// Keep in step with FBindableValueBase::GetBindableValueType.
		bool Add(const FUAFFunctionArgument& InArgument, FUAFAssetInstance& InInstance)
		{
			const FName Name = InArgument.GetName();
			const TInstancedStruct<FBindableValueBase>& Value = InArgument.GetValue();
			const UScriptStruct* BindableStruct = Value.GetScriptStruct();

			if (BindableStruct == nullptr)
			{
				UE_LOGF(LogAnimation, Warning, "FUAFFunctionCall::Call: argument '%ls' has no value.", *Name.ToString());
				return false;
			}

			const FBindableValueBase& Bindable = Value.Get();
			if (const FProperty* ValueProperty = FindSimpleValueProperty(BindableStruct))
			{
				void* Memory = AllocateValue(ValueProperty);
				ResolveSimpleValueToMem(Bindable, ValueProperty, Memory, &InInstance);
				Inputs.Add(FFunctionArg::TypedArgument(Name, ValueProperty, Memory));
				return true;
			}

			if (BindableStruct == FBindableObject::StaticStruct())
			{
				const FProperty* ValueProperty = GetConstantValueProperty<FBindableObject>();
				void* Memory = AllocateValue(ValueProperty);
				CastFieldChecked<FObjectPropertyBase>(ValueProperty)->SetObjectPropertyValue(Memory, static_cast<const FBindableObject&>(Bindable).GetValue(&InInstance));
				Inputs.Add(FFunctionArg::TypedArgument(Name, ValueProperty, Memory));
				return true;
			}

			if (BindableStruct == FBindableEnum::StaticStruct())
			{
				const FBindableEnum& EnumBindable = static_cast<const FBindableEnum&>(Bindable);
				const FProperty* ValueProperty = GetConstantValueProperty<FBindableEnum>();
				int32* Memory = static_cast<int32*>(AllocateValue(ValueProperty));
				*Memory = EnumBindable.GetValue(&InInstance);

				// With no enum, the value is a plain int32 and converts like one.
				if (const UEnum* Enum = EnumBindable.GetEnumClass())
				{
					Inputs.Add(FFunctionArg::EnumArgument(Name, Enum, Memory));
				}
				else
				{
					Inputs.Add(FFunctionArg::TypedArgument(Name, ValueProperty, Memory));
				}
				return true;
			}

			if (BindableStruct == FBindableStruct::StaticStruct())
			{
				const FBindableStruct& StructBindable = static_cast<const FBindableStruct&>(Bindable);
				const UScriptStruct* Struct = StructBindable.GetValueStruct();
				if (Struct == nullptr)
				{
					UE_LOGF(LogAnimation, Warning, "FUAFFunctionCall::Call: argument '%ls' has no struct type.", *Name.ToString());
					return false;
				}

				void* Memory = AllocateStruct(Struct);
				StructBindable.GetValueToMem(&InInstance, Struct, Memory);
				Inputs.Add(FFunctionArg::StructArgument(Name, Struct, Memory));
				return true;
			}

			if (BindableStruct == FBindableContainer::StaticStruct())
			{
				const FBindableContainer& ContainerBindable = static_cast<const FBindableContainer&>(Bindable);
				const FProperty* ValueProperty = ContainerBindable.GetValueProperty();
				if (ValueProperty == nullptr)
				{
					UE_LOGF(LogAnimation, Warning, "FUAFFunctionCall::Call: argument '%ls' has no container type.", *Name.ToString());
					return false;
				}

				void* Memory = AllocateValue(ValueProperty);
				ContainerBindable.GetValueToMem(&InInstance, Memory);
				Inputs.Add(FFunctionArg::TypedArgument(Name, ValueProperty, Memory));
				return true;
			}

			UE_LOGF(LogAnimation, Warning, "FUAFFunctionCall::Call: argument '%ls' is a %ls, which function arguments don't support.", *Name.ToString(), *BindableStruct->GetName());
			return false;
		}

		TConstArrayView<FFunctionArg> GetInputs() const
		{
			return Inputs;
		}

	private:
		// A resolved value, destroyed through Property, or through Struct when Property is null.
		struct FValue
		{
			const FProperty* Property = nullptr;
			const UScriptStruct* Struct = nullptr;
			void* Memory = nullptr;
		};

		// The allocators below initialize a value in the mark's memory, and the destructor destroys it.
		void* AllocateValue(TNotNull<const FProperty*> InProperty)
		{
			void* Memory = FMemStack::Get().Alloc(InProperty->GetSize(), InProperty->GetMinAlignment());
			InProperty->InitializeValue(Memory);
			Values.Add({ InProperty, nullptr, Memory });
			return Memory;
		}

		void* AllocateStruct(TNotNull<const UScriptStruct*> InStruct)
		{
			void* Memory = FMemStack::Get().Alloc(InStruct->GetStructureSize(), InStruct->GetMinAlignment());
			InStruct->InitializeStruct(Memory);
			Values.Add({ nullptr, InStruct, Memory });
			return Memory;
		}

		// Declared first, so the memory it owns is freed only after the values in it are destroyed.
		FMemMark Mark{ FMemStack::Get() };

		TArray<FFunctionArg, TInlineAllocator<8>> Inputs;
		TArray<FValue, TInlineAllocator<8>> Values;
	};
}

bool FUAFFunctionCall::Call(FUAFAssetInstance& InArgumentInstance, FUAFScriptComponent& InScriptComponent, TArrayView<UE::UAF::FFunctionArg> InOutputs) const
{
	using namespace UE::UAF;
	using namespace UE::UAF::Private;

	if (FunctionCallDepth.Depth == 0)
	{
		FunctionCallDepth.bAborted = false;
	}
	const TScopeCounter<int32> DepthCounter(FunctionCallDepth.Depth);

	if (FunctionCallDepth.Depth > MaxCallDepth && !FunctionCallDepth.bAborted)
	{
		UE_LOGF(LogAnimation, Warning, "FUAFFunctionCall::Call: calling '%ls' nests function calls more than %d deep, so every enclosing call fails.", *GetDebugName(), MaxCallDepth);
		FunctionCallDepth.bAborted = true;
	}

	// Once a call has gone too deep, every call fails until the outermost one returns.
	if (FunctionCallDepth.bAborted)
	{
		return false;
	}

	if (Function.IsNone())
	{
		UE_LOGF(LogAnimation, Warning, "FUAFFunctionCall::Call: no function to call.");
		return false;
	}

	// Every argument is resolved before the call starts, because resolving one can call this function again, which writes its input storage.
	FResolvedArguments ResolvedArguments;
	for (const FUAFFunctionArgument& Argument : Arguments)
	{
		// An argument whose nested call went too deep has resolved to its fallback value, which must not reach the function.
		if (!ResolvedArguments.Add(Argument, InArgumentInstance) || FunctionCallDepth.bAborted)
		{
			return false;
		}
	}

	const bool bCalled = InScriptComponent.CallFunction(FFunctionCall::MultiArgumentFunctionCall(Function, ResolvedArguments.GetInputs(), InOutputs));

	// A call nested too deep anywhere inside this one fails it too, even when the function itself ran.
	return bCalled && !FunctionCallDepth.bAborted;
}
