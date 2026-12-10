// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tasks/UAFAnimationTask.h"

#include "StateTreeLinker.h"
#include "StateTreeExecutionContext.h"
#include "UAFStateTreeContext.h"
#include "Asset/UAFAnimGraphAssetData.h"
#include "Factory/AnimGraphFactory.h"
#include "Traits/BlendSpacePlayerTraitData.h"
#include "Traits/SequencePlayerTraitData.h"
#include "UAF/UAFAssetFactory.h"
#include "UObject/FortniteMainBranchObjectVersion.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAFStateTreeTransitionPayloads.h"

#define LOCTEXT_NAMESPACE "UAFAnimationTask"

bool FUAFAnimationTask::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(UAFContextHandle);	
	return true;
}

EStateTreeRunStatus FUAFAnimationTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	using namespace UE::UAF;

	FUAFStateTreeContext& ExecContext = Context.GetExternalData(UAFContextHandle);

	if (!AnimNode.IsValid())
	{
		return EStateTreeRunStatus::Stopped;
	}

	// A blend payload on the transition that was taken overrides this task's default blend
	const FUAFTransitionDesc* Blend = StateTree::PickTransitionBlend(Transition, DefaultTransitionBlend);
	if (ExecContext.StartAnimation(AnimNode.Get().GetPtr(), Blend))
	{
		return EStateTreeRunStatus::Running;
	}

	return EStateTreeRunStatus::Stopped;
}

#if WITH_EDITOR

FText FUAFAnimationTask::GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView, const IStateTreeBindingLookup& BindingLookup, EStateTreeNodeFormatting Formatting) const
{
	if (AnimNode.IsValid())
	{
		if (const UE::UAF::IUAFAnimNodeDescHasAsset* HasAsset = AnimNode.Get()->FindInterface<UE::UAF::IUAFAnimNodeDescHasAsset>())
		{
			if (UObject* Asset = HasAsset->GetAsset())
			{
				return FText::FromString(Asset->GetName());
			}
		}
	}
	return LOCTEXT("UAF_Task_NoAsset", "UAF Animation");
}

void FUAFAnimationTask::GetObjectReferences(TArray<const UObject*>& OutReferencedObjects, FStateTreeDataView InstanceDataView) const
{
	if (InstanceDataView.IsValid())
	{
		if (AnimNode.IsValid())
		{
			if (const UE::UAF::IUAFAnimNodeDescHasAsset* HasAsset = AnimNode.Get()->FindInterface<UE::UAF::IUAFAnimNodeDescHasAsset>())
			{
				if (UObject* Asset = HasAsset->GetAsset())
				{
					OutReferencedObjects.Add(Asset);
				}
			}
		}
	}
}

#endif

#undef LOCTEXT_NAMESPACE
