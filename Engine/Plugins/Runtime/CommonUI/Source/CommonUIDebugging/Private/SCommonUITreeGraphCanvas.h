// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "Brushes/SlateRoundedBoxBrush.h"
#include "CommonUITreeGraphModel.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Fonts/SlateFontInfo.h"
#include "GenericPlatform/ICursor.h"
#include "Input/Reply.h"
#include "InputCoreTypes.h"
#include "Math/Color.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"

class FPaintArgs;
class FSlateFontMeasure;
class FSlateWindowElementList;
class FWidgetStyle;
struct FCaptureLostEvent;
struct FGeometry;
struct FPointerEvent;
class FSlateRect;

/** Which of a state's three swatch colors is wanted. */
enum class ECommonUITreeGraphColorRole : uint8
{
	Stroke,
	Fill,
	Text
};

/**
 * Everything the canvas paints from, built by the window per push. ChangeTracker is the window's live
 * object rather than a copy: the window re-stamps it and pushes a new state in the same step, so a
 * state must never be kept and reused after a later push.
 */
struct FCommonUITreeGraphCanvasState
{
	TSharedPtr<const FCommonUITreeGraph> Graph;
	TSharedPtr<const FCommonUITreeGraphVisible> Visible;
	/** Parallel to Visible->List, from BuildSubtitles; null paints none. */
	TSharedPtr<const TArray<FString>> Subtitles;
	TSharedPtr<const FCommonUITreeGraphChangeTracker> ChangeTracker;
	FCommonUITreeGraphPrefs Prefs;
	FCommonUITreeGraphView View;
	/** Node key of the selected node; empty for none. */
	FString SelectedKey;
	FString FilterText;
	/** Seconds on the same clock ChangeTracker was stamped with; drives the pulse fade. */
	double Now = 0.0;
};

DECLARE_DELEGATE_OneParam(FOnCommonUITreeGraphSlot, int32 /*Slot*/);
DECLARE_DELEGATE_TwoParams(FOnCommonUITreeGraphZoom, const FVector2f& /*CursorLocal*/, float /*WheelDelta*/);
DECLARE_DELEGATE_OneParam(FOnCommonUITreeGraphPan, const FVector2f& /*DeltaLocal*/);

/**
 * Paints the activatable tree as a node graph with no per-node widgets. Owns no model state and no
 * timers: pans and zooms are reported to the window, which sets a new snapshot. Slots index
 * FCommonUITreeGraphVisible::List of the state current at the click.
 */
class SCommonUITreeGraphCanvas : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SCommonUITreeGraphCanvas) {}
		SLATE_EVENT(FOnCommonUITreeGraphSlot, OnNodeClicked)
		SLATE_EVENT(FOnCommonUITreeGraphSlot, OnChevronClicked)
		SLATE_EVENT(FSimpleDelegate, OnBackgroundClicked)
		SLATE_EVENT(FOnCommonUITreeGraphZoom, OnZoom)
		SLATE_EVENT(FOnCommonUITreeGraphPan, OnPanned)
	SLATE_END_ARGS()

	SCommonUITreeGraphCanvas();

	void Construct(const FArguments& InArgs);

	/** Replaces the snapshot; null paints an empty canvas. */
	void SetState(TSharedPtr<const FCommonUITreeGraphCanvasState> InState);

	/** Subtitle per Visible entry, formatted once here rather than on every pulse repaint. */
	static TArray<FString> BuildSubtitles(const FCommonUITreeGraph& Graph, const FCommonUITreeGraphVisible& Visible, const FCommonUITreeGraphPrefs& Prefs);

	/** Swatch colors, shared with the legend. */
	static FLinearColor GetStateColor(ECommonUITreeGraphNodeState State, ECommonUITreeGraphColorRole Role);
	static const FLinearColor FocusRingColor;
	static const FLinearColor ActiveRootRingColor;

protected:
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;
	virtual TOptional<EMouseCursor::Type> GetCursor() const override;

private:
	/** Body, selected body and pulse ring for one state. */
	struct FStateBrushSet
	{
		explicit FStateBrushSet(ECommonUITreeGraphNodeState State);

		FSlateRoundedBoxBrush Body;
		FSlateRoundedBoxBrush SelectedBody;
		FSlateRoundedBoxBrush Pulse;
		/** Palette colors parsed once; PaintNode runs per node per frame. */
		FLinearColor Stroke;
		FLinearColor Fill;
		FLinearColor Text;
	};

	/** Fires the click delegate for whatever sits under a canvas-local point. */
	void ResolveClick(const FVector2f& LocalPoint) const;

	void PaintBackground(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 LayerId) const;
	void PaintConnectors(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FBox2f& LocalClip) const;
	/** The three label fonts, resolved once per paint rather than per node. */
	struct FNodeFonts
	{
		FSlateFontInfo Name;
		FSlateFontInfo Subtitle;
		FSlateFontInfo Caption;
	};

	void PaintNode(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FCommonUITreeGraphVisible::FEntry& Entry, const FString& Subtitle, const FNodeFonts& Fonts, const FSlateFontMeasure& FontMeasure) const;

	TSharedPtr<const FCommonUITreeGraphCanvasState> State;

	FOnCommonUITreeGraphSlot OnNodeClicked;
	FOnCommonUITreeGraphSlot OnChevronClicked;
	FSimpleDelegate OnBackgroundClicked;
	FOnCommonUITreeGraphZoom OnZoom;
	FOnCommonUITreeGraphPan OnPanned;

	/** Indexed by ECommonUITreeGraphNodeState. */
	TArray<FStateBrushSet> StateBrushes;
	FSlateRoundedBoxBrush StripeBrush;
	FSlateRoundedBoxBrush FocusRingBrush;
	FSlateRoundedBoxBrush ActiveRootRingBrush;

	FKey PanButton;
	FVector2f PanStartLocal = FVector2f::ZeroVector;
	FVector2f LastPanLocal = FVector2f::ZeroVector;
	bool bIsPanning = false;
	/** Set once a press has moved past the slop; the release is then not a click. */
	bool bDidPan = false;
};
