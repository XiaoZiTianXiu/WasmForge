// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SCustomizableObjectNode.h"

#include "GraphEditorSettings.h"
#include "SCustomizableObjectNodePin.h"
#include "MuCOE/Nodes/CustomizableObjectNode.h"
#include "SGraphPin.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "Styling/StyleColors.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "CustomizableObjectEditor"


void SCustomizableObjectNode::Construct(const FArguments& InArgs, UEdGraphNode* InGraphNode)
{
    GraphNode = InGraphNode;

	// Pin group boxes: transparent rounded panel with an outline that highlights on hover.
	constexpr float PinGroupCornerRadius = 4.0f;
	const FLinearColor PinGroupFillColor = FLinearColor::Transparent;
	PinGroupBackgroundBrush = MakeUnique<FSlateRoundedBoxBrush>(PinGroupFillColor, PinGroupCornerRadius, FLinearColor(1.0f, 1.0f, 1.0f, 0.06f), 1.0f);
	PinGroupBackgroundHoveredBrush = MakeUnique<FSlateRoundedBoxBrush>(PinGroupFillColor, PinGroupCornerRadius, FLinearColor(1.0f, 1.0f, 1.0f, 0.18f), 1.0f);

	// Header row background. Same color used for category headers in the Details panel and Niagara's System Overview node.
	// Only the top corners are rounded so it blends with the group box corners (minus the 1px outline it sits inside of).
	constexpr float HeaderCornerRadius = PinGroupCornerRadius - 1.0f;
	PinGroupHeaderBrush = MakeUnique<FSlateRoundedBoxBrush>(FStyleColors::Header, FVector4(HeaderCornerRadius, HeaderCornerRadius, 0.0f, 0.0f));

    UpdateGraphNode();
}


TSharedPtr<SGraphPin> SCustomizableObjectNode::CreatePinWidget(UEdGraphPin* Pin) const
{
	check(Pin->GetOwningNode());

	return SNew(SCustomizableObjectNodePin, Pin);
}


void SCustomizableObjectNode::CreatePinWidgets()
{
	TArray<FCustomizableObjectNodePinGroup> PinGroups;
	if (const UCustomizableObjectNode* Node = Cast<UCustomizableObjectNode>(GraphNode))
	{
		PinGroups = Node->GetPinGroups();
	}

	if (PinGroups.Num() == 0)
	{
		SGraphNode::CreatePinWidgets();
	}
	else
	{
		TSet<const UEdGraphPin*> GroupedPins;
		for (const FCustomizableObjectNodePinGroup& PinGroup : PinGroups)
		{
			for (const UEdGraphPin* Pin : PinGroup.Pins)
			{
				GroupedPins.Add(Pin);
			}
		}

		// Pins not part of a group are laid out as usual.
		for (UEdGraphPin* Pin : GraphNode->Pins)
		{
			if (!GroupedPins.Contains(Pin))
			{
				CreateStandardPinWidget(Pin);
			}
		}

		// Each group gets its own framed box in the input side of the node.
		for (const FCustomizableObjectNodePinGroup& PinGroup : PinGroups)
		{
			TSharedRef<SVerticalBox> GroupBox = SNew(SVerticalBox);

			bool bAnyPinVisible = false;

			for (UEdGraphPin* Pin : PinGroup.Pins)
			{
				if (!Pin || !ShouldPinBeHidden(Pin)) // Returns true if the pin should be shown
				{
					continue;
				}

				TSharedPtr<SGraphPin> PinWidget = CreatePinWidget(Pin);
				check(PinWidget.IsValid());
				check(PinWidget->GetDirection() == EGPD_Input);

				PinWidget->SetOwner(SharedThis(this));

				GroupBox->AddSlot()
				.AutoHeight()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				.Padding(Settings->GetInputPinPadding())
				[
					PinWidget.ToSharedRef()
				];

				InputPins.Add(PinWidget.ToSharedRef());
				bAnyPinVisible = true;
			}

			if (bAnyPinVisible)
			{
				TSharedRef<SBorder> GroupBorder = SNew(SBorder)
					.Padding(FMargin(1.0f)) // Keep the header inside the box outline
					[
						SNew(SVerticalBox)

						// Header
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SBorder)
							.BorderImage(PinGroupHeaderBrush.Get())
							.Padding(FMargin(6.0f, 3.0f, 6.0f, 3.0f))
							[
								// Same as the pin labels but in bold, following other group headers in graph nodes (e.g. Optimus "Node.GroupLabel")
								SNew(STextBlock)
								.Text(PinGroup.Title)
								.TextStyle(FAppStyle::Get(), NAME_DefaultPinLabelStyle)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
							]
						]

						// Pins
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Left)
						.Padding(FMargin(0.0f, 2.0f, 6.0f, 2.0f))
						[
							GroupBox
						]
					];

				TWeakPtr<SBorder> WeakGroupBorder = GroupBorder;
				GroupBorder->SetBorderImage(TAttribute<const FSlateBrush*>::CreateLambda([this, WeakGroupBorder]()
				{
					const TSharedPtr<SBorder> Border = WeakGroupBorder.Pin();
					return Border && Border->IsHovered() ? PinGroupBackgroundHoveredBrush.Get() : PinGroupBackgroundBrush.Get();
				}));

				LeftNodeBox->AddSlot()
				.AutoHeight()
				.HAlign(HAlign_Fill)
				.Padding(FMargin(4.0f, 3.0f, 0.0f, 3.0f))
				[
					GroupBorder
				];
			}
		}
	}
}


