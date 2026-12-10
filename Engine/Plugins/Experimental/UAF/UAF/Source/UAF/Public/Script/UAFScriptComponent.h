// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAFAssetInstanceComponent.h"
#include "AnimNextFunctionReference.h"
#include "Engine/EngineBaseTypes.h"
#include "Misc/NotNull.h"
#include "Script/ScriptEventPhase.h"
#include "Script/ScriptEventTickFunctionBindings.h"
#include "StructUtils/PropertyBag.h"
#include "StructUtils/StructView.h"
#include "UAFScriptComponent.generated.h"

#define UE_API UAF_API

class UEnum;
struct FAnimNextGraphInstance;
struct FAnimNextModuleInstance;
struct FUAFScriptContextData;
struct FUAFScriptComponent;

namespace UE::UAF
{

// Per-arg binding for a function call.
// Caller owns Memory.
// Property, Struct or Enum selects the typed copy path.
// Otherwise Memory is copied raw by Size, which is only done when the function's argument is plain old data of the same size.
struct FFunctionArg
{
	static FFunctionArg NamedArgument(const FName& InName, void* Memory, int32 Size) { return FFunctionArg(InName, nullptr, Memory, Size); }
	static FFunctionArg ReturnValue(void* Memory, int32 Size) { return FFunctionArg(NAME_None, nullptr, Memory, Size); }

	// Return value copied through InProperty, converting it where needed.
	// Use ReturnValue for untyped buffers.
	static FFunctionArg TypedReturnValue(TNotNull<const FProperty*> InProperty, TNotNull<void*> InMemory)
	{
		return FFunctionArg(NAME_None, InProperty, InMemory, InProperty->GetElementSize());
	}

	// Return value written into an instance of InStruct, for struct values that have no FProperty.
	static FFunctionArg StructReturnValue(TNotNull<const UScriptStruct*> InStruct, TNotNull<void*> InMemory)
	{
		return FFunctionArg(NAME_None, nullptr, InMemory, InStruct->GetStructureSize(), InStruct);
	}

	// Value for the input called InName, copied through InProperty and converted where needed.
	static FFunctionArg TypedArgument(const FName& InName, TNotNull<const FProperty*> InProperty, TNotNull<void*> InMemory)
	{
		return FFunctionArg(InName, InProperty, InMemory, InProperty->GetElementSize());
	}

	// Value for the input called InName, held in an instance of InStruct, for struct values that have no FProperty.
	static FFunctionArg StructArgument(const FName& InName, TNotNull<const UScriptStruct*> InStruct, TNotNull<void*> InMemory)
	{
		return FFunctionArg(InName, nullptr, InMemory, InStruct->GetStructureSize(), InStruct);
	}

	// Value of InEnum for the input called InName, held as an int32.
	static FFunctionArg EnumArgument(const FName& InName, TNotNull<const UEnum*> InEnum, TNotNull<int32*> InMemory)
	{
		return FFunctionArg(InName, nullptr, InMemory, sizeof(int32), nullptr, InEnum);
	}

	// This assumes the property bag naming matches the function argument
	static FFunctionArg FromPropertyBagDesc(const FPropertyBagPropertyDesc& InDesc, void* Memory)
	{
		checkf(InDesc.CachedProperty, TEXT("Missing property ptr for description"));
		return FFunctionArg(InDesc.CachedProperty->GetFName(), InDesc.CachedProperty, Memory, InDesc.CachedProperty->GetElementSize());
	}

