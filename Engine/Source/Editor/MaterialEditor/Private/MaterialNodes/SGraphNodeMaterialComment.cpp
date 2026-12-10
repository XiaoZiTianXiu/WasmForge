// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialNodes/SGraphNodeMaterialComment.h"

#include "Input/Events.h"
#include "Input/Reply.h"
#include "Layout/Geometry.h"
#include "Layout/SlateRect.h"
#include "MaterialGraph/MaterialGraphNode_Comment.h"
#include "Materials/MaterialExpressionComment.h"
#include "SGraphNode.h"
#include "SGraphNodeResizable.h"
#include "SGraphPanel.h"
#include "SNodePanel.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateColor.h"
#include "UObject/ObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "SGraphNodeMaterialComment"

void SGraphNodeMaterialComment::Construct(const FArguments& InArgs, class UMaterialGraphNode_Comment* InNode)
{
	SGraphNodeComment::Construct(SGraphNodeComment::FArguments(), InNode);
	this->CommentNode = InNode;
}

int32 SGraphNodeMaterialComment::GetSortDepth() const
{
	if (CommentNode)
	{
		// Negate area so smaller (inner) comments have a higher sort depth than larger (outer) ones.
		// SNodePanel iterates VisibleChildren in reverse for hit-testing, so the last widget in the
		// sorted array wins. Inner comments must sort after outer ones to be reachable by mouse clicks.
		const int32 Area = FMath::Max(1, CommentNode->NodeWidth * CommentNode->NodeHeight);
		return -Area / 10000;
	}
	return SGraphNodeComment::GetSortDepth();
}

void SGraphNodeMaterialComment::MoveTo(const FVector2f& NewPosition, FNodeSet& NodeFilter, bool bMarkDirty)
{
	if (!NodeFilter.Find(SharedThis(this)))
	{
		SGraphNodeComment::MoveTo(NewPosition, NodeFilter, bMarkDirty);
		if (CommentNode && CommentNode->MaterialExpressionComment)
		{
			CommentNode->MaterialExpressionComment->MaterialExpressionEditorX = CommentNode->NodePosX;
			CommentNode->MaterialExpressionComment->MaterialExpressionEditorY = CommentNode->NodePosY;
			CommentNode->MaterialExpressionComment->MarkPackageDirty();
			CommentNode->MaterialDirtyDelegate.ExecuteIfBound();
		}
	}
}

FReply SGraphNodeMaterialComment::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (CommentNode && CommentNode->bLocked)
	{
		const FVector2f LocalPos = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
		const SGraphNodeResizable::EResizableWindowZone Zone = FindMouseZone(LocalPos);
		if (Zone != SGraphNodeResizable::CRWZ_TitleBar &&
			Zone != SGraphNodeResizable::CRWZ_InWindow &&
			Zone != SGraphNodeResizable::CRWZ_NotInWindow)
		{
			return FReply::Unhandled();
		}
	}
	return SGraphNodeComment::OnMouseButtonDown(MyGeometry, MouseEvent);
}

FCursorReply SGraphNodeMaterialComment::OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const
{
	if (CommentNode && CommentNode->bLocked &&
		MouseZone != SGraphNodeResizable::CRWZ_TitleBar &&
		MouseZone != SGraphNodeResizable::CRWZ_InWindow &&
		MouseZone != SGraphNodeResizable::CRWZ_NotInWindow)
	{
		return FCursorReply::Unhandled();
	}
	return SGraphNodeComment::OnCursorQuery(MyGeometry, CursorEvent);
}

bool SGraphNodeMaterialComment::IsNameReadOnly() const
{
	if (CommentNode && CommentNode->bLocked)
	{
		return true;
	}
	return SGraphNodeComment::IsNameReadOnly();
}

