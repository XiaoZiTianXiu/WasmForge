// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/Montage/UAFMontagePlayerNode.h"

#include "Animation/AnimMontage.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"
#include "UAF/Notify/UAFNotifyInjectionUtils.h"
#include "Injection/UAFMontageComponent.h"

namespace UE::UAF
{
	FUAFMontagePlayerNode::FUAFMontagePlayerNode(FUAFAnimGraphUpdateContext& Context, const int32 InMontageInstanceID, const FName& InMontageName,
		const UAnimMontage* InMontage)
		: FUAFAnimNode(Context)
		, MontageInstanceID(InMontageInstanceID)
		, MontageName(InMontageName)
		, Montage(InMontage)
	{
		InitializeAs<FUAFMontagePlayerNode>(Context);
		DecompressAnimOp.SetDebugOwner(this);
		// The slot gathers the notifies of its montages, and this node emits those of its instance. See PreUpdate.
		DecompressAnimOp.SetExtractNotifies(false);

		MontagePlayerOpsArray[0] = &DecompressAnimOp;
		MontagePlayerOpsArray[1] = &AppendNotifiesAnimOp;
		MontagePlayerOps = FUAFAnimOpArrayView::Make(MontagePlayerOpsArray);
		MontagePlayerOps.SetDebugOwner(this);

		SetPostAnimOp(FUAFNullAnimOp::Get());
	}

	void FUAFMontagePlayerNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_PreUpdate_UAFMontagePlayerNode, FColor::Blue);
		
		AppendNotifiesAnimOp.ClearNotifies();

		bool bValidAnimSetup = false;
		if (FUAFMontageSlotData* SlotData = Context.FindScoped<FUAFMontageSlotData>())
		{
			if (FMontagePoseData* PoseData = SlotData->FindPoseData(MontageInstanceID))
			{
				if (PoseData->WeakAnimationSequence.IsValid())
				{
					bValidAnimSetup = true;
					if (DecompressAnimOp.GetAnimSequence() != PoseData->WeakAnimationSequence.Get())
					{
						// A new animation is playing in this montage instance, so re-init the decompress anim op
						constexpr bool bInterpolate = true;
						constexpr bool bExtractTrajectory = true;
						DecompressAnimOp.Initialize(PoseData->WeakAnimationSequence.Get(), PoseData->AnimPosition, PoseData->bIsLooping, bInterpolate, bExtractTrajectory);
					}
					
					DecompressAnimOp.SetSampleState(PoseData->AnimPosition, PoseData->DeltaTimeRecord);

					// Notifies emitted from here get the notify injection site this node is under. Emitted from the slot,
					// which is above the players of all its montages, they would get the site around the slot.
					if (PoseData->Notifies.IsEmpty())
					{
						SetPostAnimOp(&DecompressAnimOp);
					}
					else
					{
						AppendNotifiesAnimOp.AppendNotifies(MoveTemp(PoseData->Notifies));
						SetPostAnimOp(&MontagePlayerOps);
					}
					
					UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Delta",  PoseData->DeltaTimeRecord.Delta);
				}
			}
		}
		
		if (!bValidAnimSetup)
		{
			SetPostAnimOp(FUAFNullAnimOp::Get());
		}
	}
	
	void* FUAFMontagePlayerNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		if (Id == IUAFMontageDataNode::InterfaceId)
		{
			return static_cast<IUAFMontageDataNode*>(this);
		}

		return FUAFAnimNode::GetInterface(Id, VisitorStack);
	}

	void FUAFMontagePlayerNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFMontagePlayerNode* That = static_cast<FUAFMontagePlayerNode*>(This);
		Collector.AddPropertyReferencesWithStructARO(FUAFDecompressAnimSequenceAnimOp::StaticStruct(), &That->DecompressAnimOp);
		Collector.AddPropertyReferencesWithStructARO(FUAFAppendNotifiesAnimOp::StaticStruct(), &That->AppendNotifiesAnimOp);
		Collector.AddReferencedObject(That->Montage);
	}
	
	void FUAFMontagePlayerNode::PostMakeAnimNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode)
	{
		const FUAFMontagePlayerNode* This = static_cast<const FUAFMontagePlayerNode*>(InOutNode.GetReference());
		Notify::TryWrapWithImplicitInjectionSite(Context, InOutNode, This->Montage);
	}

	int32 FUAFMontagePlayerNode::GetMontageInstanceID() const
	{
		return MontageInstanceID;
	}

#if UAF_TRACE_ENABLED
	FString FUAFMontagePlayerNode::GetDebugName() const
	{
		return MontageName.ToString();
	}

	UStruct* FUAFMontagePlayerNode::GetDebugStruct() const
	{
		return FUAFAnimNodeDesc::StaticStruct();
	}
#endif
}
