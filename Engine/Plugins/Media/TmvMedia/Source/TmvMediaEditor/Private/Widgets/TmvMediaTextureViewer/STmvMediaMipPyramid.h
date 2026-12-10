// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Math/IntPoint.h"
#include "Math/Vector2D.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class SConstraintCanvas;
class UMediaTexture;

/**
 * Every mip of a media texture at the same time, drawn straight from the texture. Packed or in a row, with pan (middle
 * or right drag) and zoom (wheel, about the cursor).
 */
class STmvMediaMipPyramid : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STmvMediaMipPyramid) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetMediaTexture(UMediaTexture* InMediaTexture);

	/** Rebuilds the cells if the texture's size or mip count changed. */
	void Refresh();

	/** Layout toggle and zoom box, for the panel's toolbar. */
	TSharedRef<SWidget> MakeViewControls();

	//~ Begin SWidget
	virtual FReply OnMouseWheel(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply OnMouseButtonDown(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent) override;
	//~ End SWidget

private:
	enum class ELayout : uint8
	{
		/** Mip 0 on the left, the smaller mips stacked in a column to its right. */
		Packed,
		Row,
	};

	struct FCell
	{
		FIntPoint MipSize = FIntPoint::ZeroValue;
		/** On-screen size at zoom 1. */
		FVector2D BaseDisplaySize = FVector2D::ZeroVector;
	};

	void RebuildLayout();
	TSharedRef<SWidget> MakeCellWidget(int32 InMipLevel) const;

	void SetLayout(ELayout InLayout);
	void SetZoomAroundPoint(float InZoom, const FVector2D& InLocalAnchor);
	FMargin GetContentOffset() const;

	static bool IsPanButton(const FPointerEvent& InMouseEvent);

	TWeakObjectPtr<UMediaTexture> MediaTexture;

	/** One per mip level. */
	TArray<FCell> Cells;

	/** What Cells were built for. */
	TWeakObjectPtr<UMediaTexture> BuiltTexture;
	FIntPoint BuiltSize = FIntPoint::ZeroValue;
	int32 BuiltNumMips = 0;

	TSharedPtr<SConstraintCanvas> Canvas;

	ELayout Layout = ELayout::Packed;
	float Zoom = 1.0f;

	/** Top-left of the content in the canvas. */
	FVector2D PanOffset = FVector2D::ZeroVector;
	bool bIsPanning = false;

	/** Mip 0's on-screen width at zoom 1. */
	static constexpr float MaxMip0DisplayWidth = 512.0f;

	/** Narrower cells, which the label wouldn't fit, show it as a tooltip only. */
	static constexpr float MinLabelDisplayWidth = 128.0f;

	static constexpr float MinZoom = 0.1f;
	static constexpr float ZoomWheelStep = 1.2f;

	/** On-screen size a texel can be zoomed to, so the texels of mip 0 can be inspected at any texture size. */
	static constexpr float MaxTexelDisplaySize = 64.0f;

	/** Set from the texture's size so a texel of mip 0 can reach MaxTexelDisplaySize. */
	float MaxZoom = MaxTexelDisplaySize;
};