TSharedRef<SWidget> SGraphNodeMaterialComment::CreateTitleBarAdditionalContent()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(FMargin(2.f, 0.f, 0.f, 0.f))
		[
			SNew(SBox)
			.WidthOverride(18.f)
			.HeightOverride(18.f)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "NoBorder")
				.ContentPadding(FMargin(2.f))
				.ToolTipText(LOCTEXT("LockCommentTooltip", "Lock/Unlock comment name and size"))
				.OnClicked(this, &SGraphNodeMaterialComment::OnLockButtonClicked)
				[
					SNew(SImage)
					.Image(this, &SGraphNodeMaterialComment::GetLockBrush)
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			]
		];
}

void SGraphNodeMaterialComment::GetOverlayBrushes(bool bSelected, const FVector2f& WidgetSize, TArray<FOverlayBrushInfo>& Brushes) const
{
	const int32 StartCount = Brushes.Num();
	SGraphNodeComment::GetOverlayBrushes(bSelected, WidgetSize, Brushes);

	if (CommentNode && CommentNode->bLocked && Brushes.Num() > StartCount)
	{
		if (!bLockedHandleBrushInitialized)
		{
			LockedHandleBrush = *FAppStyle::GetBrush(TEXT("Graph.Node.Comment.Handle"));
			LockedHandleBrush.TintColor = FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.2f));
			bLockedHandleBrushInitialized = true;
		}
		Brushes[StartCount].Brush = &LockedHandleBrush;
	}
}

const FSlateBrush* SGraphNodeMaterialComment::GetLockBrush() const
{
	const bool bIsLocked = CommentNode && CommentNode->bLocked;
	return FAppStyle::GetBrush(bIsLocked ? "Icons.Lock" : "Icons.Unlock");
}

FReply SGraphNodeMaterialComment::OnLockButtonClicked()
{
	if (!CommentNode)
	{
		return FReply::Handled();
	}

	const FScopedTransaction Transaction(LOCTEXT("ToggleCommentLock", "Toggle Comment Lock"));
	CommentNode->Modify();
	CommentNode->bLocked = !CommentNode->bLocked;

	if (CommentNode->MaterialExpressionComment)
	{
		CommentNode->MaterialExpressionComment->Modify();
		CommentNode->MaterialExpressionComment->bLocked = CommentNode->bLocked;
		CommentNode->MaterialExpressionComment->MarkPackageDirty();
		CommentNode->MaterialDirtyDelegate.ExecuteIfBound();
	}

	// GetOverlayBrushes() runs inside SGraphPanel::OnPaint, not this widget's own paint,
	// so invalidating the panel is required to pick up the handle brush change.
	if (TSharedPtr<SGraphPanel> Panel = GetOwnerPanel())
	{
		Panel->Invalidate(EInvalidateWidgetReason::Paint);
	}

	return FReply::Handled();
}

void SGraphNodeMaterialComment::ApplyFitBounds(const FSlateRect& NewBounds, const FText& TransactionLabel)
{
	if (!CommentNode)
	{
		return;
	}

	const FScopedTransaction Transaction(TransactionLabel);
	CommentNode->Modify();
	CommentNode->SetBounds(NewBounds);

	if (CommentNode->MaterialExpressionComment)
	{
		CommentNode->MaterialExpressionComment->Modify();
		CommentNode->MaterialExpressionComment->SizeX = CommentNode->NodeWidth;
		CommentNode->MaterialExpressionComment->SizeY = CommentNode->NodeHeight;
		CommentNode->MaterialExpressionComment->MaterialExpressionEditorX = CommentNode->NodePosX;
		CommentNode->MaterialExpressionComment->MaterialExpressionEditorY = CommentNode->NodePosY;
		CommentNode->MaterialExpressionComment->MarkPackageDirty();
		CommentNode->MaterialDirtyDelegate.ExecuteIfBound();
	}

	UserSize = FVector2f(static_cast<float>(CommentNode->NodeWidth), static_cast<float>(CommentNode->NodeHeight));
	Invalidate(EInvalidateWidgetReason::Prepass | EInvalidateWidgetReason::Layout);
}

