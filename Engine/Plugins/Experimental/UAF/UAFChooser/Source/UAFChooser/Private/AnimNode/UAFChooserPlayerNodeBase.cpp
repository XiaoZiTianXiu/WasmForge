// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFChooserPlayerNodeBase.h"

#include <UAF/AnimNodeCore/UAFAnimNodeFactory.h>
#include <UAF/AnimNodeCore/UAFGraphFactoryAssetAnimNodeFactory.h>

#include "AnimNodes/UAFMirrorNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "Module/AnimNextModuleInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFChooserPlayerNodeBase)

namespace UE::UAF::Chooser
{
FUAFChooserPlayerNodeBase::FUAFChooserPlayerNodeBase(FUAFAnimGraphUpdateContext& Context, const FUAFChooserPlayerBaseDesc &InDesc)
	: FUAFBlendStackNode(Context)
	, Desc(InDesc)
{
	InitializeAs<FUAFChooserPlayerNodeBase>(Context);

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
	RegisterInterfaceCache(CachedTimelineInterface);
#endif
}


void FUAFChooserPlayerNodeBase::ChooseNewAnimation(FUAFAnimGraphUpdateContext& Context)
{
	FChooserEvaluationContext ChooserContext;
	ChooserContext.AddStructViewParam(FStructView::Make(*Context.GetVariablesOwner()));

	FUAFChooserPlayerNodeSettings Settings;
	ChooserContext.AddStructViewParam(FStructView::Make(Settings));

	// Add outer object, only for Debugging
	ChooserContext.AddObjectParam(const_cast<UObject*>(Context.GetHostObject()));

	if (CurrentSelectionObject)
	{
		Settings.PlayingAsset = CurrentSelectionObject;
	}
	else if (CurrentSelectionNodeData)
	{
		if (const IUAFAnimNodeDescHasAsset* HasAsset = CurrentSelectionNodeData->FindInterface<IUAFAnimNodeDescHasAsset>())
		{
			Settings.PlayingAsset = HasAsset->GetAsset();
		}
	}

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
	if (const IUAFAnimNodeTimeline* Timeline = FindInterface<IUAFAnimNodeTimeline>(CachedTimelineInterface))
#else
	if (const IUAFAnimNodeTimeline* Timeline = FindInterface<IUAFAnimNodeTimeline>())
#endif
	{
		// @TODO: This won't work well with blendspaces and Motion Matching.
		FUAFAnimNodeTimelineState TimelineState;
		Timeline->GetTimelineState(TimelineState);
		Settings.PlayingAssetAccumulatedTime = TimelineState.CurrentTime;
	}
	
	
	UObject* Result = nullptr;
	if (ChooseNewObject(Context, ChooserContext, Result))
	{
		// if we have a NodeData to create an instance from, or an Object to call into the Factory to create an instance
		if (Settings.AnimNodeData || Settings.AssetData.IsValid() || Result)
		{
			// check if this result is different from the most recently selected one
			if (Settings.bForceBlendTo || Result != CurrentSelectionObject || Settings.AnimNodeData != CurrentSelectionNodeData || Settings.AssetData.GetPtr() != CurrentSelectionAssetData ||
					 CurrentMirror != Settings.bMirror ||
					 (!FMath::IsNearlyEqual(CurrentStartTime, Settings.StartTime, Settings.MinDeltaTimeToForceBlendTo) && Settings.PlaybackRate == 0.0f) ||
					 CurrentCurveOverridesHash != Settings.CurveOverrides.Hash)
			{
				FUAFAnimNodePtr TargetChild = CreateChildInstance(Context, Result, Settings, Desc.MirrorDataTable);

				if (ensure(TargetChild))
				{
					TransitionTo(Context, TargetChild, Desc.Transition.GetPtr());

					CurrentSelectionObject = Result;
					CurrentSelectionNodeData = Settings.AnimNodeData;
					CurrentSelectionAssetData = Settings.AssetData.GetPtr();
					CurrentStartTime = Settings.StartTime;
					CurrentMirror = Settings.bMirror;
					CurrentStartTime = Settings.StartTime;
					CurrentCurveOverridesHash = Settings.CurveOverrides.Hash;
				}
			}
		}
	}
}	
	
	
void FUAFChooserPlayerNodeBase::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	SCOPED_NAMED_EVENT(AnimNode_ChooserPlayer_Update, FColor::Red);

