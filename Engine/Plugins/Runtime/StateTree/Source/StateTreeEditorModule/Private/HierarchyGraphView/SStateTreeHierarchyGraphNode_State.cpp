// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HierarchyGraphView/SStateTreeHierarchyGraphNode_State.h"
#include "HierarchyGraphView/StateTreeHierarchyGraph.h"
#include "HierarchyGraphView/StateTreeHierarchyGraphNode_State.h"
#include "HierarchyGraphView/StateTreeHierarchyGraphSchema.h"
#include "EdGraph/EdGraphPin.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCanvas.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/SInlineEditableTextBlock.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "SCommentBubble.h"
#include "SGraphPin.h"
#include "SNodePanel.h"

namespace UE::StateTree::Editor::GraphView::Private
{
/**
 * Transition pin widget.
 * Draws incoming (input) and outgoing (output) transitions with distinct icons so the direction is visually obvious.
 */
class SHierarchyGraphTransitionPin : public SGraphPin
{
public:
	SLATE_BEGIN_ARGS(SHierarchyGraphTransitionPin) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InPin)
	{
		SGraphPin::Construct(SGraphPin::FArguments(), InPin);

		// The pin name is the transition GUID, which is not meaningful to show; just display the icon.
		SetShowLabel(false);
	}

protected:
	virtual const FSlateBrush* GetPinIcon() const override
	{
		const bool bConnected = IsConnected();
		if (GetDirection() == EGPD_Output)
		{
			return FAppStyle::GetBrush(bConnected ? TEXT("Graph.ExecPin.Connected") : TEXT("Graph.ExecPin.Disconnected"));
		}
		return FAppStyle::GetBrush(bConnected ? TEXT("Graph.Pin.Connected") : TEXT("Graph.Pin.Disconnected"));
	}
};

} // namespace UE::StateTree::Editor::GraphView::Private

namespace UE::StateTree::Editor::GraphView
{

void SHierarchyGraphNode_State::Construct(const FArguments& InArgs, TNotNull<UHierarchyGraphNode_State*> InNode)
{
	GraphNode = InNode;
	SetCursor(EMouseCursor::Default);

	UpdateGraphNode();
	CacheDesiredSize(1.0f);

	// Set initial position from stored data
	{
		FNodeSet EmptySet;
		constexpr bool bMarkDirty = false;
		SGraphNode::MoveTo(GraphNode->GetPosition(), EmptySet, bMarkDirty);
	}
}

void SHierarchyGraphNode_State::MoveTo(const FVector2f& NewPosition, FNodeSet& NodeFilter, bool bMarkDirty)
{
	const FVector2f PreviousPosition = GetPosition2f();
	SGraphNode::MoveTo(NewPosition, NodeFilter, bMarkDirty);

	// Store position in the node data
	if (UHierarchyGraphNode_State* StateNode = Cast<UHierarchyGraphNode_State>(GraphNode))
	{
		// Notify the graph to recalculate parent bounds
		if (UHierarchyGraph* Graph = StateNode->GetOuterUHierarchyGraph())
		{
			Graph->OnNodeMoved(StateNode, PreviousPosition, NewPosition);
		}
	}
}

FVector2D SHierarchyGraphNode_State::ComputeDesiredSize(float) const
{
	return FVector2D(GraphNode->NodeWidth, GraphNode->NodeHeight);
}

void SHierarchyGraphNode_State::UpdateGraphNode()
{
	InputPins.Empty();
	OutputPins.Empty();
	LeftNodeBox.Reset();
	RightNodeBox.Reset();

	constexpr FLinearColor BackgroundColor(FColor(177, 203, 207));

	TSharedRef<SWidget> BodyContent = SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("NoBorder"));