void SGraphNodeMaterialComment::FitToContainedNodes()
{
	if (!CommentNode)
	{
		return;
	}

	HandleSelection(true, true);

	const FCommentNodeSet& NodesUnderComment = CommentNode->GetNodesUnderComment();
	if (NodesUnderComment.IsEmpty())
	{
		return;
	}

	TSharedPtr<SGraphPanel> Panel = GetOwnerPanel();
	if (!Panel.IsValid())
	{
		return;
	}

	FChildren* PanelChildren = Panel->GetManagedChildren();
	FBox2f Bounds(ForceInit);

	for (int32 i = 0; i < PanelChildren->Num(); ++i)
	{
		const TSharedRef<SGraphNode> NodeWidget = StaticCastSharedRef<SGraphNode>(PanelChildren->GetChildAt(i));
		if (NodesUnderComment.Contains(NodeWidget->GetObjectBeingDisplayed()))
		{
			const FVector2f Pos  = NodeWidget->GetPosition2f();
			const FVector2f Size = NodeWidget->GetDesiredSize();
			Bounds += Pos;
			Bounds += (Pos + Size);
		}
	}

	if (!Bounds.bIsValid)
	{
		return;
	}

	const float Pad = 50.f;
	const float TitleH = GetTitleBarHeight();
	ApplyFitBounds(FSlateRect(Bounds.Min.X - Pad, Bounds.Min.Y - Pad - TitleH, Bounds.Max.X + Pad, Bounds.Max.Y + Pad), LOCTEXT("FitCommentToContainedNodes", "Fit Comment to Contained Nodes"));
}

void SGraphNodeMaterialComment::FitToIntersectingNodes()
{
	if (!CommentNode)
	{
		return;
	}

	TSharedPtr<SGraphPanel> Panel = GetOwnerPanel();
	if (!Panel.IsValid())
	{
		return;
	}

	const FVector2f MyPos  = GetPosition2f();
	const FVector2f MySize = GetDesiredSize();
	const FSlateRect CommentRect(MyPos.X, MyPos.Y, MyPos.X + MySize.X, MyPos.Y + MySize.Y);

	FChildren* PanelChildren = Panel->GetManagedChildren();
	FBox2f Bounds(ForceInit);
	TArray<UObject*> IntersectingObjects;

	for (int32 i = 0; i < PanelChildren->Num(); ++i)
	{
		const TSharedRef<SGraphNode> NodeWidget = StaticCastSharedRef<SGraphNode>(PanelChildren->GetChildAt(i));
		UObject* GraphObject = NodeWidget->GetObjectBeingDisplayed();
		if (GraphObject == CommentNode)
		{
			continue;
		}

		const FVector2f Pos  = NodeWidget->GetPosition2f();
		const FVector2f Size = NodeWidget->GetDesiredSize();
		const FSlateRect NodeRect(Pos.X, Pos.Y, Pos.X + Size.X, Pos.Y + Size.Y);

		if (FSlateRect::DoRectanglesIntersect(CommentRect, NodeRect))
		{
			Bounds += Pos;
			Bounds += (Pos + Size);
			IntersectingObjects.Add(GraphObject);
		}
	}

	if (!Bounds.bIsValid)
	{
		return;
	}

	const float Pad = 50.f;
	const float TitleH = GetTitleBarHeight();
	ApplyFitBounds(FSlateRect(Bounds.Min.X - Pad, Bounds.Min.Y - Pad - TitleH, Bounds.Max.X + Pad, Bounds.Max.Y + Pad), LOCTEXT("FitCommentToIntersectingNodes", "Fit Comment to Intersecting Nodes"));

	// HandleSelection uses Slate layout bounds which haven't updated yet, so update
	// the nodes-under-comment list directly from the objects we already collected.
	CommentNode->ClearNodesUnderComment();
	for (UObject* Obj : IntersectingObjects)
	{
		CommentNode->AddNodeUnderComment(Obj);
	}
}

#undef LOCTEXT_NAMESPACE
