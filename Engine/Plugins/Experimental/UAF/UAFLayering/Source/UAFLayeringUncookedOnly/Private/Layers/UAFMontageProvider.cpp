// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Layers/UAFMontageProvider.h"

#include "AnimNextController.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "UAFLayerStack_EditorData.h"
#include "Components/HorizontalBox.h"
#include "Graph/RigUnit_AnimNextTraitStack.h"
#include "Injection/MontageTrait.h"
#include "Layers/UAFLayer.h"
#include "ScopedTransaction.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/Montage/UAFMontageSlotNode.h"
#include "Widgets/Input/SEditableTextBox.h"

#define LOCTEXT_NAMESPACE "UAFMontageProvider"

URigVMPin* FUAFMontageProvider::CreateLayerContentTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext)
{
	LayerCreationContext.LastNodeLocation += FVector2D(0.0f, 500.0f);

	// Create trait stack
	URigVMUnitNode* MontageTraitStackNode = LayerCreationContext.GraphController->AddUnitNode(FRigUnit_AnimNextTraitStack::StaticStruct(), FRigVMStruct::ExecuteName, LayerCreationContext.LastNodeLocation, FString(), false);
	if (MontageTraitStackNode == nullptr)
	{
		LayerCreationContext.CompileSettings.ReportError(TEXT("Failed to create trait stack to host layer content."));
		return nullptr;
	}

	// Create legacy montage trait
	FUAFMontageTraitSharedData DataDefaults;
	DataDefaults.SlotName = SlotName;
	DataDefaults.bAlwaysUpdateSource = bAlwaysUpdateSource;
	DataDefaults.bDisableSynchronization = bDisableSynchronization;

	const FName MontageTraitName = LayerCreationContext.GraphController->AddTraitStruct(MontageTraitStackNode, TInstancedStruct<FUAFMontageTraitSharedData>::Make(DataDefaults), INDEX_NONE, false, false);
	if (MontageTraitName.IsNone())
	{
		LayerCreationContext.CompileSettings.ReportError(TEXT("Failed to create Montage Trait."));
		return nullptr;
	}

	// return result pin to connect to the rest of the graph
	URigVMPin* MontageTraitStackResult = MontageTraitStackNode->FindPin(GET_MEMBER_NAME_STRING_CHECKED(FRigUnit_AnimNextTraitStack, Result));
	if (MontageTraitStackResult == nullptr)
	{
		LayerCreationContext.CompileSettings.ReportError(TEXT("Failed to retrieve Result pin from trait stack"));
		return nullptr;
	}

	return MontageTraitStackResult;
}

bool FUAFMontageProvider::CreateContentAnimNodeDescWithInput(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, const UE::UAF::FUAFAnimNodeDescEx& InputPoseNodeDesc, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData)
{
	TInstancedStruct<UE::UAF::FUAFMontageSlotNodeDesc> MontageSlotAnimNodeDesc = TInstancedStruct<UE::UAF::FUAFMontageSlotNodeDesc>::Make();
	MontageSlotAnimNodeDesc->SlotName = SlotName;
	if (InputPoseNodeDesc.IsValid())
	{
		MontageSlotAnimNodeDesc->Input = InputPoseNodeDesc;	
	}

	OutAnimNodeData = UE::UAF::FUAFAnimNodeDescEx::Make(MontageSlotAnimNodeDesc, {});
	return true;
}

FName FUAFMontageProvider::GetSlotName(TNotNull<UUAFLayer*> InLayer)
{
	const FUAFMontageProvider* Provider = InLayer->GetLayerContentProvider().GetPtr<FUAFMontageProvider>();
	return Provider != nullptr ? Provider->SlotName : NAME_None;
}

bool FUAFMontageProvider::SetSlotName(TNotNull<UUAFLayer*> InLayer, const FName InSlotName)
{
	FUAFMontageProvider* Provider = InLayer->GetLayerContentProvider().GetMutablePtr<FUAFMontageProvider>();
	if (Provider == nullptr)
	{
		return false;
	}

	// A row can still commit on focus loss while its layer leaves the stack, and the undo buffer keeps that layer alive
	const UUAFLayerStack_EditorData* EditorData = Cast<UUAFLayerStack_EditorData>(InLayer->GetOuter());
	if (EditorData == nullptr || !EditorData->GetAllLayers().Contains(InLayer))
	{
		return false;
	}

	// The text box also commits when it loses focus without an edit, which must not dirty the asset.
	// Case-insensitive like the montage slot lookup: a casing-only write records no transaction change either
	// (the transaction compares FName references with the default equality), so it would dirty the asset with nothing to undo.
	if (InSlotName == Provider->SlotName)
	{
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetMontageSlotNameAction", "Set Montage Slot Name"));
	InLayer->Modify();
	Provider->SlotName = InSlotName;
	InLayer->BroadcastModified(EAnimNextEditorDataNotifType::PropertyChanged);
	return true;
}

TSharedRef<SWidget> FUAFMontageProvider::CreateContentBodyWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.VAlign(EVerticalAlignment::VAlign_Center)
		[
			SNew(SEditableTextBox)
			.ToolTipText(LOCTEXT("SlotNameLabel", "The name of the montage slot"))
			.Text_Lambda([WeakLayer = TWeakObjectPtr<UUAFLayer>(InLayer)]()
			{
				// Live, so every view of the stack shows an edit or undo made elsewhere, and a focus-loss commit cannot bring back a stale name
				UUAFLayer* Layer = WeakLayer.Get();
				return Layer != nullptr ? FText::FromName(GetSlotName(Layer)) : FText::GetEmpty();
			})
			.OnTextCommitted_Lambda([WeakLayer = TWeakObjectPtr<UUAFLayer>(InLayer)](const FText& Val, ETextCommit::Type TextCommitType)
			{
				// Not captured: this provider lives in the layer's instanced struct buffer, which is reallocated when the content provider type changes
				if (UUAFLayer* Layer = WeakLayer.Get())
				{
					SetSlotName(Layer, FName(Val.ToString()));
				}
			})
		];
}

#undef LOCTEXT_NAMESPACE //UAFMontageProvider
