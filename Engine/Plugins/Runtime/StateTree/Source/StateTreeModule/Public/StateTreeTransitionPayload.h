// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StructUtils/InstancedStruct.h"
#include "StateTreeTransitionPayload.generated.h"

#define UE_API STATETREEMODULE_API

/** Outcome of resolving a newly appended payload against one already carried by the same transition. */
UENUM()
enum class EStateTreeTransitionPayloadResolution : uint8
{
	/** Overwrite the existing payload with the new one. */
	ReplaceWithNew,
	/** Keep the existing payload and drop the new one. */
	KeepExisting,
	/** Keep both. FindPayload<T>() returns the first one in order of appending. */
	KeepBoth,
};

/**
 * Base for data carried by a StateTree transition.
 *
 * Payloads are authored on the transition, produced by the transition's or the target state's enter conditions
 * (FStateTreeExecutionContext::AddTransitionPayload from TestCondition), or supplied on an external FStateTreeTransitionRequest.
 * The selected states' tasks receive them in EnterState through FStateTreeTransitionResult::Payloads and look them
 * up by type with FindPayload<T>(). A condition reads its own transition's authored payloads with
 * FStateTreeConditionBase::FindOwningTransitionPayload<T>().
 *
 * Authored payloads are constant data shared by every instance of a tree; object references in them are shared too, so the
 * compiler rejects instanced object properties in them. Payloads added by conditions or carried by a request belong to the
 * transition that carries them.
 */
USTRUCT(BlueprintType, meta = (Hidden))
struct FStateTreeTransitionPayloadBase
{
	GENERATED_BODY()

	virtual ~FStateTreeTransitionPayloadBase() = default;

	/**
	 * Called on the payload already carried by the transition when another payload of the exact same struct is appended.
	 * The default lets the most recently appended payload win, so a followed transition or a condition can override authored data.
	 */
	virtual EStateTreeTransitionPayloadResolution Resolve(const FStateTreeTransitionPayloadBase& NewPayload) const
	{
		return EStateTreeTransitionPayloadResolution::ReplaceWithNew;
	}
};

/**
 * Two matching rules apply to payloads:
 * - Identity is the exact struct: Append resolves a new payload against the first one of the very same struct (FindExact).
 * - Lookup is by derivation: Find returns an exact match first, else the first payload whose struct derives from the one asked for.
 */
namespace UE::StateTree::TransitionPayload
{
	/** @return whether Struct is a transition payload, i.e. derives from FStateTreeTransitionPayloadBase. */
	UE_API bool IsPayloadStruct(const UScriptStruct* Struct);

	/** @return the first payload whose struct is exactly PayloadStruct, or nullptr. */
	UE_API const FInstancedStruct* FindExact(TConstArrayView<FInstancedStruct> Payloads, const UScriptStruct* PayloadStruct);

	/** Appends a payload, resolving against the payload of the same struct already in the array. Invalid or non-payload structs are ignored. */
	UE_API void Append(TArray<FInstancedStruct>& InOutPayloads, FInstancedStruct&& NewPayload);

	/** Appends each payload in order, see Append(). */
	UE_API void Append(TArray<FInstancedStruct>& InOutPayloads, TConstArrayView<FInstancedStruct> NewPayloads);

	/** Appends each payload in order, moving it out of NewPayloads, which is left empty. See Append(). */
	template<typename AllocatorType>
	void Append(TArray<FInstancedStruct>& InOutPayloads, TArray<FInstancedStruct, AllocatorType>&& NewPayloads)
	{
		for (FInstancedStruct& NewPayload : NewPayloads)
		{
			Append(InOutPayloads, MoveTemp(NewPayload));
		}
		NewPayloads.Reset();
	}

	/** @return the payload whose struct is exactly PayloadStruct, else the first one deriving from it, or nullptr. */
	UE_API const FInstancedStruct* Find(TConstArrayView<FInstancedStruct> Payloads, const UScriptStruct* PayloadStruct);

	/** @return the payload of exactly T, else the first one deriving from T, or nullptr. */
	template<typename T>
	const T* Find(TConstArrayView<FInstancedStruct> Payloads)
	{
		static_assert(std::is_base_of_v<FStateTreeTransitionPayloadBase, T>, "T must derive from FStateTreeTransitionPayloadBase.");
		const FInstancedStruct* Found = Find(Payloads, TBaseStructure<T>::Get());
		return Found ? Found->template GetPtr<const T>() : nullptr;
	}
}

#undef UE_API
