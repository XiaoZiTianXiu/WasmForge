// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Workspace/LayerStackViewportController.h"

#include "EngineLogs.h"
#include "Logging/StructuredLog.h"
#include "StructUtils/InstancedStruct.h"
#include "UAFLayerStack.h"
#include "UAFLayerStack_EditorData.h"
#include "UncookedOnlyUtils.h"
#include "AnimNodes/UAFLayerStackAnimNode.h"
#include "UAF/Viewport/UAFAnimNodePreviewAssetData.h"
#include "Component/AnimNextComponent.h"
#include "UAF/UAFAssetData.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"

namespace UE::UAF::LayeringEditor
{
	bool FLayerStackViewportController::ApplyAsset(UUAFComponent* InComponent, UObject* InAsset) const
	{
		UUAFLayerStack* LayerStack = Cast<UUAFLayerStack>(InAsset);
		if (!LayerStack)
		{
			return false;
		}

		// The asset factory resolves a layer stack to a trait graph, which only a stack compiled with trait data can run
		// TODO: Remove once trait support is dropped and every layer stack compiles to anim node data
		const UUAFLayerStack_EditorData* LayerStackEditorData = UncookedOnly::FUtils::GetEditorData<UUAFLayerStack_EditorData>(LayerStack);
		if (!LayerStackEditorData || !LayerStackEditorData->ShouldCreateAnimNodeData())
		{
			return Editor::FUAFViewportControllerBase::ApplyAsset(InComponent, InAsset);
		}

		TInstancedStruct<FUAFAnimNodeDesc> LayerStackDesc;
		LayerStackDesc.InitializeAs<Layering::FUAFLayerStackNodeDesc>().LayerStack = LayerStack;

		const FUAFAnimNodeDescEx AnimNode = FUAFAnimNodeDescEx::Make(LayerStackDesc, {});
		if (!AnimNode.IsValid())
		{
			UE_LOGFMT(LogAnimation, Warning, "Workspace Preview: Failed to build an anim node to run {LayerStack}", GetNameSafe(LayerStack));
			return false;
		}

		FSystemAssetHandle SystemAssetHandle;
		SystemAssetHandle.InitializeAs<FUAFSystemFactoryAsset_AnimNodePreview>(AnimNode);
		InComponent->SetAsset(MoveTemp(SystemAssetHandle));

		return true;
	}
}