	// Builds FFunctionArg views over a property bag, splitting into Inputs/Outputs by CPF_OutParm.
	// Each Arg's Memory aliases the bag storage — valid until the bag's schema or storage changes.
	// Returns false on a malformed bag (missing CachedProperty); on success an empty bag yields empty arrays.
	static bool BuildFromBag(FInstancedPropertyBag& InBag, TArray<FFunctionArg, TInlineAllocator<8>>& OutInputs, TArray<FFunctionArg, TInlineAllocator<8>>& OutOutputs)
	{
		OutInputs.Reset();
		OutOutputs.Reset();

		const UPropertyBag* BagStruct = InBag.GetPropertyBagStruct();
		if (BagStruct == nullptr)
		{
			return true;
		}

		TConstArrayView<FPropertyBagPropertyDesc> Descs = BagStruct->GetPropertyDescs();
		void* ContainerPtr = InBag.GetMutableValue().GetMemory();

		for (const FPropertyBagPropertyDesc& Desc : Descs)
		{
			if (!ensureMsgf(Desc.CachedProperty != nullptr, TEXT("FFunctionArg::BuildFromBag: property '%s' has no cached property."), *Desc.Name.ToString()))
			{
				return false;
			}

			FFunctionArg Arg = FFunctionArg::FromPropertyBagDesc(Desc, Desc.CachedProperty->ContainerPtrToValuePtr<void>(ContainerPtr));
			((Desc.PropertyFlags & CPF_OutParm) ? OutOutputs : OutInputs).Add(Arg);
		}

		return true;
	}

	// Argument name for name-based routing. NAME_None on a single-output call selects the function's return value.
	FName Name;

	// Optional typed property for typed copy + coercion.
	// With no Property, Struct or Enum, Memory is copied raw by Size.
	const FProperty* Property = nullptr;

	// Optional struct type of Memory, for struct values that have no FProperty.
	// A return value must be this struct or derive from it, and an input must be this struct or a struct it derives from.
	// Only the part the two structs share is copied.
	const UScriptStruct* Struct = nullptr;

	// Optional enum type of an input's Memory, which then holds an int32.
	// The function's input must be of this enum.
	const UEnum* Enum = nullptr;

	// Caller-owned memory the dispatch reads from (Inputs) or writes to (Outputs).
	void* Memory = nullptr;

	// Raw byte size, only used when Property, Struct and Enum are all null.
	// For typed bindings the property's element size or the struct's size is authoritative.
	int32 Size = 0;
	
	// TODO can reduce size of struct by union-ing size and name, needs protected variables + accessors
protected:
	FFunctionArg(const FName& InName, const FProperty* InProperty, void* InMemory, int32 InSize, const UScriptStruct* InStruct = nullptr, const UEnum* InEnum = nullptr) : Name(InName), Property(InProperty), Struct(InStruct), Enum(InEnum), Memory(InMemory), Size(InSize)
	{
		checkf(InMemory, TEXT("FFunctionArg requires a non-null Memory pointer."));
		checkf(InProperty || InSize > 0, TEXT("FFunctionArg requires either a non-null Property or a non-zero Size."));
	}
};

// Function-call descriptor. Inputs/Outputs declare per-binding direction; construct via the static factories.
struct FFunctionCall
{	
	static FFunctionCall VoidFunctionCall(const FAnimNextFunctionReference& Function)
	{
		return FFunctionCall(Function, {}, {});
	}
	
	static FFunctionCall ReturnValueFunctionCall(const FAnimNextFunctionReference& Function, FFunctionArg& ReturnArgument)
	{
		return FFunctionCall(Function, {}, MakeArrayView(&ReturnArgument, 1));
	}	
		
	static FFunctionCall MultiArgumentFunctionCall(const FAnimNextFunctionReference& Function, TConstArrayView<FFunctionArg> Inputs, TArrayView<FFunctionArg> Outputs)
	{
		return FFunctionCall(Function, Inputs, Outputs);
	}

	// The function reference to call.
	FAnimNextFunctionReference Function;

	// Input bindings — dispatch reads from each FFunctionArg::Memory before VM execution.
	TConstArrayView<FFunctionArg> Inputs;

