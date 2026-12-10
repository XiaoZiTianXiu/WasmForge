// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SDynamicMeshElementSelectionOverlayWidget.h"

#include "ContextObjectStore.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "InteractiveToolsContext.h"
#include "Misc/ConfigCacheIni.h"
#include "ModelingWidgets/DynamicMeshElementSelectionDisplayControls.h"
#include "Overlay/SDraggableBoxOverlay.h"
#include "Selection/DynamicMeshElementSelectionMechanic.h"
#include "Selection/DynamicMeshElementSelectionMechanicContextObject.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SDynamicMeshElementSelectionOverlayWidget"

using namespace UE::Geometry;

namespace SDynamicMeshElementSelectionOverlayWidgetLocals
{

constexpr float RowLabelWidth = 64.0f;
constexpr float RowBottomPadding = 4.0f;
constexpr int32 ActionButtonColumns = 4;
constexpr const TCHAR* ConfigSection = TEXT("SDynamicMeshElementSelectionOverlayWidget");
constexpr const TCHAR* ExpandedConfigKey = TEXT("bExpanded");
constexpr const TCHAR* DisplayExpandedConfigKey = TEXT("bDisplayExpanded");

using FMechanicAction = void (UDynamicMeshElementSelectionMechanic::*)();

struct FActionButton
{
	FText Label;
	FText ToolTip;
	FMechanicAction Action;
};

[[nodiscard]] static TSharedRef<SWidget> MakeLabeledRow(const FText& InLabel, const TSharedRef<SWidget>& InContent)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.MinDesiredWidth(RowLabelWidth)
			[
				SNew(STextBlock)
				.Text(InLabel)
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			InContent
		];
}

} // namespace SDynamicMeshElementSelectionOverlayWidgetLocals

void SDynamicMeshElementSelectionOverlayWidget::Construct(const FArguments& InArgs)
{
	using namespace SDynamicMeshElementSelectionOverlayWidgetLocals;

	GConfig->GetBool(ConfigSection, ExpandedConfigKey, bExpanded, GEditorPerProjectIni);
	GConfig->GetBool(ConfigSection, DisplayExpandedConfigKey, bDisplayExpanded, GEditorPerProjectIni);

	ChildSlot
	[
		SNew(UE::ToolWidgets::SDraggableBoxOverlay)
		.InitialAlignmentOffset({ InArgs._DefaultLeftPadding, InArgs._DefaultVerticalPadding })
		.VAlign(InArgs._bPositionRelativeToBottom ? VAlign_Bottom : VAlign_Top)
		.Visibility_Lambda([this]()
		{
			return GetPanelVisibility();
		})
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("EditorViewport.OverlayBrush"))
			.Padding(8.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					MakeSectionHeader(LOCTEXT("SelectionHeader", "Selection"), LOCTEXT("ExpandToolTip", "Show or hide the selection settings"), bExpanded, ExpandedConfigKey)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SVerticalBox)
					.Visibility_Lambda([this]()
					{
						return bExpanded ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
					})
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, RowBottomPadding, 0.0f, RowBottomPadding))
					[
						MakeLabeledRow(LOCTEXT("TopologyLabel", "Topology"), MakeTopologyControl())
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, RowBottomPadding))
					[
						MakeLabeledRow(LOCTEXT("ElementLabel", "Element"), MakeElementControl())
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, RowBottomPadding))
					[
						MakeLabeledRow(LOCTEXT("DragToolLabel", "Drag"), MakeDragToolControl())
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 0.0f, 0.0f, RowBottomPadding))
					[
						MakeOcclusionControls()
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						MakeActionButtons()
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, RowBottomPadding, 0.0f, 0.0f))
					[
						MakeSectionHeader(LOCTEXT("DisplayHeader", "Display"), LOCTEXT("DisplayExpandToolTip", "Show or hide the selection display settings"), bDisplayExpanded, DisplayExpandedConfigKey)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						MakeDisplayControls()
					]
				]
			]
		]
	];

	SetVisibility(EVisibility::SelfHitTestInvisible);
}

