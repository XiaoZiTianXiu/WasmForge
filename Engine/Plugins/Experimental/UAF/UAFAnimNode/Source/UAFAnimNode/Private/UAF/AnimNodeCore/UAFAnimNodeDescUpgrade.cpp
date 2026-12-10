// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAnimNodeDescUpgrade.h"

#if WITH_EDITORONLY_DATA

#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescChildEntries.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "EngineLogs.h"
#include "UObject/UnrealType.h"

namespace UE::UAF
{
	namespace Private
	{
		/** Whether a slot declared to hold SlotStruct can hold a descriptor of type Upgraded instead. */
		static bool CanStoreUpgrade(const UScriptStruct* SlotStruct, const UScriptStruct* Upgraded)
		{
			return Upgraded != nullptr && Upgraded->IsChildOf(SlotStruct);
		}

		enum class EUpgradeWalk : uint8
		{
			// Walk into every nested FUAFAnimNodeDescEx
			WholeTree,

			// Stop at a nested FUAFAnimNodeDescEx. Serialization reaches it before its parent, and it upgrades itself
			// from its own PostSerialize or ImportTextItem
			StopAtDescEx,
		};

		static bool UpgradeDescExImpl(FUAFAnimNodeDescEx& InOutDescEx, EUpgradeWalk Walk);

		static bool UpgradeChildEntries(uint8* DescMemory, TConstArrayView<FUAFChildNodeEntry> Entries, EUpgradeWalk Walk);

		/**
		 * Children first, then the descriptor. The descriptor's replacement is not walked.
		 *
		 * That order asks each descriptor once, wherever an upgrade moves it. A child is asked in the entry it was loaded
		 * in, before its parent can move it into a different kind of entry, and a replacement is never asked. Walking the
		 * replacement instead would skip a child moved into a FUAFAnimNodeDescEx that nothing serialized, and ask again a
		 * child moved out of one that already upgraded itself. It is also the order serialization upgrades nested
		 * FUAFAnimNodeDescEx in, so Upgrade always sees children that are already upgraded.
		 *
		 * SlotStruct is the declared type of the slot, which decides what a replacement can be. It can be narrower than
		 * SlotType: a child entry is read as TInstancedStruct<FUAFAnimNodeDesc> whatever base it declares. The walk works
		 * in the slot itself, so it copies nothing when there is nothing to convert. This runs on every editor load.
		 */
		template<typename SlotType>
		static bool UpgradeDescTreeImpl(TInstancedStruct<SlotType>& InOutDesc, const UScriptStruct* SlotStruct, EUpgradeWalk Walk)
		{
			check(SlotStruct != nullptr && SlotStruct->IsChildOf(SlotType::StaticStruct()));

			if (!InOutDesc.IsValid())
			{
				return false;
			}

			// Text import does not check an instanced struct against the slot's base, so a pasted or scripted descriptor
			// can name any struct. Reading that memory as the base type would corrupt it, so the slot is emptied instead.
			if (!InOutDesc.GetScriptStruct()->IsChildOf(SlotStruct))
			{
				UE_LOGF(LogAnimation, Warning, "Anim node descriptor '%ls' is not a '%ls' and has been discarded.", *InOutDesc.GetScriptStruct()->GetName(), *SlotStruct->GetName());
				InOutDesc.Reset();
				return true;
			}

			// Deprecated members too: an upgrade reads a child from one and moves it into a current entry
			const UScriptStruct* DescStruct = InOutDesc.GetScriptStruct();
			bool bChanged = UpgradeChildEntries(InOutDesc.GetMutableMemory(), GetChildNodeEntries(DescStruct), Walk);
			bChanged |= UpgradeChildEntries(InOutDesc.GetMutableMemory(), GetDeprecatedChildNodeEntries(DescStruct), Walk);

			TInstancedStruct<FUAFAnimNodeDesc> Upgraded = InOutDesc.GetPtr()->Upgrade({});

			// An upgrade that leaves the slot it is stored in is a bug in the descriptor that asked for it,
			// and storing it anyway would lose the node
			if (Upgraded.IsValid()
				&& ensureMsgf(CanStoreUpgrade(SlotStruct, Upgraded.GetScriptStruct()),
					TEXT("'%s' upgraded to '%s', which a slot of type '%s' cannot hold."),
					*InOutDesc.GetScriptStruct()->GetName(), *Upgraded.GetScriptStruct()->GetName(), *SlotStruct->GetName()))
			{
				if constexpr (std::is_same_v<SlotType, FUAFAnimNodeDesc>)
				{
					InOutDesc = MoveTemp(Upgraded);
				}
				else
				{
					// TInstancedStruct has no narrowing conversion, so the replacement is copied into the slot
					InOutDesc.InitializeAsScriptStruct(Upgraded.GetScriptStruct(), Upgraded.GetMemory());
				}

				bChanged = true;
			}

			return bChanged;
		}

