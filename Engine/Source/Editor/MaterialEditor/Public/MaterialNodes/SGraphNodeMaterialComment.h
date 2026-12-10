// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Input/CursorReply.h"
#include "Input/Reply.h"
#include "Math/Vector2D.h"
#include "SGraphNodeComment.h"
#include "SNodePanel.h"
#include "Styling/SlateBrush.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

#define UE_API MATERIALEDITOR_API

class UMaterialGraphNode_Comment;
template <>
struct TWidgetTypeTraits<class SGraphNodeMaterialComment>
{
	static constexpr bool SupportsInvalidation() { return true; }
};

class SGraphNodeMaterialComment : public SGraphNodeComment
{
public:
	SLATE_BEGIN_ARGS(SGraphNodeMaterialComment){}
	SLATE_END_ARGS()

	UE_API void Construct(const FArguments& InArgs, class UMaterialGraphNode_Comment* InNode);

	// SNodePanel::SNode interface
	UE_API virtual void MoveTo(const FVector2f& NewPosition, FNodeSet& NodeFilter, bool bMarkDirty = true) override;
	UE_API virtual int32 GetSortDepth() const override;
	// End of SNodePanel::SNode interface

	// SWidget interface
	UE_API virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	UE_API virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;
	// End of SWidget interface

	// SGraphNode interface
	UE_API virtual bool IsNameReadOnly() const override;
	// End of SGraphNode interface

	/** Resize the comment box to wrap all fully-contained nodes with 50px padding */
	UE_API void FitToContainedNodes();

	/** Resize the comment box to wrap all nodes that intersect (even partially) with 50px padding */
	UE_API void FitToIntersectingNodes();

protected:
	UE_API virtual TSharedRef<SWidget> CreateTitleBarAdditionalContent() override;
	UE_API virtual void GetOverlayBrushes(bool bSelected, const FVector2f& WidgetSize, TArray<FOverlayBrushInfo>& Brushes) const override;

private:
	void ApplyFitBounds(const FSlateRect& NewBounds, const FText& TransactionLabel);

	FReply OnLockButtonClicked();
	const FSlateBrush* GetLockBrush() const;

	UMaterialGraphNode_Comment* CommentNode;

	/** Dimmed copy of the resize handle brush, shown when locked */
	mutable FSlateBrush LockedHandleBrush;
	mutable bool bLockedHandleBrushInitialized = false;
};

#undef UE_API