bool SDynamicMeshElementSelectionOverlayWidget::BindToContextObject(UInteractiveToolsContext* InToolsContext)
{
	Reset();

	if (InToolsContext == nullptr || InToolsContext->ContextObjectStore == nullptr)
	{
		return ensure(false);
	}

	UDynamicMeshElementSelectionMechanicContextObject* FoundContextObject =
		InToolsContext->ContextObjectStore->FindContext<UDynamicMeshElementSelectionMechanicContextObject>();
	if (FoundContextObject == nullptr)
	{
		return ensure(false);
	}

	ContextObject = FoundContextObject;
	return true;
}

void SDynamicMeshElementSelectionOverlayWidget::Reset()
{
	ContextObject.Reset();
}

UDynamicMeshElementSelectionMechanic* SDynamicMeshElementSelectionOverlayWidget::GetMechanic() const
{
	const UDynamicMeshElementSelectionMechanicContextObject* BoundContextObject = ContextObject.Get();
	return BoundContextObject != nullptr ? BoundContextObject->GetActiveMechanic() : nullptr;
}

EVisibility SDynamicMeshElementSelectionOverlayWidget::GetPanelVisibility() const
{
	const UDynamicMeshElementSelectionMechanic* BoundMechanic = GetMechanic();
	return BoundMechanic != nullptr && BoundMechanic->IsEnabled() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
}

TSharedRef<SWidget> SDynamicMeshElementSelectionOverlayWidget::MakeSectionHeader(const FText& InLabel, const FText& InToolTip, bool& InOutExpanded, const TCHAR* InConfigKey)
{
	bool* Expanded = &InOutExpanded;

	// The header leaves mouse presses unhandled so the draggable box can start a drag from it, and toggles on a release
	// near the press. A drag ends in a drop rather than a release, so dragging the header moves the panel without toggling.
	TSharedRef<TOptional<FVector2f>> PressPosition = MakeShared<TOptional<FVector2f>>();
	TSharedRef<SBorder> Header = SNew(SBorder)
		.Padding(FMargin(0.0f))
		.ToolTipText(InToolTip)
		.Cursor(EMouseCursor::CardinalCross)
		.OnMouseButtonDown_Lambda([PressPosition](const FGeometry&, const FPointerEvent& InMouseEvent)
		{
			if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				*PressPosition = InMouseEvent.GetScreenSpacePosition();
			}
			return FReply::Unhandled();
		})
		// A quick second click arrives as a double click instead of a press. The draggable box ignores double clicks, so
		// handle it here rather than let it reach the viewport behind the panel.
		.OnMouseDoubleClick_Lambda([PressPosition](const FGeometry&, const FPointerEvent& InMouseEvent)
		{
			if (InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
			{
				return FReply::Unhandled();
			}
			*PressPosition = InMouseEvent.GetScreenSpacePosition();
			return FReply::Handled();
		})
		.OnMouseButtonUp_Lambda([PressPosition, Expanded, InConfigKey](const FGeometry&, const FPointerEvent& InMouseEvent)
		{
			if (InMouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
			{
				return FReply::Unhandled();
			}

			const TOptional<FVector2f> PressedAt = *PressPosition;
			PressPosition->Reset();
			if (PressedAt.IsSet() && FVector2f::Distance(PressedAt.GetValue(), InMouseEvent.GetScreenSpacePosition()) <= FSlateApplication::Get().GetDragTriggerDistance())
			{
				*Expanded = *Expanded == false;
				GConfig->SetBool(SDynamicMeshElementSelectionOverlayWidgetLocals::ConfigSection, InConfigKey, *Expanded, GEditorPerProjectIni);
			}
			return FReply::Handled();
		})
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
			[
				SNew(SImage)
				.ColorAndOpacity(FSlateColor::UseForeground())
				.Image_Lambda([Expanded]()
				{
					return FAppStyle::Get().GetBrush(*Expanded ? "TreeArrow_Expanded" : "TreeArrow_Collapsed");
				})
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(InLabel)
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(4.0f, 0.0f, 0.0f, 0.0f))
			[
				SNew(SImage)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Image(FAppStyle::Get().GetBrush("VerticalBoxDragIndicatorShort"))
			]
		];

	Header->SetBorderImage(TAttribute<const FSlateBrush*>::CreateLambda([WeakHeader = TWeakPtr<SBorder>(Header)]()
	{
		const TSharedPtr<SBorder> PinnedHeader = WeakHeader.Pin();
		return FAppStyle::Get().GetBrush(PinnedHeader.IsValid() && PinnedHeader->IsHovered() ? "Brushes.Hover" : "NoBorder");
	}));
	return Header;
}