	FUAFBlendStackNode::PreUpdate(Context);

	if (!HasValidChild() || Desc.EvaluationFrequency == EChooserEvaluationFrequency::OnUpdate)
	{
		ChooseNewAnimation(Context);
	}
	else if (Desc.EvaluationFrequency == EChooserEvaluationFrequency::OnLoop)
	{
#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
		if (const IUAFAnimNodeTimeline* Timeline = FindInterface<IUAFAnimNodeTimeline>(CachedTimelineInterface))
#else
		if (const IUAFAnimNodeTimeline* Timeline = FindInterface<IUAFAnimNodeTimeline>())
#endif
		{
			FUAFAnimNodeTimelineState TimelineState;
			Timeline->GetTimelineState(TimelineState);
			if (TimelineState.bHasLooped || TimelineState.bHasFinished)
			{
				ChooseNewAnimation(Context);
			}
		}
	}

	// The selection can give us our first child
	ValidateSingleChild();
}

#if UAF_TRACE_ENABLED
UStruct* FUAFChooserPlayerNodeBase::GetDebugStruct() const
{
	return FUAFChooserPlayerBaseDesc::StaticStruct();
}
#endif

FUAFAnimNodePtr FUAFChooserPlayerNodeBase::CreateChildInstance(FUAFAnimGraphUpdateContext& Context, UObject* Result, FUAFChooserPlayerNodeSettings& Settings, TObjectPtr<UMirrorDataTable> MirrorTable)
{
	// The child and the nodes added over it below are made as one. The scope lets them see each other.
	// This exists so that a dynamically generated notify injection site can come after the nodes that ask for it, such as the mirror.
	FUAFNodeBundleScope NodeBundle;
	TUAFScopedTypeGuard<FUAFNodeBundleScope> NodeBundleGuard(Context, &NodeBundle);

	FUAFAnimNodePtr Instance;
	if (Settings.AnimNodeData)
	{
		Instance = Settings.AnimNodeData->CreateInstance(Context);
	}
	else if (Settings.AssetData.IsValid())
	{
		Instance = FUAFGraphFactoryAssetAnimNodeFactory::CreateUAFAnimNodeFromObject(Settings.AssetData, Context);
	}
	else if (Result)
	{
		Instance = FUAFAnimNodeFactory::CreateUAFAnimNodeFromObject(Result, Context);
	}

	if (Instance)
	{
		if (IUAFAnimNodeTimeline* Timeline = Instance->FindInterface<IUAFAnimNodeTimeline>())
		{
			Timeline->SetTimelineInitParams({EUAFAnimNodeTimelineInitType::Time, Settings.StartTime});
		}

		if (Settings.PlaybackRate != 1.0)
		{
			FUAFScalePlayRateNodeDesc PlayRateDesc;
			PlayRateDesc.PlayRateMultiplier = Settings.PlaybackRate;
			Instance = MakeAnimNodeWithDesc<FUAFScalePlayRateNode>(Context, PlayRateDesc, Instance);
		}

		if (Settings.bMirror && MirrorTable)
		{
			FUAFMirrorNodeDesc MirrorDesc;
			MirrorDesc.bShouldMirror = Settings.bMirror;
			MirrorDesc.MirrorDataTable = MirrorTable;
			Instance = MakeAnimNodeWithDesc<FUAFMirrorNode>(Context, MirrorDesc, Instance);
		}

		return Instance;
	}
	return nullptr;
}

}
