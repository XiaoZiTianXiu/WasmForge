// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialGraph/MaterialGraphNode_FunctionCall.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "MaterialEditor/MaterialNodes/SGraphNodeMaterialBase.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Images/SImage.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialGraphNode_FunctionCall)

class SGraphNodeMaterialFunctionCall : public SGraphNodeMaterialBase
{
public:
	SLATE_BEGIN_ARGS(SGraphNodeMaterialFunctionCall) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UMaterialGraphNode* InNode)
	{
		SGraphNodeMaterialBase::FArguments BaseArgs;
		SGraphNodeMaterialBase::Construct(BaseArgs, InNode);
	}

	virtual void CreateAdvancedViewArrow(TSharedPtr<SVerticalBox> MainBox) override
	{
		if (GraphNode && MainBox.IsValid()
			&& ENodeAdvancedPins::NoPins != GraphNode->AdvancedPinDisplay)
		{
			MainBox->AddSlot()
			.AutoHeight()
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Top)
			.Padding(3, 0, 3, 3)
			[
				SNew(SCheckBox)
				.Visibility(this, &SGraphNodeMaterialFunctionCall::AdvancedViewArrowVisibility)
				.OnCheckStateChanged(this, &SGraphNodeMaterialFunctionCall::OnAdvancedViewChanged)
				.IsChecked(this, &SGraphNodeMaterialFunctionCall::IsAdvancedViewChecked)
				.Cursor(EMouseCursor::Default)
				.ToolTipText(NSLOCTEXT("MaterialGraphNode", "FunctionCallAdvancedView", "Toggle visibility of unconnected pins"))
				.Style(FAppStyle::Get(), "Graph.Node.AdvancedView")
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.VAlign(VAlign_Center)
					.HAlign(HAlign_Center)
					[
						SNew(SImage)
						.Image(this, &SGraphNodeMaterialFunctionCall::GetAdvancedViewArrow)
					]
				]
			];
		}
	}
};

UMaterialGraphNode_FunctionCall::UMaterialGraphNode_FunctionCall(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{}

void UMaterialGraphNode_FunctionCall::AllocateDefaultPins()
{
	Super::AllocateDefaultPins();

	const UMaterialExpressionMaterialFunctionCall* FunctionCall = Cast<UMaterialExpressionMaterialFunctionCall>(MaterialExpression);
	if (!FunctionCall)
	{
		return;
	}

	for (UEdGraphPin* Pin : Pins)
	{
		// Connected pins are always visible.
		// Mark all pins as Advanced, allowing only connected
		// pins to be visible when AdvancedPinDisplay is hidden.
		Pin->bAdvancedView = true;
	}

	AdvancedPinDisplay = FunctionCall->bShowUnusedPins ? ENodeAdvancedPins::Shown : ENodeAdvancedPins::Hidden;
}

void UMaterialGraphNode_FunctionCall::OnAdvancedViewToggled(bool bInAdvancedViewVisible)
{
	Super::OnAdvancedViewToggled(bInAdvancedViewVisible);

	if (UMaterialExpressionMaterialFunctionCall* FunctionCall = Cast<UMaterialExpressionMaterialFunctionCall>(MaterialExpression))
	{
		FunctionCall->Modify();
		FunctionCall->bShowUnusedPins = bInAdvancedViewVisible;
		MaterialDirtyDelegate.ExecuteIfBound();
	}
}

TSharedPtr<SGraphNode> UMaterialGraphNode_FunctionCall::CreateVisualWidget()
{
	return SNew(SGraphNodeMaterialFunctionCall, this);
}