TSharedRef<SWidget> SDynamicMeshElementSelectionOverlayWidget::MakeTopologyControl()
{
	return SNew(SSegmentedControl<EGeometryTopologyType>)
		.Value_Lambda([this]()
		{
			const UDynamicMeshElementSelectionMechanic* BoundMechanic = GetMechanic();
			return BoundMechanic != nullptr ? BoundMechanic->GetTopologyType() : EGeometryTopologyType::Triangle;
		})
		.OnValueChanged_Lambda([this](EGeometryTopologyType InTopologyType)
		{
			if (UDynamicMeshElementSelectionMechanic* BoundMechanic = GetMechanic())
			{
				BoundMechanic->SetSelectionMode(InTopologyType, BoundMechanic->GetElementType());
			}
		})
		+ SSegmentedControl<EGeometryTopologyType>::Slot(EGeometryTopologyType::Triangle)
		.Text(LOCTEXT("TriangleTopology", "Triangle"))
		.ToolTip(LOCTEXT("TriangleTopologyToolTip", "Select mesh vertices, edges and triangles"))
		+ SSegmentedControl<EGeometryTopologyType>::Slot(EGeometryTopologyType::Polygroup)
		.Text(LOCTEXT("PolygroupTopology", "PolyGroup"))
		.ToolTip(LOCTEXT("PolygroupTopologyToolTip", "Select PolyGroup corners, edges and faces"));
}

TSharedRef<SWidget> SDynamicMeshElementSelectionOverlayWidget::MakeElementControl()
{
	return SNew(SSegmentedControl<EGeometryElementType>)
		.Value_Lambda([this]()
		{
			const UDynamicMeshElementSelectionMechanic* BoundMechanic = GetMechanic();
			return BoundMechanic != nullptr ? BoundMechanic->GetElementType() : EGeometryElementType::Vertex;
		})
		.OnValueChanged_Lambda([this](EGeometryElementType InElementType)
		{
			if (UDynamicMeshElementSelectionMechanic* BoundMechanic = GetMechanic())
			{
				BoundMechanic->SetSelectionMode(BoundMechanic->GetTopologyType(), InElementType);
			}
		})
		+ SSegmentedControl<EGeometryElementType>::Slot(EGeometryElementType::Vertex)
		.Text(LOCTEXT("VertexElement", "Vertex"))
		.ToolTip(LOCTEXT("VertexElementToolTip", "Select vertices"))
		+ SSegmentedControl<EGeometryElementType>::Slot(EGeometryElementType::Edge)
		.Text(LOCTEXT("EdgeElement", "Edge"))
		.ToolTip(LOCTEXT("EdgeElementToolTip", "Select edges"))
		+ SSegmentedControl<EGeometryElementType>::Slot(EGeometryElementType::Face)
		.Text(LOCTEXT("FaceElement", "Face"))
		.ToolTip(LOCTEXT("FaceElementToolTip", "Select faces"));
}