	// Output bindings — dispatch writes to each FFunctionArg::Memory after VM execution.
	TArrayView<FFunctionArg> Outputs;

protected:
	FFunctionCall(const FAnimNextFunctionReference& InFunction, TConstArrayView<FFunctionArg> InputArguments, TArrayView<FFunctionArg> OutputArguments) : Function(InFunction), Inputs(InputArguments), Outputs(OutputArguments) {}

};

// Implemented script event
struct FScriptEvent
{
	// Function used to call an event
	using FEventFunc = void (*)(TStructView<FUAFScriptComponent> /* InScriptComponent */, TConstStructView<FUAFScriptContextData> /* InContextData */);

	FScriptEvent() = default;

	FScriptEvent(FEventFunc InEventFunc, FName InEventName)
		: EventFunc(InEventFunc)
		, EventName(InEventName)
	{}

	// Check whether this even can be called
	bool IsCallable() const
	{
		return EventFunc != nullptr && !EventName.IsNone();
	}

	// Get the name of this event
	FName GetEventName() const
	{
		return EventName;
	}

private:
	friend ::FUAFScriptComponent;

	// Function ptr used to call the event
	FEventFunc EventFunc = nullptr;

	// The name of the event
	FName EventName;
};

// Implemented script event wrapper
struct FScriptEventInfo
{
	// The event function itself (can be nullptr for non-native events)
	FScriptEvent Event;

	// Associated event's struct (e.g. for RigVM events)
	UScriptStruct* Struct = nullptr;

	// Binding callback, called when event is first set up for a system
	FTickFunctionBindingFunction Binding;

	// Sort order used to determine the order withing a tick group the event runs in
	int32 SortOrder = 0;

	// The phase of execution that the event runs in
	EScriptEventPhase Phase = EScriptEventPhase::Execute;

	// The tick group the event runs in
	ETickingGroup TickGroup = ETickingGroup::TG_PrePhysics;

	// The tick group the event completes in
	ETickingGroup EndTickGroup = ETickingGroup::TG_PrePhysics;

	// Whether this is a user-authored event, or a compiler-generated event
	uint8 bUserEvent : 1 = true;

	// Whether this event is a 'task' that runs in a tick function, or whether it will run attached to another tick function
	uint8 bIsTask : 1 = true;

	// Whether this is a task that runs on the game thread, as opposed to a worker thread
	uint8 bIsGameThreadTask : 1 = false;
};

}

// Asset instance component supplying user-authored scripting
USTRUCT(meta=(Hidden, Abstract))
struct FUAFScriptComponent : public FUAFAssetInstanceComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

	// Call an event on this script component given the cached FScriptEvent
	void CallEvent(const UE::UAF::FScriptEvent& InEvent, TConstStructView<FUAFScriptContextData> InContextData)
	{
		check(InEvent.IsCallable());
		(InEvent.EventFunc)(TStructView<FUAFScriptComponent>(GetScriptStruct(), reinterpret_cast<uint8*>(this)), InContextData);
	}

	// Call an event with just its name, left up to derived components to implement (usually slower due to lookup)
	virtual void CallEventByName(TConstStructView<FUAFScriptContextData> InContextData) PURE_VIRTUAL(FUAFScriptComponent::CallEventByName, );

	// Get info about all script events that are implemented in this component
	virtual TConstArrayView<UE::UAF::FScriptEventInfo> GetScriptEvents() PURE_VIRTUAL(FUAFScriptComponent::GetScriptEvents, return TConstArrayView<UE::UAF::FScriptEventInfo>(); )

	// Call a function (with optional in and outputs) left up to derived components to implement. Expected to return true on success.
	virtual bool CallFunction(const UE::UAF::FFunctionCall& InCall) { return false; }
};

template<>
struct TStructOpsTypeTraits<FUAFScriptComponent> : public TStructOpsTypeTraitsBase2<FUAFScriptComponent>
{
	enum
	{
		WithPureVirtual = true,
	};
};

#undef UE_API
