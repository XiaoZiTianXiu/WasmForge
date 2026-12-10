// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// The punched surfaces after the first (UUnrealCanvasHolePunchBinding::GetSurfaces):
// a compare grid's other tiles, a split's other pane, a face's other video
// tiles. Each is a 3D viewport (cameras shared by link key) or, for a video,
// a media tier with its own clip and transport, at its own rect, with the
// surface's caption over its lower left corner. The first surface keeps the
// panel's own punch, with its curtain, media tier and wipe.
//
// The widgets are kept by the surface's slot (FUnrealCanvasPunchSurfaceSlots),
// not its place in the list: a keyed surface keeps its viewport and its clip
// wherever the page moves it, and only its place in the stack changes.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SCompoundWidget.h"

class UUnrealCanvasHolePunchBinding;
struct FUnrealCanvasHolePunchRect;

class SUnrealCanvasHolePunchSurfaces : public SCompoundWidget
{
public:
	/** Where a surface's rect (CSS pixels of the page) sits in this widget's space. */
	DECLARE_DELEGATE_RetVal_OneParam(FMargin, FRectToOffset, const FUnrealCanvasHolePunchRect&);

	SLATE_BEGIN_ARGS(SUnrealCanvasHolePunchSurfaces) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UUnrealCanvasHolePunchBinding>, Binding)
		/** Where keyboard focus returns when a camera drag ends (the web browser). */
		SLATE_ARGUMENT(TSharedPtr<SWidget>, KeyForwardTarget)
		SLATE_EVENT(FRectToOffset, RectToOffset)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** The caption drawn over a punched surface, in the page's caption style.
	 *  Collapsed while the text is empty. */
	static TSharedRef<SWidget> MakeCaption(TAttribute<FString> Text);

private:
	/** One slot's widgets, its 3D viewport and media tier with the curtain and caption. */
	struct FSurfaceWidget
	{
		TSharedPtr<SWidget> Widget;
		/** Owned by the canvas, as long as Widget is in it. */
		SConstraintCanvas::FSlot* CanvasSlot = nullptr;
		/** When the rect stopped naming the slot, 0 while it names it. */
		double GoneSince = 0.0;
	};

	/** Gives every slot the rect names its widgets, stacked in list order, and
	 *  drops those of a slot the rect has not named for SurfaceGraceSeconds.
	 *  Now is FPlatformTime::Seconds(). */
	void SyncSurfaces(double Now);

	/** Builds the widgets that draw whichever surface holds `Slot`, at ZOrder. */
	void AddSurfaceWidget(int32 Slot, float ZOrder);

	TWeakObjectPtr<UUnrealCanvasHolePunchBinding> Binding;
	TWeakPtr<SWidget> KeyForwardTarget;
	FRectToOffset RectToOffset;
	TSharedPtr<SConstraintCanvas> Canvas;
	/** By slot. */
	TMap<int32, FSurfaceWidget> SurfaceWidgets;
};