	GetOrAddSlot(ENodeZone::Center)
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SNew(SOverlay)
			// pins
			+ SOverlay::Slot()
			[
				SAssignNew(PinCanvas, SCanvas)
			]
			+ SOverlay::Slot()
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("Kismet.Comment.Background"))
				.ColorAndOpacity(FLinearColor::White)
				.BorderBackgroundColor(BackgroundColor)
				.Padding(FMargin(3.0f))
				[
					SNew(SVerticalBox)
					.ToolTipText(this, &SHierarchyGraphNode_State::GetNodeTooltip)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Fill)
					.VAlign(VAlign_Top)
					[
						SNew(SBorder)
						.BorderImage(FAppStyle::GetBrush("Graph.Node.TitleBackground"))
						.BorderBackgroundColor(this, &SHierarchyGraphNode_State::GetStateColor)
						.Padding(FMargin(10.f, 5.f, 5.f, 3.f))
						.HAlign(HAlign_Fill)
						.VAlign(VAlign_Center)
						[
							SNew(SInlineEditableTextBlock)
							.Style(FAppStyle::Get(), "Graph.CommentBlock.TitleInlineEditableText")
							.Text(this, &SHierarchyGraphNode_State::GetEditableNodeTitleAsText)
							.OnVerifyTextChanged(this, &SHierarchyGraphNode_State::OnVerifyNameTextChanged)
							.OnTextCommitted(this, &SHierarchyGraphNode_State::OnNameTextCommited)
							.IsReadOnly(this, &SHierarchyGraphNode_State::IsNameReadOnly)
							.IsSelected(this, &SHierarchyGraphNode_State::IsSelectedExclusively)
							.MultiLine(true)
							.ModiferKeyForNewLine(EModifierKey::Shift)
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Fill)
					.VAlign(VAlign_Fill)
					[
						BodyContent
					]
				]
			]
		];

	CreatePinWidgets();
}

void SHierarchyGraphNode_State::CreatePinWidgets()
{
	UHierarchyGraphNode_State* StateNode = CastChecked<UHierarchyGraphNode_State>(GraphNode);

	TransitionPinSlots.Reset();

	// Create widgets only for the transition pins; the Link pins are intentionally not displayed. The default
	// AddPin() routes input pins into LeftNodeBox and output pins into RightNodeBox.
	for (UEdGraphPin* Pin : GraphNode->Pins)
	{
		if (Pin && !Pin->bHidden && Pin->PinType.PinCategory == PC_Transition)
		{
			TSharedRef<Private::SHierarchyGraphTransitionPin> PinWidget = SNew(Private::SHierarchyGraphTransitionPin, Pin);
			PinWidget->SetOwner(SharedThis(this));
			if (Pin->Direction == EGPD_Input)
			{
				InputPins.Add(PinWidget);
			}
			else
			{
				OutputPins.Add(PinWidget);
			}

			// Keep the slot so SetTransitionPinPosition can move the pin directly when the node's stored
			// location changes. The pin is identified by the transition ID (stamped on the pin) and direction.
			const FGuid TransitionID = Pin->PersistentGuid;
			const EEdGraphPinDirection Direction = Pin->Direction.GetValue();
			const FIntPoint Location = StateNode->GetTransitionPinLocation(TransitionID, Direction);

			SCanvas::FSlot* PinSlot = nullptr;
			PinCanvas->AddSlot()
				.Expose(PinSlot)
				.Position(FVector2D(Location.X, Location.Y))
				[
					PinWidget
				];
			TransitionPinSlots.Add(TPair<FGuid, EEdGraphPinDirection>(TransitionID, Direction), PinSlot);
		}
	}
}

void SHierarchyGraphNode_State::SetTransitionPinPosition(const FGuid& TransitionID, EEdGraphPinDirection Direction, FIntPoint Location)
{
	if (SCanvas::FSlot** FoundSlot = TransitionPinSlots.Find(TPair<FGuid, EEdGraphPinDirection>(TransitionID, Direction)))
	{
		(*FoundSlot)->SetPosition(FVector2D(Location.X, Location.Y));
	}
}

int32 SHierarchyGraphNode_State::GetSortDepth() const
{
	const UHierarchyGraphNode_State* StateNode = Cast<UHierarchyGraphNode_State>(GraphNode);
	return StateNode ? StateNode->GetStateDepth() + 1 : 1;
}

FText SHierarchyGraphNode_State::GetTitle() const
{
	return GraphNode->GetNodeTitle(ENodeTitleType::FullTitle);
}

FText SHierarchyGraphNode_State::GetNodeTooltip() const
{
	const UHierarchyGraphNode_State* StateNode = Cast<UHierarchyGraphNode_State>(GraphNode);
	return StateNode ? StateNode->GetStateDescription() : FText::GetEmpty();
}

FSlateColor SHierarchyGraphNode_State::GetStateColor() const
{
	constexpr FLinearColor DefaultStateColor(FColor(31, 151, 167));

	const UHierarchyGraphNode_State* StateNode = Cast<UHierarchyGraphNode_State>(GraphNode);
	return StateNode ? StateNode->GetStateColor() : DefaultStateColor;
}

} //namespace UE::StateTree::Editor::GraphView::Private
