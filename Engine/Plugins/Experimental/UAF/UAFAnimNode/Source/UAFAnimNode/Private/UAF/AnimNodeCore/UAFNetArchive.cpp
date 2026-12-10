// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFNetArchive.h"

#include "Containers/Set.h"
#include "EngineLogs.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "UObject/Class.h"

namespace UE::UAF
{
	void FUAFNetArchive::CollectDescriptor(const UScriptStruct& Struct, const FUAFAnimNodeDesc& Desc)
	{
		checkf(IsSaving(), TEXT("Anim node descs are only collected while saving."));
		const FUAFAnimNodeDescKey Key(&Desc, &Struct);
		Descriptors.Add(Key);
	}

	void FUAFNetArchive::SerializeDescriptor(const UScriptStruct& Struct, const FUAFAnimNodeDesc*& Desc)
	{
		if (IsLoading())
		{
			int32 DescKeyIndex = INDEX_NONE;
			*this << DescKeyIndex;

			Desc = nullptr;

			// INDEX_NONE is what a node without a desc writes, so it restores as one
			if (IsError() || DescKeyIndex == INDEX_NONE)
			{
				return;
			}

			// The index comes out of the buffer, so a bad one is corrupt input rather than a broken invariant.
			// The error flag makes the walk refuse the node instead of building one that has lost its desc.
			if (!Descriptors.IsValidIndex(DescKeyIndex))
			{
				UE_LOGF(LogAnimation, Error, "Anim node snapshot names desc %d, but only %d were read back.", DescKeyIndex, Descriptors.Num());
				SetError();
				return;
			}

			const FUAFAnimNodeDescKey& Key = Descriptors[DescKeyIndex];
			if (Key.Value != &Struct)
			{
				UE_LOGF(LogAnimation, Error, "Anim node snapshot names desc %d as a '%ls' where a '%ls' was expected.", DescKeyIndex, *Key.Value->GetName(), *Struct.GetName());
				SetError();
				return;
			}

			Desc = Key.Key;
		}
		else
		{
			int32 DescKeyIndex = INDEX_NONE;

			// A null desc was never collected, and writes INDEX_NONE rather than failing the lookup below
			if (Desc != nullptr)
			{
				const FUAFAnimNodeDescKey Key(Desc, &Struct);
				DescKeyIndex = Descriptors.IndexOfByKey(Key);

				// NetCollectDescriptors and NetSerialize disagree on this node. The record says it has no desc,
				// so a restore gets a node that refuses to run rather than a crash here.
				ensureMsgf(DescKeyIndex != INDEX_NONE, TEXT("An anim node serialized a '%s' desc it did not hand to CollectDescriptor."), *Struct.GetName());
			}

			*this << DescKeyIndex;
		}
	}

