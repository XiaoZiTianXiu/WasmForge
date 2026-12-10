// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"
#include "DoodleSlateEraseMask.h"
#include "DoodleSlateSceneDrawParams.h"
#include "Geometry/DoodleGeoScene.h"
#include "Input/DoodleSlateStylusStrokeProcessor.h"
#include "SDoodleSlateCanvas.h"
#include "Tools/DoodleSlateTool.h"
#include "Tools/DoodleSlateToolContext.h"

namespace UE::Doodle
{

class FSlateCanvasDrawerBase;

/** Slate elements scene data to draw the scene */
struct FSlateSceneInstance
{
	/** Drawer for the geometry scene */
	TSharedPtr<FSlateCanvasDrawerBase> CanvasDrawer;

	/** Copy of the source scene with view transform applied */
	FDoodleScene ViewScene;

	/** All the geometry primitives to draw */
	FGeometryPrimitives GeometryPrimitives;

	/**
	 * Generated geometry scene containing the triangles and vertices.
	 * Immutable so that it can be safely shared with the canvas drawer.
	 */
	TSharedRef<const FGeometryScene> GeometryScene = MakeShared<FGeometryScene>();

	/** Places the primitives of the geometry scene, updated without rebuilding the geometry when only the scene transforms change */
	FGeometryScenePlacement GeometryPlacement;

	/** Caches the geometry scene primitives to skip geometry building on primitives that have not changed. */
	FGeometryCache GeometryCache;

	/** Immutable erase data of the geometry scene, shared with the canvas drawer */
	TSharedRef<const FGeometrySceneErase> GeometryErase = MakeShared<FGeometrySceneErase>();

	/** Erase change id of the scene the erase data was built from */
	TOptional<FGuid> EraseChangeId;

	/** Transform the last geometry was built through, or unset if not yet built */
	TOptional<FViewTransform> GeometryTransform;

	/** Last draw parameters used for this instance. Used to determine whether the view point of the scene has changed. */
	FSlateSceneDrawParams DrawParams;

	/** Geometry change id of the scene the geometry was built from. Used to determine whether the geometry of the scene has changed. */
	TOptional<FGuid> GeometryChangeId;

	/** Transform change id of the scene the geometry was placed from */
	mutable TOptional<FGuid> TransformChangeId;

	/** Indices of the selected primitives in the geometry scene */
	TArray<int32> SelectedPrimitives;

	/** Bounding box of the selection in the space the geometry is placed in, or invalid if there is no selection */
	FBox2f SelectionBoundingBox;
};

/** Holds a canvas scene and the instance and drawer to it */
struct FSlateCanvasSceneEntry
{
	/** The canvas scene at the last refresh */
	FSlateCanvasScene CanvasScene;

	/** Slate elements and cached geometry for the scene */
	FSlateSceneInstance Instance;

	/** Whether the scene was active in the last refresh. */
	bool bActive = false;

	/** Whether the scene was drawn in the last paint */
	bool bDrawn = false;

	/** Whether the erase mask was last handed to the scene's drawer */
	bool bHasEraseMask = false;
};

/** Implementation of the SSlateCanvas */
class SSlateCanvasImpl : public SSlateCanvas, public ISlateToolContextCanvas
{
public:
	using Super = SSlateCanvas;

	SSlateCanvasImpl();
	virtual ~SSlateCanvasImpl() override;

	//~ Begin SSlateCanvas
	virtual void Construct(const FArguments& InArgs) override;
	virtual bool IsCinematicMode() const override
	{
		return bCinematicMode;
	}
	virtual void SetCinematicMode(bool bInCinematicMode) override;
	virtual void SetCurrentTool(FSlateTool&& InTool) override;
	virtual void SetToolBrushStyle(FBrushStyle InBrushStyle) override;
	virtual void RemoveSelectedPrimitives() override;
	virtual void RefreshScenes() override;
	virtual void ResetDrawOrder() override;
	//~ End SSlateCanvas

	//~ Begin ISlateToolContextCanvas
	virtual FDoodleScene& GetPreviewScene() override;
	virtual FPrimitiveDesc CreatePrimitiveDesc() override;
	virtual FBrushStyle GetBrushStyle() const override;
	virtual void ModifyScenes(FText InDescription, TFunctionRef<bool(FDoodleScene&)> InFunc) override;
	virtual const TSet<FGuid>& GetSelectedPrimitives() const override;
	virtual void SetSelectedPrimitives(TSet<FGuid> InPrimitiveIds) override;
	virtual uint32 GetSelectionChangeCount() const override;
	virtual FBox2f GetSelectionBox() const override;
	virtual void ForEachPrimitiveOverlapping(const FBox2f& InLocalBox, TFunctionRef<bool(const FGuid&)> InFunc, const FGeometryOverlapOptions& InOptions) const override;
	virtual FViewTransform GetViewTransform() const override;
	virtual void BeginMoveSelection() override;
	virtual void EndMoveSelection() override;
	virtual void UpdateEraseMaskPath(int32 InFirstChangedPoint, TConstArrayView<FVector2f> InPoints, TConstArrayView<float> InRadii, const FEraserStyle& InStyle) override;
	virtual void ClearEraseMask() override;
	//~ End ISlateToolContextCanvas

protected:
	//~ Begin SWidget
	virtual void Tick(const FGeometry& InAllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual int32 OnPaint(const FPaintArgs& InArgs, const FGeometry& InAllottedGeometry, const FSlateRect& InCullingRect, FSlateWindowElementList& OutDrawElements, int32 InLayerId, const FWidgetStyle& InWidgetStyle, bool bInParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float InLayoutScaleMultiplier) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void OnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& InCaptureLostEvent) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& InGeometry, const FPointerEvent& InCursorEvent) const override;
	//~ End SWidget

private:
	friend class FStylusStrokeProcessor;