		static bool UpgradeChildEntries(uint8* DescMemory, TConstArrayView<FUAFChildNodeEntry> Entries, EUpgradeWalk Walk)
		{
			bool bChanged = false;

			for (const FUAFChildNodeEntry& Entry : Entries)
			{
				if (Entry.Kind == EUAFChildNodeEntryKind::DescEx)
				{
					if (Walk == EUpgradeWalk::WholeTree)
					{
						bChanged |= UpgradeDescExImpl(*Entry.Property->ContainerPtrToValuePtr<FUAFAnimNodeDescEx>(DescMemory), Walk);
					}
				}
				else
				{
					// Every TInstancedStruct has the same layout, so the entry reads as the widest one. Its declared base,
					// which can be narrower, decides what an upgrade can store in it
					bChanged |= UpgradeDescTreeImpl(*Entry.Property->ContainerPtrToValuePtr<TInstancedStruct<FUAFAnimNodeDesc>>(DescMemory), Entry.BaseStruct, Walk);
				}
			}

			return bChanged;
		}

		static bool UpgradeModifiersImpl(TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& InOutModifiers, EUpgradeWalk Walk)
		{
			bool bChanged = false;

			for (TInstancedStruct<FUAFModifierAnimNodeDesc>& Modifier : InOutModifiers)
			{
				bChanged |= UpgradeDescTreeImpl(Modifier, FUAFModifierAnimNodeDesc::StaticStruct(), Walk);
			}

			return bChanged;
		}

		static bool UpgradeDescExImpl(FUAFAnimNodeDescEx& InOutDescEx, EUpgradeWalk Walk)
		{
			// The baked node is regenerated from these two, so upgrading it directly would be undone by the
			// rebuild below. That rebuild is the only one on a load that converts: the callers in FUAFAnimNodeDescEx
			// skip their own rebuild when this reports a change
			bool bChanged = UpgradeDescTreeImpl(InOutDescEx.GetBase(), FUAFAnimNodeDesc::StaticStruct(), Walk);
			bChanged |= UpgradeModifiersImpl(InOutDescEx.GetModifiers(), Walk);

			if (bChanged)
			{
				InOutDescEx.Build(InOutDescEx.GetBase(), InOutDescEx.GetModifiers());
			}

			return bChanged;
		}
	}

	bool UpgradeDescTree(TInstancedStruct<FUAFAnimNodeDesc>& InOutDesc)
	{
		return Private::UpgradeDescTreeImpl(InOutDesc, FUAFAnimNodeDesc::StaticStruct(), Private::EUpgradeWalk::WholeTree);
	}

	bool UpgradeDescEx(FUAFAnimNodeDescEx& InOutDescEx)
	{
		return Private::UpgradeDescExImpl(InOutDescEx, Private::EUpgradeWalk::StopAtDescEx);
	}

	bool UpgradeModifierList(TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& InOutModifiers)
	{
		return Private::UpgradeModifiersImpl(InOutModifiers, Private::EUpgradeWalk::StopAtDescEx);
	}
}

#endif // WITH_EDITORONLY_DATA
