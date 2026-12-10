// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFChooserPlayerNode.h"
#include "AnimNode/AnimNodeResult.h"
#include "Module/AnimNextModuleInstance.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFAssetTraceInfo.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFChooserPlayerNode)

namespace UE::UAF::Chooser
{
FUAFChooserPlayerNode::FUAFChooserPlayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFChooserPlayerNodeDesc& InDesc)
	: FUAFChooserPlayerNodeBase(Context, InDesc)
	, Desc(InDesc)
{
	InitializeAs<FUAFChooserPlayerNode>(Context);
}

void FUAFChooserPlayerNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	// Trace the asset on the node so asset-based nodes consistently surface their "Asset" row in the rewind
	// debugger, and list it in the asset info track.
	UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Asset", FConstStructView::Make(FUAFAssetTraceInfo(Desc.Chooser)));
	UAF_TRACE_ASSETINFO(Context, GetDebugInstanceId(), Desc.Chooser, Context.GetTotalWeight(), "Asset");

	if (Desc.Chooser)
	{
		FUAFChooserPlayerNodeBase::PreUpdate(Context);
	}
	else
	{
		// Nothing to choose from, but the blend stack must still produce a pose
		FUAFBlendStackNode::PreUpdate(Context);
	}
}

bool FUAFChooserPlayerNode::ChooseNewObject(FUAFAnimGraphUpdateContext& AnimContext, FChooserEvaluationContext& ChooserContext, UObject*& OutResult)
{
	UChooserTable::EvaluateChooser(ChooserContext, Desc.Chooser, FObjectChooserBase::FObjectChooserIteratorCallback::CreateLambda([&OutResult](UObject* InResult)
	{
		OutResult = InResult;
		return FObjectChooserBase::EIteratorStatus::Stop;
	}));
	return true;
}

#if UAF_TRACE_ENABLED
FString FUAFChooserPlayerNode::GetDebugName() const
{
	if (Desc.Chooser)
	{
		return Desc.Chooser->GetName();
	}
	else
	{
		return "Chooser Player";
	}
}

UStruct* FUAFChooserPlayerNode::GetDebugStruct() const
{
	return FUAFChooserPlayerNodeDesc::StaticStruct();
}
#endif

FUAFAnimNodePtr FUAFChooserPlayerNode::EvaluateChooser(FUAFAnimGraphUpdateContext& Context,
		TObjectPtr<const UUAFAnimChooserTable> Chooser,
		TObjectPtr<UMirrorDataTable> MirrorTable,
		EChooserEvaluationFrequency EvaluationFrequency)
{
	if (Chooser)
	{
		FChooserEvaluationContext ChooserContext;
		ChooserContext.AddStructViewParam(FStructView::Make(*Context.GetVariablesOwner()));

		FUAFChooserPlayerNodeSettings Settings;
		ChooserContext.AddStructViewParam(FStructView::Make(Settings));

		// Add outer object, only for Debugging
		ChooserContext.AddObjectParam(const_cast<UObject*>(Context.GetHostObject()));

		UObject* Result = nullptr;
		UChooserTable::EvaluateChooser(ChooserContext, Chooser, FObjectChooserBase::FObjectChooserIteratorCallback::CreateLambda([&Result](UObject* InResult)
		{
			if (InResult)
			{
				Result = InResult;
				return FObjectChooserBase::EIteratorStatus::Stop;
			}
			return FObjectChooserBase::EIteratorStatus::Failed;
		}));

		return CreateChildInstance(Context, Result, Settings, MirrorTable);
	}

	return nullptr;
}

FUAFAnimNodePtr FUAFChooserPlayerNode::CreateInstance(FUAFAnimGraphUpdateContext& Context, const FUAFChooserPlayerNodeDesc& Desc)
{
	if (Desc.EvaluationFrequency == EChooserEvaluationFrequency::OnInitialUpdate || Desc.EvaluationFrequency == EChooserEvaluationFrequency::OnBecomeRelevant )
	{
		// evaluate immediately
		if (Desc.Chooser)
		{
			if (FUAFAnimNodePtr Instance = EvaluateChooser(Context, Desc.Chooser, Desc.MirrorDataTable, Desc.EvaluationFrequency))
			{
				return Instance;
			}
		}
	}

	return MakeAnimNode<FUAFChooserPlayerNode>(Context, Desc);
}

FUAFAnimNodePtr FUAFChooserPlayerNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return FUAFChooserPlayerNode::CreateInstance(Context, *this);

}

void* FUAFChooserPlayerNodeDesc::GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack)
{
	if (Id == IUAFAnimNodeDescHasAsset::InterfaceId)
	{
		return static_cast<IUAFAnimNodeDescHasAsset*>(this);
	}
	return nullptr;
}

}
