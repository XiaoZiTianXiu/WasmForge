// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTransitionPayload.h"
#include "StateTreeTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateTreeTransitionPayload)

namespace UE::StateTree::TransitionPayload
{
	bool IsPayloadStruct(const UScriptStruct* Struct)
	{
		return Struct && Struct->IsChildOf(FStateTreeTransitionPayloadBase::StaticStruct());
	}

	const FInstancedStruct* FindExact(TConstArrayView<FInstancedStruct> Payloads, const UScriptStruct* PayloadStruct)
	{
		return Payloads.FindByPredicate([PayloadStruct](const FInstancedStruct& Candidate)
			{
				return Candidate.GetScriptStruct() == PayloadStruct;
			});
	}

	void Append(TArray<FInstancedStruct>& InOutPayloads, FInstancedStruct&& NewPayload)
	{
		if (!IsPayloadStruct(NewPayload.GetScriptStruct()))
		{
			UE_LOGF(LogStateTree, Warning, "Ignoring transition payload of type '%ls': it must derive from FStateTreeTransitionPayloadBase.", *GetNameSafe(NewPayload.GetScriptStruct()));
			return;
		}

		// Exact struct match, as FInstancedStruct::Identical does. Derived and base payloads coexist.
		FInstancedStruct* Existing = const_cast<FInstancedStruct*>(FindExact(InOutPayloads, NewPayload.GetScriptStruct()));

		if (Existing == nullptr)
		{
			InOutPayloads.Add(MoveTemp(NewPayload));
			return;
		}

		switch (Existing->Get<const FStateTreeTransitionPayloadBase>().Resolve(NewPayload.Get<const FStateTreeTransitionPayloadBase>()))
		{
		case EStateTreeTransitionPayloadResolution::ReplaceWithNew:
			*Existing = MoveTemp(NewPayload);
			break;
		case EStateTreeTransitionPayloadResolution::KeepExisting:
			break;
		case EStateTreeTransitionPayloadResolution::KeepBoth:
			InOutPayloads.Add(MoveTemp(NewPayload));
			break;
		}
	}

	void Append(TArray<FInstancedStruct>& InOutPayloads, TConstArrayView<FInstancedStruct> NewPayloads)
	{
		for (const FInstancedStruct& NewPayload : NewPayloads)
		{
			Append(InOutPayloads, FInstancedStruct(NewPayload));
		}
	}

	const FInstancedStruct* Find(TConstArrayView<FInstancedStruct> Payloads, const UScriptStruct* PayloadStruct)
	{
		if (PayloadStruct == nullptr)
		{
			return nullptr;
		}
		// An exact match first, so a newer base payload is not shadowed by an older derived one
		if (const FInstancedStruct* Exact = FindExact(Payloads, PayloadStruct))
		{
			return Exact;
		}
		return Payloads.FindByPredicate([PayloadStruct](const FInstancedStruct& Candidate)
			{
				return Candidate.IsValid() && Candidate.GetScriptStruct()->IsChildOf(PayloadStruct);
			});
	}
}