	/** Returns true if a given mouse event should be considered by this widget */
	bool ShouldProcessMouseEvent(const FPointerEvent& InMouseEvent) const;

	/** Returns true if the current tool is active and driving the given mouse event */
	bool IsToolDriving(const FPointerEvent& InMouseEvent) const;

	/** Commits the active tool with an already built context, for finishing a stroke without a pointer event */
	void FinishStroke(const FSlateToolContext& InContext);

	/** Updates the last known cursor position from the given pointer event */
	void UpdateCursorPosition(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent);

	/** Whether the pointer the cursor position comes from is over the canvas, or captured by it */
	bool IsCursorOnCanvas() const;

	/** Hides the OS cursor while the canvas captures a touch pointer of the mouse's user, and shows it again after */
	void UpdateOSCursorVisibility();

	/** Gets the size mode for drawing the canvas into the viewport space */
	ESizeMode GetSizeMode() const;

	/** Gets the view box of the canvas */
	FViewBox GetViewBox() const;

	/** Returns the area that the view box is placed in, in the geometry's local space */
	FViewport MakeViewport(const FGeometry& InGeometry) const;

	/** Transform mapping the view box of the scene the canvas draws into the given geometry's local space */
	FViewTransform MakeViewTransform(const FGeometry& InGeometry) const;

	/** Makes the context for the draw tools with no interaction point, e.g. to end a tool outside of a mouse event */
	FSlateToolContext MakeToolContext();

	/** Makes the context for the draw tools from the given pointer event */
	FSlateToolContext MakeToolContext(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent);

	/** Makes the arguments the current tool paints itself from */
	FSlateToolPaintArgs MakeToolPaintArgs(const FGeometry& InAllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 InLayerId) const;

	/** Returns the scene draw params based on the given geometry and culling rect. */
	FSlateSceneDrawParams MakeDrawParams(const FGeometry& InGeometry, const FSlateRect& InCullingRect) const;

	/** Updates how the erase mask's path maps to the pixels of the output, if that changed */
	void PlaceEraseMask(const FGeometry& InAllottedGeometry, const FSlateSceneDrawParams& InDrawParams) const;

	/** Resets the preview primitives data */
	void ResetPreviewScene();

	/** Delegate to visit the scenes this widget shows */
	TDelegate<void(TFunctionRef<void(const FSlateCanvasScene&)>)> VisitScenesDelegate;

	/** Called when modifying the scenes */
	TDelegate<void(FText, TFunctionRef<bool(FDoodleScene&)>)> OnModifyScenes;

	/** Desired size of the canvas */
	TAttribute<FVector2f> DesiredSize;

	/** Size mode of the canvas */
	TAttribute<ESizeMode> SizeMode;

	/** Space the points of every scene shown are in */
	TAttribute<FViewBox> ViewBoxAttribute;

	/** The rect of the canvas that the view box is placed in. If it is unset, the view box uses the whole canvas. */
	TAttribute<TOptional<FViewRect>> ViewRect;

	/** Color of the selection outline */
	TAttribute<FLinearColor> SelectionColor;

	/** True if the canvas keeps a cached copy of its drawings between paints */
	bool bCacheScene = true;

	/** The latest tool that was set */
	FSlateTool CurrentTool;

	/** Every scene the canvas shows, in paint order. Mutated while painting, which is when the geometry is built. */
	mutable TArray<FSlateCanvasSceneEntry> SceneEntries;

	/** Temporary scene to draw the primitives from the active tool until commit, where they're moved to the actual scene data */
	FDoodleScene PreviewScene;

	/** Contains the data to draw the preview scene (cached geometry, etc.) */
	mutable FSlateSceneInstance PreviewInstance;

	/** Hides parts of the active scenes when they are drawn. It is shared with their drawers and used only on the render thread. */
	TSharedPtr<FSlateEraseMask> EraseMask;

	/** How the erase mask's path maps to the pixels of the output, as last handed to it */
	mutable TOptional<FSlateEraseMaskPlacement> EraseMaskPlacement;

	/** Brush properties to use (size, color, etc.) */
	FBrushStyle BrushStyle;

	/** Ids of the currently selected primitives, rendered with a selection outline. */
	TSet<FGuid> SelectedIds;

	/** Number of times SelectedIds was replaced */
	uint32 SelectionChangeCount = 0;

	/** Last known cursor position in this widget's local space, handed to the tool when it paints */
	FVector2f CursorPosition = FVector2f::ZeroVector;

	/** User the cursor position was last taken from */
	uint32 CursorPositionUserIndex = 0;

	/** Pointer the cursor position was last taken from */
	uint32 CursorPositionPointerIndex = 0;

	/** True if the engine was throttled at the last tick */
	bool bThrottled = false;

	/** True while the canvas hides the OS cursor */
	bool bOSCursorHidden = false;

	/** Binding to the Slate pre-tick until the stylus is first registered */
	FDelegateHandle StylusRegistrationHandle;

	/** Delegate called when selections start being moved */
	FSimpleDelegate OnBeginMoveSelection;

	/** Delegate called when selection movement has ended*/
	FSimpleDelegate OnEndMoveSelection;

	/**
	 * Sets whether we're in 'cinematic' mode (e.g. during a capture).
	 * This disables painting the tool, and selection outline.
	 */
	bool bCinematicMode = false;

	/** Draw-order counter incremented when drawing a primitive */
	uint32 CurrentDrawOrder = 0;

	/** Drives the tool from the stylus */
	FStylusStrokeProcessor StylusProcessor;
};

} // UE::Doodle
