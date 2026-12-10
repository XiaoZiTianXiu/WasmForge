// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Viewport/UAFAnimNodeViewportController.h"

#include "EngineLogs.h"
#include "AnimNode/UAFAnimTreeGraphUtils.h"
#include "UAFAnimNodeDescFactory.h"
#include "Component/AnimNextComponent.h"
#include "UAF/Viewport/UAFAnimNodePreviewAssetData.h"
#include "UAF/UAFAssetData.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"

namespace UE::UAF::AnimNodeEditor
{

FUAFAnimNodeViewportController::~FUAFAnimNodeViewportController()
{
	// Editor teardown destroys this controller without a call to OnExit.
	StopListeningForInputKindChanges();
}

void FUAFAnimNodeViewportController::OnEnter(const FViewportContext& InViewportContext)
{
	Editor::FUAFViewportControllerBase::OnEnter(InViewportContext);

	if (Cast<UUAFAnimTree>(InViewportContext.OutlinerObject) == nullptr || InputKindChangedHandle.IsValid())
	{
		return;
	}

	// The input kind of an anim tree decides the node that plays the tree.
	// A compile rebuilds the preview when it finishes, but a save without a compile also bakes the graph.
	// The bake can change the input kind, so a save that changes the kind rebuilds the preview here.
	using namespace UncookedOnly::AnimTreeGraph;
	InputKindChangedHandle = FUAFAnimTreeGraphEditorHooks::OnInputKindChanged.AddLambda([this](UUAFAnimTree& InAnimTree, ECompileReason InReason)
		{
			// A rebuild during a compile would run the tree on a layout that the compile changes.
			if (&InAnimTree != GetPreviewedAsset() || InReason != ECompileReason::Save || PendingRebuildHandle.IsValid())
			{
				return;
			}

			// Rebuild on the next tick, so that the save spawns no preview actors.
			PendingRebuildHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float)
				{
					PendingRebuildHandle.Reset();
					RebuildPreview();
					return false;
				}));
		});
}

void FUAFAnimNodeViewportController::OnExit(FAdvancedPreviewScene* InPreviewScene)
{
	StopListeningForInputKindChanges();

	Editor::FUAFViewportControllerBase::OnExit(InPreviewScene);
}

void FUAFAnimNodeViewportController::StopListeningForInputKindChanges()
{
	if (InputKindChangedHandle.IsValid())
	{
		using FEditorHooks = UncookedOnly::AnimTreeGraph::FUAFAnimTreeGraphEditorHooks;
		FEditorHooks::OnInputKindChanged.Remove(InputKindChangedHandle);
		InputKindChangedHandle.Reset();
	}

	if (PendingRebuildHandle.IsValid())
	{
		FTSTicker::RemoveTicker(PendingRebuildHandle);
		PendingRebuildHandle.Reset();
	}
}

bool FUAFAnimNodeViewportController::CanRunAsset(const UObject* InAsset) const
{
	return FUAFAnimNodeDataFactory::IsAssetRegistered(InAsset->GetClass()) || Editor::FUAFViewportControllerBase::CanRunAsset(InAsset);
}

bool FUAFAnimNodeViewportController::ApplyAsset(UUAFComponent* InComponent, UObject* InAsset) const
{
	if (!FUAFAnimNodeDataFactory::IsAssetRegistered(InAsset->GetClass()))
	{
		return Editor::FUAFViewportControllerBase::ApplyAsset(InComponent, InAsset);
	}

	// The asset becomes the base of the preview node, and the base gets no input pose.
	// So the base slot refuses a modifier.
	// The preview makes one exception: the factory plays a modifier tree in a Modifier Tree node, which gives the tree an input pose.
	// The host input stays empty, so the Modifier Input node of the tree outputs the reference pose.
	const UUAFAnimTree* AnimTree = Cast<UUAFAnimTree>(InAsset);
	FUAFAnimNodeDataFactory::FAssetFilterContext BaseSlot;
	BaseSlot.bAllowModifiers = AnimTree != nullptr && GetAnimTreePlayer(AnimTree->InputKind) == EUAFAnimTreePlayer::ModifierTreeNode;

	const FUAFAnimNodeDescEx AnimNode = FUAFAnimNodeDescEx::Make(FUAFAnimNodeDataFactory::CreateUAFAnimNodeDataFromObjectForSlot(InAsset, BaseSlot), {});
	if (!AnimNode.IsValid())
	{
		UE_LOGF(LogAnimation, Warning, "Workspace Preview: Failed to build an anim node to run %ls", *GetNameSafe(InAsset));
		return false;
	}

	FSystemAssetHandle SystemAssetHandle;
	SystemAssetHandle.InitializeAs<FUAFSystemFactoryAsset_AnimNodePreview>(AnimNode);
	InComponent->SetAsset(MoveTemp(SystemAssetHandle));

	return true;
}

}