TSharedRef<SWidget> SDynamicMeshElementSelectionOverlayWidget::MakeDragToolControl()
{
	return SNew(SSegmentedControl<EDynamicMeshElementSelectionDragTool>)
		.Value_Lambda([this]()
		{
			const UDynamicMeshElementSelectionMechanic* BoundMechanic = GetMechanic();
			return BoundMechanic != nullptr ? BoundMechanic->GetDragTool() : EDynamicMeshElementSelectionDragTool::None;
		})
		.OnValueChanged_Lambda([this](EDynamicMeshElementSelectionDragTool InDragTool)
		{
			if (UDynamicMeshElementSelectionMechanic* BoundMechanic = GetMechanic())
			{
				BoundMechanic->SetDragTool(InDragTool);
			}
		})
		+ SSegmentedControl<EDynamicMeshElementSelectionDragTool>::Slot(EDynamicMeshElementSelectionDragTool::None)
		.Text(LOCTEXT("NoDragTool", "None"))
		.ToolTip(LOCTEXT("NoDragToolToolTip", "Dragging does not select"))
		+ SSegmentedControl<EDynamicMeshElementSelectionDragTool>::Slot(EDynamicMeshElementSelectionDragTool::RectangleMarquee)
		.Text(LOCTEXT("RectangleDragTool", "Rectangle"))
		.ToolTip(LOCTEXT("RectangleDragToolToolTip", "Drag a rectangle to select"))
		+ SSegmentedControl<EDynamicMeshElementSelectionDragTool>::Slot(EDynamicMeshElementSelectionDragTool::PolyLassoMarquee)
		.Text(LOCTEXT("LassoDragTool", "Lasso"))
		.ToolTip(LOCTEXT("LassoDragToolToolTip", "Drag a lasso to select"))
		+ SSegmentedControl<EDynamicMeshElementSelectionDragTool>::Slot(EDynamicMeshElementSelectionDragTool::Path)
		.Text(LOCTEXT("PathDragTool", "Path"))
		.ToolTip(LOCTEXT("PathDragToolToolTip", "Drag across elements to select them"));
}

TSharedRef<SWidget> SDynamicMeshElementSelectionOverlayWidget::MakeOcclusionControls()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
		[
			SNew(SCheckBox)
			.ToolTipText(LOCTEXT("HitBackFacesToolTip", "Allow clicks to select back-facing elements"))
			.IsChecked_Lambda([this]()
			{
				const UDynamicMeshElementSelectionMechanic* BoundMechanic = GetMechanic();
				return BoundMechanic != nullptr && BoundMechanic->GetHitBackFaces() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			})
			.OnCheckStateChanged_Lambda([this](ECheckBoxState InState)
			{
				if (UDynamicMeshElementSelectionMechanic* BoundMechanic = GetMechanic())
				{
					BoundMechanic->SetHitBackFaces(InState == ECheckBoxState::Checked);
				}
			})
			[
				SNew(STextBlock)
				.Text(LOCTEXT("HitBackFaces", "Back Faces"))
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			SNew(SCheckBox)
			.ToolTipText(LOCTEXT("IncludeOccludedToolTip", "Allow rectangle and lasso selection to select occluded elements"))
			.IsChecked_Lambda([this]()
			{
				const UDynamicMeshElementSelectionMechanic* BoundMechanic = GetMechanic();
				return BoundMechanic != nullptr && BoundMechanic->GetIncludeOccluded() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			})
			.OnCheckStateChanged_Lambda([this](ECheckBoxState InState)
			{
				if (UDynamicMeshElementSelectionMechanic* BoundMechanic = GetMechanic())
				{
					BoundMechanic->SetIncludeOccluded(InState == ECheckBoxState::Checked);
				}
			})
			[
				SNew(STextBlock)
				.Text(LOCTEXT("IncludeOccluded", "Occluded"))
			]
		];
}