void SCustomizableObjectNode::CreateBelowPinControls(TSharedPtr<SVerticalBox> MainBox)
{
	SGraphNode::CreateBelowPinControls(MainBox);

	if (const UCustomizableObjectNode* Node = Cast<UCustomizableObjectNode>(GraphNode))
	{
		if (Node->IsExperimental())
		{
			MainBox->AddSlot()
			.Padding(FMargin(0.0, 2.0, 0.0, 0.0))
			.AutoHeight()
			[
				SNew(SErrorText)
				.BackgroundColor(FAppStyle::GetColor("ErrorReporting.WarningBackgroundColor"))
				.ErrorText(LOCTEXT("SCONode_Experimental", "EXPERIMENTAL"))
			];
		}
		
		if (Node->IsDeprecated())
		{
			MainBox->AddSlot()
			.Padding(FMargin(0.0, 2.0, 0.0, 0.0))
			.AutoHeight()
			[
				SNew(SErrorText)
				.BackgroundColor(FAppStyle::GetColor("ErrorReporting.WarningBackgroundColor"))
				.ErrorText(LOCTEXT("SCONode_Deprecated", "DEPRECATED"))
			];
		}
		
		if (!Node->IsLoaded())
		{
			MainBox->AddSlot()
			.Padding(FMargin(0.0, 2.0, 0.0, 0.0))
			.AutoHeight()
			[
				SNew(SErrorText)
				.BackgroundColor(FAppStyle::GetColor("ErrorReporting.BackgroundColor"))
				.ErrorText(LOCTEXT("SCONodeExternal_NotLoaded", "NOT LOADED"))
			];
		}
	}
}


FSlateColor SCustomizableObjectNode::GetNodeTitleColor() const
{
	FLinearColor ReturnTitleColor = GetNodeObj()->GetNodeTitleColor();

	if (!GraphNode->IsNodeEnabled() || GraphNode->IsDisplayAsDisabledForced() || GraphNode->IsNodeUnrelated())
	{
		ReturnTitleColor *= FLinearColor(0.5f, 0.5f, 0.5f, 0.4f);
	}
	else
	{
		ReturnTitleColor.A = FadeCurve.GetLerp();
	}
	
	return ReturnTitleColor;
}


void SCustomizableObjectNode::CreateInputSideAddButton(TSharedPtr<SVerticalBox> OutputBox)
{
	SGraphNode::CreateInputSideAddButton(OutputBox);

	if (const UCustomizableObjectNode* Node = Cast<UCustomizableObjectNode>(GraphNode))
	{
		if (Node->GetAddPinButtonNodeSide() == EAddPinNodeButtonLocation::INPUT)
		{
			const FText AddPinButtonText = Node->GetAddPinButtonText();
			const FText AddPinButtonTooltipText = Node->GetAddPinButtonTooltipText();
			
			TSharedRef<SWidget> AddPinButton = AddPinButtonContent(
			AddPinButtonText,
			AddPinButtonTooltipText,
			false);

			FMargin AddPinPadding = Settings->GetOutputPinPadding();
			AddPinPadding.Top += 6.0f;

			OutputBox->AddSlot()
			.AutoHeight()
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Left)
			.Padding(AddPinPadding)
			[
				AddPinButton
			];
		}
	}
}


void SCustomizableObjectNode::CreateOutputSideAddButton(TSharedPtr<SVerticalBox> OutputBox)
{
	SGraphNode::CreateOutputSideAddButton(OutputBox);

	if (const UCustomizableObjectNode* Node = Cast<UCustomizableObjectNode>(GraphNode))
	{
		if (Node->GetAddPinButtonNodeSide() == EAddPinNodeButtonLocation::OUTPUT)
		{
			const FText AddPinButtonText = Node->GetAddPinButtonText();
			const FText AddPinButtonTooltipText = Node->GetAddPinButtonTooltipText();
			
			TSharedRef<SWidget> AddPinButton = AddPinButtonContent(
			AddPinButtonText,
			AddPinButtonTooltipText);

			FMargin AddPinPadding = Settings->GetOutputPinPadding();
			AddPinPadding.Top += 6.0f;

			OutputBox->AddSlot()
			.AutoHeight()
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Right)
			.Padding(AddPinPadding)
			[
				AddPinButton
			];
		}
	}
}


FReply SCustomizableObjectNode::OnAddPin()
{
	if (UCustomizableObjectNode* Node = Cast<UCustomizableObjectNode>(GraphNode))
	{
		Node->AddPinFromUI();
		return FReply::Handled();
	}

	return FReply::Unhandled();
}


#undef LOCTEXT_NAMESPACE