	void FUAFNetArchive::SerializeDescriptors()
	{
		checkf(IsSaving(), TEXT("SerializeDescriptors writes the collected descs; use LoadDescriptors to read them."));

		TArray<TPair<FUAFAnimNodeDescKey, TSet<FUAFAnimNodeDescKey>>> RootsToDescriptors;
		for (const FUAFAnimNodeDescKey& RootKey : Descriptors)
		{
			// A key already inside a collected root's tree travels with that root
			bool bIsRootKeyAlreadyFound = false;
			for (const TPair<FUAFAnimNodeDescKey, TSet<FUAFAnimNodeDescKey>>& RootsToDescriptorsPair : RootsToDescriptors)
			{
				if (RootsToDescriptorsPair.Value.Contains(RootKey))
				{
					bIsRootKeyAlreadyFound = true;
					break;
				}
			}
			
			if (!bIsRootKeyAlreadyFound)
			{
				TSet<FUAFAnimNodeDescKey> RootKeyDescriptors;
				IterateDescriptors(RootKey, [&RootKeyDescriptors](const FUAFAnimNodeDescKey& DescKey)
					{
						RootKeyDescriptors.Add(DescKey);
					});

				// Earlier roots nested inside this one stop being roots
				for (int32 Index = RootsToDescriptors.Num() - 1; Index >= 0; --Index)
				{
					if (RootKeyDescriptors.Contains(RootsToDescriptors[Index].Key))
					{
						RootsToDescriptors.RemoveAt(Index);
					}
				}

				TPair<FUAFAnimNodeDescKey, TSet<FUAFAnimNodeDescKey>>& RootToDescriptors = RootsToDescriptors.AddDefaulted_GetRef();
				RootToDescriptors.Key = RootKey;
				RootToDescriptors.Value = MoveTemp(RootKeyDescriptors);
			}
		}

		// Only the roots are written: the descs nested inside them travel as part of their SerializeItem
		int32 NumRootDescriptors = RootsToDescriptors.Num();
		*this << NumRootDescriptors;

		TArray<FUAFAnimNodeDescKey> SerializedDescriptors;
		for (const TPair<FUAFAnimNodeDescKey, TSet<FUAFAnimNodeDescKey>>& RootToDescriptorsPair : RootsToDescriptors)
		{
			FUAFAnimNodeDesc* Desc = const_cast<FUAFAnimNodeDesc*>(RootToDescriptorsPair.Key.Key);
			UScriptStruct* Struct = const_cast<UScriptStruct*>(RootToDescriptorsPair.Key.Value);

			UObject* StructObject = Struct;
			*this << StructObject;
			Struct->SerializeItem(*this, Desc, nullptr);

			// The same walk LoadDescriptors does over what it reads, so both sides agree on every index
			IterateDescriptors(RootToDescriptorsPair.Key, [&SerializedDescriptors](const FUAFAnimNodeDescKey& DescKey)
				{
					SerializedDescriptors.Add(DescKey);
				});
		}

#if DO_ENSURE
		for (const FUAFAnimNodeDescKey& Key : Descriptors)
		{
			ensure(SerializedDescriptors.Contains(Key));
		}
#endif // DO_ENSURE

		Descriptors = MoveTemp(SerializedDescriptors);
	}

	bool FUAFNetArchive::LoadDescriptors(TArray<TInstancedStruct<FUAFAnimNodeDesc>>& OutDescs)
	{
		checkf(IsLoading(), TEXT("LoadDescriptors requires a loading archive."));

		OutDescs.Reset();
		Descriptors.Reset();

		int32 NumRootDescriptors = 0;
		*this << NumRootDescriptors;

		if (IsError() || NumRootDescriptors < 0)
		{
			UE_LOGF(LogAnimation, Error, "Anim node desc snapshot has an invalid desc count (%d).", NumRootDescriptors);
			return false;
		}

		// No Reserve: the count comes from the buffer, so a corrupt one must not drive an allocation. A count
		// larger than the data runs the archive into an error below instead.
		for (int32 RootDescriptorIndex = 0; RootDescriptorIndex < NumRootDescriptors; ++RootDescriptorIndex)
		{
			UObject* StructObject = nullptr;
			*this << StructObject;

			UScriptStruct* Struct = Cast<UScriptStruct>(StructObject);
			if (IsError() || Struct == nullptr || !Struct->IsChildOf(FUAFAnimNodeDesc::StaticStruct()))
			{
				UE_LOGF(LogAnimation, Error, "Anim node desc snapshot names a struct that is not a loaded anim node desc.");
				OutDescs.Reset();
				Descriptors.Reset();
				return false;
			}

			TInstancedStruct<FUAFAnimNodeDesc>& Desc = OutDescs.AddDefaulted_GetRef();
			Desc.InitializeAsScriptStruct(Struct);
			Struct->SerializeItem(*this, Desc.GetMutableMemory(), nullptr);

			if (IsError())
			{
				UE_LOGF(LogAnimation, Error, "Anim node desc snapshot ran out of data or was rejected while reading a '%ls'.", *Struct->GetName());
				OutDescs.Reset();
				Descriptors.Reset();
				return false;
			}

			const FUAFAnimNodeDescKey RootKey(Desc.GetPtr(), Desc.GetScriptStruct());
			IterateDescriptors(RootKey, [this](const FUAFAnimNodeDescKey& DescKey)
				{
					Descriptors.Add(DescKey);
				});
		}

		return true;
	}
}