TSharedRef<SWidget> SDynamicMeshElementSelectionOverlayWidget::MakeActionButtons()
{
	using namespace SDynamicMeshElementSelectionOverlayWidgetLocals;

	const FActionButton ActionButtons[] =
	{
		{ LOCTEXT("SelectAll", "All"), LOCTEXT("SelectAllToolTip", "Select all elements"), &UDynamicMeshElementSelectionMechanic::SelectAll },
		{ LOCTEXT("ClearSelection", "Clear"), LOCTEXT("ClearSelectionToolTip", "Clear the selection"), &UDynamicMeshElementSelectionMechanic::ClearSelection },
		{ LOCTEXT("InvertSelection", "Invert"), LOCTEXT("InvertSelectionToolTip", "Invert the selection"), &UDynamicMeshElementSelectionMechanic::InvertSelection },
		{ LOCTEXT("SelectConnected", "Connected"), LOCTEXT("SelectConnectedToolTip", "Expand the selection to connected elements"), &UDynamicMeshElementSelectionMechanic::SelectConnected },
		{ LOCTEXT("GrowSelection", "Grow"), LOCTEXT("GrowSelectionToolTip", "Grow the selection by one ring"), &UDynamicMeshElementSelectionMechanic::GrowSelection },
		{ LOCTEXT("ShrinkSelection", "Shrink"), LOCTEXT("ShrinkSelectionToolTip", "Shrink the selection by one ring"), &UDynamicMeshElementSelectionMechanic::ShrinkSelection },
		{ LOCTEXT("SelectBorderVertices", "Border"), LOCTEXT("SelectBorderVerticesToolTip", "Replace the selection with the vertices on its border"), &UDynamicMeshElementSelectionMechanic::SelectBorderVertices },
	};

	TSharedRef<SUniformGridPanel> ButtonGrid = SNew(SUniformGridPanel)
		.SlotPadding(FMargin(1.0f));

	int32 ButtonIndex = 0;
	for (const FActionButton& ActionButton : ActionButtons)
	{
		const FMechanicAction Action = ActionButton.Action;
		ButtonGrid->AddSlot(ButtonIndex % ActionButtonColumns, ButtonIndex / ActionButtonColumns)
		[
			SNew(SButton)
			.HAlign(HAlign_Center)
			.Text(ActionButton.Label)
			.ToolTipText(ActionButton.ToolTip)
			.OnClicked_Lambda([this, Action]()
			{
				if (UDynamicMeshElementSelectionMechanic* BoundMechanic = GetMechanic())
				{
					(BoundMechanic->*Action)();
				}
				return FReply::Handled();
			})
		];
		++ButtonIndex;
	}

	return ButtonGrid;
}

TSharedRef<SWidget> SDynamicMeshElementSelectionOverlayWidget::MakeDisplayControls()
{
	using namespace SDynamicMeshElementSelectionOverlayWidgetLocals;

	TSharedRef<SVerticalBox> DisplayControls = SNew(SVerticalBox)
		.Visibility_Lambda([this]()
		{
			return bDisplayExpanded ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
		});

	const TArray<UE::ModelingUI::FDynamicMeshElementSelectionDisplayControl> Controls =
		UE::ModelingUI::MakeDynamicMeshElementSelectionDisplayControls(AsShared());
	for (int32 ControlIndex = 0; ControlIndex < Controls.Num(); ++ControlIndex)
	{
		const bool bFirstControl = ControlIndex == 0;
		const bool bLastControl = ControlIndex == Controls.Num() - 1;
		DisplayControls->AddSlot()
		.AutoHeight()
		.Padding(FMargin(0.0f, bFirstControl ? RowBottomPadding : 0.0f, 0.0f, bLastControl ? 0.0f : RowBottomPadding))
		[
			MakeLabeledRow(Controls[ControlIndex].Label, Controls[ControlIndex].Widget)
		];
	}

	return DisplayControls;
}

#undef LOCTEXT_NAMESPACE
