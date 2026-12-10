// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Notify/UAFNotifyDispatchEntry.h"
#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceId.h"
#include "UAF/AnimNodeCore/UAFScopedTypeId.h"

class UAnimMontage;

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	enum class EUAFMontageTransitionState : uint8
	{
		BlendActive,
		BlendCompleteToTarget,
		BlendCompleteToSource
	};
	
	struct FMontagePoseData
	{
		// If the montage segment is looping.
		bool bIsLooping = false;
		
		// The position of the animation of the current montage segment.
		float AnimPosition = 0.0f;
		
		// The delta time record created for the animation of the current montage segment.
		FDeltaTimeRecord DeltaTimeRecord = FDeltaTimeRecord();
		
		// The animation sequence being played by the current montage segment.
		TWeakObjectPtr<UAnimSequence> WeakAnimationSequence = nullptr;

		// The notifies this montage instance fired this update, gathered by the slot.
		// The montage player takes them and emits them. The slot emits what is left.
		TArray<FUAFNotifyDispatchEntry> Notifies;
	};
	
	struct FMontageBlendData
	{
		// If the montage is additive, which drives how the animation will be applied.
		bool bIsAdditive = false;
		
		// If the montage is blending out, used to control transition completion.
		bool bIsBlendingOut = false;
		
		// The montage weight normalized across all montages playing within the same slot.
		float NormalizedMontageWeight = 0.0f;
		
		// The skeleton used for skeleton based blend profiles, if used.
		TWeakObjectPtr<const USkeleton> Skeleton = nullptr;
		
		// Bone weights normalized similar to the montage weight across all montages playing in the same slot. 
		// Used if any montages with blend profiles are active.
		TArray<float> NormalizedBoneWeights;
		
		const USkeleton* GetSkeleton() const
		{
			return Skeleton.IsValid() ? Skeleton.Get() : nullptr;
		}
	};
	
	// Struct used to keep track of the relevant montage data per frame
	struct FActiveMontageEntry
	{
		explicit FActiveMontageEntry(const int32 InInstanceID)
			: InstanceID(InInstanceID)
		{
			bNewlyCreated = true;
		}

		// The montage instance ID. Used to identify the same montage instances across frames
		const int32 InstanceID;

		// Evaluation relevant data for this montage instance
		FMontagePoseData EvalData = FMontagePoseData();

		// Blend relevant data for this montage instance
		FMontageBlendData BlendData = FMontageBlendData();

		// The name of the montage, mainly used as debug information
		FName MontageName = NAME_None;

		// The montage of this instance, which its player node names as the source of its notifies.
		// Set on every update from the montage component, which keeps the montage alive while the instance plays.
		const UAnimMontage* Montage = nullptr;

		// If this entry has been newly created and therefore needs a node to be created or it
		bool bNewlyCreated = false;

		// Flag is this entry is still relevant or can be removed
		bool bSeenThisUpdate = false;

		// The montage weight not normalized across all montages playing in the slot. Used for notify dispatch.
		float MontageWeight = 0.0f;
	};

	// The montage data for one slot
	// The slot pushes it onto the update context during its PreUpdate and pops it in its PostUpdate and can be resolved with FindScoped.
	struct FUAFMontageSlotData
	{
		static constexpr FUAFScopedTypeId TypeId = FUAFScopedTypeId::MakeFromString(TEXT("FUAFMontageSlotData"));

		// Returns the blend data for the given montage instance, or nullptr when that montage is not active in this slot.
		// Do not hold onto the pointer, it is invalidated when the owning slot rebuilds its entries.
		[[nodiscard]] const FMontageBlendData* FindBlendData(const int32 MontageInstanceID) const
		{
			const FActiveMontageEntry* Entry = FindEntry(MontageInstanceID);
			return Entry ? &Entry->BlendData : nullptr;
		}

		// Returns the pose data for the given montage instance, or nullptr when that montage is not active in this slot.
		// Do not hold onto the pointer, it is invalidated when the owning slot rebuilds its entries.
		[[nodiscard]] const FMontagePoseData* FindPoseData(const int32 MontageInstanceID) const
		{
			const FActiveMontageEntry* Entry = FindEntry(MontageInstanceID);
			return Entry ? &Entry->EvalData : nullptr;
		}

		// As above, for the montage player, which takes the notifies of its instance.
		[[nodiscard]] FMontagePoseData* FindPoseData(const int32 MontageInstanceID)
		{
			return const_cast<FMontagePoseData*>(AsConst(*this).FindPoseData(MontageInstanceID));
		}
		
	private:
		friend class FUAFMontageSlotNode;
		
		TArray<FActiveMontageEntry>& GetMontageEntries()
		{
			return ActiveMontages;
		}

		const FActiveMontageEntry* FindEntry(const int32 MontageInstanceID) const
		{
			return ActiveMontages.FindByPredicate([MontageInstanceID](const FActiveMontageEntry& Entry)
			{
				return Entry.InstanceID == MontageInstanceID;
			});
		}
		
		TArray<FActiveMontageEntry> ActiveMontages;
	};


	struct IUAFMontageTransitionNode 
	{
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("IUAFMontageTransitionNode"));

		virtual ~IUAFMontageTransitionNode() = default;
		
		// Returns the current state of the transition
		// They are either actively blending or the source or target has been fully blended in
		virtual EUAFMontageTransitionState GetMontageTransitionState() const = 0;
		
		// Returns if the transition handles additive animations
		virtual bool IsAdditive() const = 0;
		
		// Replaces the source node of this transition with the passed in node
		// Returns the previous source node
		virtual FUAFAnimNodePtr SetSourceNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr NewSource) = 0;

		// Returns this transition as its sibling IUAFTransitionNode. Implementors share both bases, so this never returns null.
		virtual IUAFTransitionNode* AsTransition() = 0;

		// Prunes a completed transition down to its resolved node,
		// following any nested completed montage transitions to whichever side (source or target) they resolved to.
		[[nodiscard]] FUAFAnimNodePtr PruneTarget()
		{
			IUAFTransitionNode* Transition = AsTransition();
			ensure(Transition->IsComplete());

			return PruneChain(Transition->ReleaseTarget());
		}

		[[nodiscard]] FUAFAnimNodePtr PruneSource()
		{
			IUAFTransitionNode* Transition = AsTransition();
			ensure(Transition->IsComplete());

			return PruneChain(Transition->ReleaseSource());
		}

	private:
		[[nodiscard]] static FUAFAnimNodePtr PruneChain(FUAFAnimNodePtr Node)
		{
			while (Node)
			{
				IUAFTransitionNode* Transition = Cast<IUAFTransitionNode>(Node);
				if (Transition && Transition->IsComplete())
				{
					if (const IUAFMontageTransitionNode* MontageTransition = Cast<IUAFMontageTransitionNode>(Node))
					{
						Node = (MontageTransition->GetMontageTransitionState() == EUAFMontageTransitionState::BlendCompleteToSource)
							? Transition->ReleaseSource()
							: Transition->ReleaseTarget();

						continue;
					}
				}
				break;
			}

			return Node;
		}
	};
	
	struct IUAFMontageDataNode 
	{
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("IUAFMontageDataNode"));

		virtual ~IUAFMontageDataNode() = default;
		
		// Returns the unique ID for the montage associated with this node
		virtual int32 GetMontageInstanceID() const = 0;
	};
	
}

#undef UE_API
