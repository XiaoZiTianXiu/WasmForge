// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SABImage.h"
#include "MetaHumanContourData.h"
#include "MetaHumanCurveDragOperations.h"

#define UE_API METAHUMANIMAGEVIEWEREDITOR_API

struct FViewerStatesForFrame
{
	/** Dense points used to draw the curves as lines between the points */
	TMap<FString, TArray<FVector2D>> SplineDensePoints;

	/** Local copy of dense points in Image Space as is original contour data */
	TMap<FString, TArray<FVector2D>> SplineDensePointsImageSpace;

	// This member is only used as advanced comparison tool, when Cvar to show full curve is enabled
	TMap<FString, TArray<FVector2D>> AllDensePointsForSplines;

	/** Local copy of control vertices in widget space for drawing */
	TArray<FControlVertex> ControlVerticesForDraw;

	/** A list of selected points on visible curves */
	TSet<int32> SelectedPointIds;

	/** A list of selected curves. Should match the outliner */
	TSet<FString> SelectedCurveNames;

	/** A curve the mouse is hovering over */
	FString HighlightedCurveName;

	/** A point the mouse is hovering over */
	int32 HighlightedPointID = 0;
};

class STrackerImageViewer
	: public SABImage
{
public:

	SLATE_BEGIN_ARGS(STrackerImageViewer)
		: _ShouldDrawPoints(true)
		, _ShouldDrawCurves(true)
		, _DefaultCurvesColor(FLinearColor::Green)
		, _DefaultPointsColor(FLinearColor::Green)
		, _HighlightedColor(FLinearColor::White)
		, _SelectedColor(FLinearColor::Yellow)
		, _DeactivatedColor(FLinearColor::Gray)
	{}
		SLATE_ATTRIBUTE(const FSlateBrush*, Image)

		/** If the points should be drawn */
		SLATE_ATTRIBUTE(bool, ShouldDrawPoints)

		/** If the curves should be drawn */
		SLATE_ATTRIBUTE(bool, ShouldDrawCurves)

		/** The default color for curves */
		SLATE_ARGUMENT(FLinearColor, DefaultCurvesColor)

		/** The default color for points */
		SLATE_ARGUMENT(FLinearColor, DefaultPointsColor)

		/** The color for highlighted curves and points */
		SLATE_ARGUMENT(FLinearColor, HighlightedColor)

		/** The color for selected curves and points */
		SLATE_ARGUMENT(FLinearColor, SelectedColor)

		/** The color for deactivated curves and points */
		SLATE_ARGUMENT(FLinearColor, DeactivatedColor)

	SLATE_END_ARGS()

	UE_API void Construct(const FArguments& InArgs);

	UE_API virtual FReply OnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	UE_API virtual FReply OnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	UE_API virtual FReply OnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	UE_API virtual FReply OnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	UE_API virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

	virtual bool SupportsKeyboardFocus() const override { return true; }

	UE_API virtual int32 OnPaint(const FPaintArgs& InArgs, const FGeometry& InAllottedGeometry,
		const FSlateRect& InWidgetClippingRect, FSlateWindowElementList& OutDrawElements,
		int32 InLayerId, const FWidgetStyle& InWidgetStyle, bool InParentEnabled) const override;

	/** Returns the size of the underlying tracker image. Used to calculate the correct placement of curves and points in the image being displayed */
	UE_API FVector2D GetTrackerImageSize() const { return TrackerImageSize; }

	/** True if the viewer Data Controller contains data */
	UE_API bool ContainsData() const;

	/** Sets the size of the underlying tracker image. Used to calculate the correct placement of curves and points in the image being displayed */
	UE_API void SetTrackerImageSize(const FIntPoint& InTrackerImageSize);

	/** Set the tracker image screen rect used to place the tracking contours in the correct location on screen. By default this will be the entire widget area */
	UE_API void ResetTrackerImageScreenRect(const FBox2D& InTrackerScreenRect = FBox2D{ ForceInit });

	/** A function connected to a callback in controller when curve selection is changed */
	UE_API void UpdateCurveSelection(bool bClearPointSelection);

	/** Sets the data controller for the current frame */
	UE_API void SetDataControllerForCurrentFrame(TSharedPtr<class FMetaHumanCurveDataController> InShapeAnnotation);

	/** Sets whether or not the points and curves can be edited user interaction */
	UE_API void SetEditCurvesAndPointsEnabled(bool bInCanEdit);

	/** Set the color for curves. This will update the default color */
	UE_API void SetCurvesColor(FLinearColor InColor);

	/** Set the color for points. This will update the default color */
	UE_API void SetPointsColor(FLinearColor InColor);

	/** Set the size for points. This will update the default size */
	UE_API void SetPointsSize(float InSize);

	/** Resets the view to default */
	UE_API virtual void ResetView() override;

	/** Update visual data for points and curves on this widget from underlying contour data */
	UE_API void UpdateDisplayedDataForWidget();

	/** A wrapper around Update point position for CVar */
	UE_API void UpdatePointPositionFullCurve(IConsoleVariable* InVar);

	/** Returns image coordinates for specified screen position */
	UE_API FVector2D GetPointPositionOnImage(const FVector2D& InScreenPosition, bool bUseImageUV = true) const;

	/** Returns a reference to selected points ids stored in the viewport */
	UE_API TSet<int32>& GetViewportSelectedPointIds();

protected:

	/** */
	UE_API bool CanEditCurvesAndPoints() const;

	UE_API FVector2D GetPointPositionOnScreen(const FVector2D& InOriginalPosition, const FBox2D& InUV, const FVector2D& InWidgetSize) const;
	UE_API FLinearColor GetPointColor(const int32 InPointID) const;
	UE_API FLinearColor GetCurveColor(const FString& InCurveName) const;

	/** Returns a curve name and closest position on that curve to mouse pos. OutParam is the closest index on dense spline */
	UE_API TPair<FString, FVector2D> GetClosestInsertionPosition(const FVector2D& InMousePosition, const float InDistanceToCheck) const;

	/** Returns the map of curves with corresponding dense spline point ID within a check distance from mouse */
	UE_API TMap<FString, int32> GetClosestSplinePointOnCurves(const FVector2D& InMousePosition, const float InDistanceToCheck) const;

	UE_API void DrawControlVertices(FSlateWindowElementList& OutDrawElements, int32 InLayerId, const FGeometry& AllottedGeometry) const;
	UE_API void DrawTrackingCurves(FSlateWindowElementList& OutDrawElements, int32 InLayerId, const FGeometry& AllottedGeometry) const;
	UE_API void DrawTrackingCurvesFromAllPoints(FSlateWindowElementList& OutDrawElements, int32 InLayerId, const FGeometry& AllottedGeometry) const;

	UE_API void ResolveHighlightingForMouseMove(const FVector2D& InMousePosition);
	UE_API void ResolveSelectionFromMarquee(const FSlateRect& InSelectionMarquee);
	UE_API void PopulateSelectionListForMouseClick();
	UE_API void AddRemoveKey(const FVector2D& InMousePos, bool bAdd);

	UE_API TArray<FVector2D> GetPointAtPosition(const FVector2D& InScreenPosition) const;
	UE_API bool SetHighlightingFromPoint(const FVector2D& InMousePos);
	UE_API bool SetHighlightingFromCurve(const FVector2D& InMousePos);
	UE_API bool ResolveSelectionForMouseClick(const FPointerEvent& InMouseEvent, const FVector2D& InMousePos);
	UE_API bool SetManipulationStateForMouseClick(const FPointerEvent& InMouseEvent, const FVector2D& InMousePos);

	bool bCanEditPointsAndCurves = true;
	TAttribute<bool> bShouldDrawPoints;
	TAttribute<bool> bShouldDrawCurves;

	FBox2D TrackerImageRect;
	FVector2D TrackerImageSize;

	TOptional<FMetaHumanCurveEditorDelayedDrag> DragOperation;
	TSharedPtr<class FMetaHumanCurveDataController> CurveDataController;
	FViewerStatesForFrame ViewState;

	// Set of default values for visual representation of curves and points

	FLinearColor DefaultCurvesColor;
	FLinearColor DefaultPointsColor;
	FLinearColor HighlightedColor;
	FLinearColor SelectedColor;
	FLinearColor DeactivatedColor;

	const int32 LinesPerCircle = 33;
	float PointSize = 5.f;

	double MouseMoveLastTime = 0;
	double MouseMoveElapsed = 0;
	static constexpr float DistanceToCurveForHighlighting = 5.0;
};

#undef UE_API
