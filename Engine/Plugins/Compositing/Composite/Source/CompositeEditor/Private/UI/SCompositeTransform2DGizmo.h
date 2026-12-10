// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Passes/CompositeTransform2D.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/SCompoundWidget.h"

class FCompositeTransform2DEditSession;
class IAssetViewport;
class SCanvas;
class UCompositePassTransform2D;

/**
 * Screen-space viewport overlay gizmo for the Transform 2D pass. Shown on the active level viewport while a
 * single Transform 2D pass is selected in the composite panel and its composite camera is being piloted.
 *
 * Controls:
 *  - Center node: drag to translate; double-click resets the whole transform.
 *  - Crosshair arms: drag to translate along one axis (Shift snaps to increments).
 *  - Scale box: drag the interior/corners to scale uniformly from center; the left/right and top/bottom edges
 *    scale a single axis (Shift snaps); double-click resets scale.
 *  - Rotation ball (above center): drag to rotate about the pivot (Shift snaps); double-click resets rotation.
 *  - Frame corners: scale from the opposite corner (Alt = from center, Ctrl = rotate).
 *  - Frame edges: drag to crop; Shift feathers the edge (softness), and a right-click during a softness drag
 *    cycles the feather falloff shape.
 *  - Flip buttons (top-right): mirror horizontally / vertically.
 *  - Help "?" button (below the flip buttons): hover for an extended tool-tip listing all tools and shortcuts.
 *  - Ctrl-drag in empty space translates; Ctrl-click passes through to viewport selection (remapped through the
 *    pass's transform when the pass drives the Main Render layer, so picks land on the warped pixels).
 *
 * The frame math mirrors the inverse of the sampling transform in CompositeTransform2D.usf. Output
 * UVs are mapped onto the letterboxed image rect (see GetImageRect) rather than the full viewport
 * widget, so the outline tracks the displayed image when the composite camera constrains its aspect
 * ratio (black bars) and the viewport is resized.
 */
class SCompositeTransform2DGizmo : public SCompoundWidget
{
public:
	/** Gizmo handle identifiers. Corner order matches GetCornerInputUV. */
	enum class EHandle : uint8
	{
		/** Top-left frame corner for scaling or rotation. */
		TopLeft = 0,
		/** Top-right frame corner for scaling or rotation. */
		TopRight,
		/** Bottom-right frame corner for scaling or rotation. */
		BottomRight,
		/** Bottom-left frame corner for scaling or rotation. */
		BottomLeft,
		/** Top frame edge for crop or feather adjustments. */
		EdgeTop,
		/** Right frame edge for crop or feather adjustments. */
		EdgeRight,
		/** Bottom frame edge for crop or feather adjustments. */
		EdgeBottom,
		/** Left frame edge for crop or feather adjustments. */
		EdgeLeft,
		/** Center translation handle. */
		Center,
		/** Rotation handle above the frame. */
		Rotation,
		/** Center box for uniform scaling; also hosts crosshair-arm hit testing. */
		CenterScale,
		/** Crosshair arm for translation along the frame's local X axis. */
		CrosshairX,
		/** Crosshair arm for translation along the frame's local Y axis. */
		CrosshairY,
		/** Left/right box edge for X-axis scaling from the image center. */
		BoxScaleX,
		/** Top/bottom box edge for Y-axis scaling from the image center. */
		BoxScaleY,
	};

	/** Number of handle identifiers used to size per-handle storage. */
	static constexpr int32 NumHandles = 15;

	/** True for the four corner (scale) handles. */
	static bool IsCornerHandle(EHandle InHandle) { return InHandle <= EHandle::BottomLeft; }

	/** True for the four edge-midpoint (crop softness) handles. */
	static bool IsEdgeHandle(EHandle InHandle) { return InHandle >= EHandle::EdgeTop && InHandle <= EHandle::EdgeLeft; }

	/** True for the two crosshair-arm (axis-constrained translate) handles. */
	static bool IsCrosshairHandle(EHandle InHandle) { return InHandle == EHandle::CrosshairX || InHandle == EHandle::CrosshairY; }

	/** True for the two box-edge (axis-constrained scale-from-center) handles. */
	static bool IsBoxScaleHandle(EHandle InHandle) { return InHandle == EHandle::BoxScaleX || InHandle == EHandle::BoxScaleY; }

	SLATE_BEGIN_ARGS(SCompositeTransform2DGizmo) { }
	SLATE_END_ARGS()

	/** Build the overlay and its controls for the specified transform pass. */
	void Construct(const FArguments& InArgs, UCompositePassTransform2D* InPass);

	/** Shows the gizmo for the given pass on the active level viewport, replacing any existing gizmo. No-op if it is already shown for that pass. */
	static void ShowForPass(UCompositePassTransform2D* InPass);

	/** Removes the gizmo overlay from its viewport, if any. */
	static void Hide();

	/** Pass currently displayed by the active gizmo, or nullptr. */
	static UCompositePassTransform2D* GetActivePass();

	//~ Begin SWidget interface
	/** Refresh overlay geometry, visibility, and modifier-dependent interaction state. */
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** Draw the transformed frame, crop and feather guides, and interaction feedback. */
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	/** Begin a modifier-driven interaction from empty viewport space, including grab-anywhere translation. */
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

	/** Update the pending or active empty-space drag from pointer movement. */
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

	/** Complete an empty-space drag or forward a pending Ctrl-click to viewport selection. */
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

	/** Finalize the current interaction when the overlay loses mouse capture. */
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

	/** Choose the cursor for the current pointer position and interaction mode. */
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;
	//~ End SWidget interface

	/**
	 * Begins a drag on the given handle; captures the mouse to the handle widget. Called by handle widgets.
	 * bInForceCenterScale forces a corner drag into a uniform, center-anchored scale that ignores the held
	 * modifiers — used by the empty-space Ctrl+Shift gesture, where Ctrl would otherwise mean corner-rotate.
	 */
	FReply OnHandleDragStarted(EHandle InHandle, const FPointerEvent& InMouseEvent, const TSharedRef<SWidget>& InHandleWidget, bool bInForceCenterScale = false);

	/** Updates the active drag from the current mouse position. Called by handle widgets. */
	void OnHandleDragged(const FPointerEvent& InMouseEvent);

	/** Ends the active drag and closes the transaction. Called by handle widgets. */
	void OnHandleDragEnded();

	/** Cursor reply for the current mode at the given absolute screen position (native crosshair / hidden / unhandled). Called by handle widgets. */
	FCursorReply QueryCursorReply(const FVector2f& InAbsolutePos) const;

	/** Mirrors the pass on the horizontal (true) or vertical (false) axis. Called by the flip-button widgets and reused for the details-panel actions. */
	void ToggleFlip(bool bInHorizontal);

	/** True when the pass is currently mirrored on the given axis (negative manual scale in Manual mode). Drives the flip button's active highlight. */
	bool IsAxisFlipped(bool bInHorizontal) const;

	/** Resets translation to zero, manual scale to identity (fullscreen) and rotation to zero. Called on center-handle double-click. */
	void ResetTransform();

	/** Resets rotation to zero, leaving translation and scale untouched. Called on rotation-handle double-click. */
	void ResetRotation();

	/** Resets scale to identity (fullscreen, Manual mode), leaving translation and rotation untouched. Called on center-square double-click. */
	void ResetScale();

	/** Resets one side's crop inset (or its softness when bInSoftness) to zero. Called on edge-handle double-click (Shift = softness). */
	void ResetEdge(EHandle InHandle, bool bInSoftness);

	/** Resets the crop softness on all four edges to zero. Called on edge-handle Ctrl+Shift+double-click. */
	void ResetAllEdgeSoftness();

	/** True while an edge handle is being dragged in a softness (feather) mode — used to latch the handle's softness look during the drag. */
	bool IsActiveEdgeDragSoftness() const;

	/** Advances the crop falloff shape to the next ECompositeCropFalloff. Called by a right-click during a softness drag. */
	void CycleCropFalloff();

	/**
	 * True when edge handles should present in softness mode: latched to the drag mode mid-drag,
	 * otherwise driven live by the Shift modifier. Drives both the handle's arrow look and its
	 * position (which rides the outer feather limit in softness mode, the crop edge otherwise).
	 */
	bool IsEdgeSoftnessMode() const;

	/**
	 * Outer feather-limit UV for an edge handle: the crop edge moved inward by that side's softness.
	 * In softness mode the handle rides this point so it tracks the mouse and denotes the soft width.
	 */
	FVector2f GetEdgeSoftnessLimitUV(EHandle InHandle) const;

	/**
	 * Screen-space rotation of the frame, in radians (clockwise, Y-down), measured from the displayed
	 * top edge. Used to rotate the handle box shapes so they sit square to the (possibly rotated and
	 * aspect-stretched) frame instead of staying axis-aligned. Center/Rotation handles pass 0.
	 */
	float GetScreenRotationAngle(EHandle InHandle) const;

	/**
	 * Draws the rotate-cursor glyph (a circular arrow) centered at InLocalCenter in the given widget geometry.
	 * The rotation handle widget calls this to render itself as an obvious rotate control while idle; on hover
	 * it reverts to the plain circle instead, since the cursor itself becomes the rotate arrow then (see
	 * ComputeCursorState) and two overlapping arrows would read as clutter. Wraps PaintCursorGlyph.
	 */
	void PaintRotationHandleGlyph(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry, const FVector2f& InLocalCenter, float InAngleRad) const;

	/**
	 * True while a rotation drag is live — via the rotation handle, the empty-space Ctrl catcher, or a Ctrl+corner
	 * drag. The rotation handle uses this to light its gold ball (and drop the idle rotate glyph) for the whole
	 * rotation, even when the drag captured the gizmo root rather than the handle widget itself.
	 */
	bool IsRotationActive() const;

	/**
	 * On-screen size (width, height) of the center-scale box: a camera-aspect rectangle whose dimensions
	 * track the frame's displayed scale (so it grows/shrinks with a scale drag). Used to draw the box and
	 * to resolve clicks within the central cluster.
	 */
	FVector2f GetCenterScaleBoxExtent() const;

	/**
	 * Resolves which central-cluster sub-handle an absolute screen position falls on — CrosshairX/Y (the
	 * rotated arms, axis-constrained translate), CenterScale (the box, scale-from-center), or unset. The
	 * single central widget calls this to dispatch clicks, since the arms rotate with the frame and overlap
	 * the box (so axis-aligned canvas slots can't tell them apart). See ResolveCentralClusterHit.
	 */
	TOptional<EHandle> CentralClusterHandleAtAbsolute(const FVector2f& InAbsolutePos) const;

private:
	/** Source-frame UV of each corner handle (input texture space, Y down). */
	static FVector2f GetCornerInputUV(EHandle InHandle);

	/** Component index for an edge handle into the LTRB-packed CropInsets/CropSoftnessPerSide vectors (Left=0, Top=1, Right=2, Bottom=3). */
	static int32 EdgeToLTRBComponent(EHandle InEdge);

	/** Source-frame UV of an edge handle's crop-edge midpoint: that side's inset edge at its transverse center. */
	FVector2f GetCropEdgeMidpointUV(EHandle InEdge) const;

	/** Resolves the central-cluster sub-handle at a local widget position (arm / box / unset), in frame-local space. */
	TOptional<EHandle> ResolveCentralClusterHit(const FVector2f& InLocalPos) const;

	/** Evaluated transform cached for the current paint/input update. */
	const UE::Composite::FTransform2D& GetTransform() const;

	/** Clears the evaluated transform cache; called each Tick and at drag-handler entry. */
	void InvalidateTransformCache() const;

	/** Slot position (top-left corner) for a handle widget, in local widget coordinates. */
	FVector2D GetHandleSlotPosition(EHandle InHandle) const;

	/** Slot size for a handle widget. Corner/edge handles double when they sit on the viewport boundary (mostly clipped offscreen at fullscreen) so the visible part stays grabbable. */
	FVector2D GetHandleSlotSize(EHandle InHandle) const;

	/** Center position for a handle, in local widget coordinates. */
	FVector2f GetHandleCenter(EHandle InHandle) const;

	/** Center (local widget coords) of a flip toggle button — a stacked pair just outside the frame's top-right corner. */
	FVector2f GetFlipButtonCenter(bool bInHorizontal) const;

	/** Slot position (top-left corner) for a flip toggle button widget, in local widget coordinates. */
	FVector2D GetFlipButtonSlotPosition(bool bInHorizontal) const;

	/** Center (local widget coords) of the help "?" button — one slot below the flip button pair. */
	FVector2f GetHelpButtonCenter() const;

	/** Slot position (top-left corner) for the help "?" button widget, in local widget coordinates. */
	FVector2D GetHelpButtonSlotPosition() const;

	/** Notify through the active edit session and invalidate evaluated geometry. */
	void NotifyPropertyChanged(const FName& InPropertyName);

	/** Run a discrete command with the same transaction/notification/keying path as a drag. */
	void ApplyEdit(const FText& Description,
		TFunctionRef<void(UCompositePassTransform2D&, FCompositeTransform2DEditSession&)> Edit);

	/** Replays a Ctrl-click as the viewport's normal selection (hit-proxy → ProcessClick), so an empty-space Ctrl-click selects/deselects instead of being consumed as a transform. */
	void ForwardCtrlClickToViewport();

	/** Local widget size, guarded against zero. */
	FVector2f GetLocalSize() const;

	/**
	 * True when the gizmo's viewport is actively piloting (camera-locked to) the pass's CompositeActor.
	 * The overlay's frame math only matches the displayed image when looking through the composite
	 * camera, so the gizmo is hidden unless that camera is being piloted.
	 */
	bool IsCompositeCameraPiloted() const;

	/**
	 * The displayed image's rectangle within the viewport widget, in local widget coordinates.
	 * When the composite camera constrains its aspect ratio the image is letterboxed/pillarboxed
	 * (centered, with black bars); this returns that inner rect. Falls back to the full widget rect
	 * when there's no constrained camera. Output UV (0..1) maps linearly across this rect.
	 */
	FSlateRect GetImageRect() const;

	/** Maps an output viewport UV (0..1) to a local widget pixel position within the letterboxed image rect. */
	FVector2f OutputUVToLocal(const FVector2f& InOutputUV) const;

	/** Maps a local widget pixel position to output viewport UV (0..1) relative to the letterboxed image rect. */
	FVector2f LocalToOutputUV(const FVector2f& InLocalPos) const;

	/**
	 * Cursor mode per interaction. Scale / rotate / corner-rotate have no faithful native EMouseCursor
	 * (rotation in particular borrowed the hand cursor), so for those the OS cursor is hidden (OnCursorQuery
	 * returns EMouseCursor::None) and a vector glyph is drawn at the pointer in OnPaint. Translate uses the
	 * native crosshair. Edge (crop/softness) handles keep their native resize cursors. See CursorReplyForGlyph.
	 */
	enum class ECursorGlyph : uint8
	{
		None,         // No mode active: show the default OS cursor.
		Translate,    // Native CardinalCross 4-way move cursor (center / Ctrl translate-anywhere) — not drawn; see CursorReplyForGlyph.
		Scale,        // Drawn double-headed arrow, oriented along the corner's diagonal (corner-handle scale).
		ScaleNative,  // Native horizontal resize cursor for the open-space Ctrl+Shift scale — not drawn (the oriented glyph doesn't read without a corner).
		ScaleAxisX,   // Native horizontal resize cursor for the left/right box-edge X-scale strut.
		ScaleAxisY,   // Native vertical resize cursor for the top/bottom box-edge Y-scale strut.
		ScaleDiagNWSE,// Native NW-SE diagonal resize cursor (corner scale, when the corner reads as a \ diagonal).
		ScaleDiagNESW,// Native NE-SW diagonal resize cursor (corner scale, when the corner reads as a / diagonal).
		Rotate,       // Circular arrow (rotation handle / chord rotate).
		CornerRotate, // Bidirectional arc hugging a corner, oriented radially outward from the pivot.
	};

	/** A cursor glyph plus the screen angle (radians) it should be rotated to. */
	struct FCursorGlyphState
	{
		ECursorGlyph Glyph = ECursorGlyph::None;
		float Angle = 0.0f;
	};

	/** Which custom cursor (if any) the current mode/hover/modifier state calls for at the given local mouse position. */
	FCursorGlyphState ComputeCursorState(const FVector2f& InMouseLocal) const;

	/** Topmost handle whose slot rect contains the given local position, mirroring the canvas hit areas; unset if none. */
	TOptional<EHandle> HandleAtLocal(const FVector2f& InLocalPos) const;

	/** Draws a cursor glyph (dark halo + white core) centered at InCenter, rotated by InAngleRad, in local widget space. */
	void PaintCursorGlyph(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry, const FVector2f& InCenter, ECursorGlyph InGlyph, float InAngleRad) const;

	/** True for the modes drawn as custom vector glyphs (scale / rotate / corner-rotate). Translate uses the native crosshair instead. */
	static bool IsDrawnGlyph(ECursorGlyph InGlyph) { return InGlyph == ECursorGlyph::Scale || InGlyph == ECursorGlyph::Rotate || InGlyph == ECursorGlyph::CornerRotate; }

	/** Cursor reply for a glyph: native crosshair for translate, hidden (None) for the drawn glyphs so the painted glyph shows, Unhandled for None. */
	FCursorReply CursorReplyForGlyph(ECursorGlyph InGlyph) const;

	/** Local widget position of the rotation/scale pivot ( (Pivot, 1-PivotY) + translation, mapped to the image rect ). */
	FVector2f GetPivotLocalPos() const;

	/** Draws a crosshair (ring + cross) at the pivot, at the given opacity. Used while the pivot is being adjusted. */
	void PaintPivotCrosshair(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry, float InOpacity) const;

	/**
	 * Draws the whole white-gizmo central cluster — the scale box, the crosshair arms, the rotation stick and
	 * the center node — in two passes: every dark halo on InHaloLayer, every white/highlight core on InCoreLayer.
	 * Drawing them together (rather than as separate widgets) lets white always win where lines cross (a "max"
	 * of the two), and lets the box/arms share one consistent line weight and clean square-capped corners.
	 */
	void PaintCentralCluster(FSlateWindowElementList& OutDrawElements, int32 InHaloLayer, int32 InCoreLayer, const FGeometry& AllottedGeometry) const;

	/** Per-axis outer reach of the crosshair arms: the box half-extent plus a fixed margin, so the arms inherit the camera aspect. */
	FVector2f GetCrosshairArmOuter() const;

	/** Draws a small dark rounded readout box with white text (matching the editor transform gizmos), centered at the given local position. */
	void PaintReadout(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry, const FString& InText, const FVector2f& InAnchorCenter) const;

	/** Draws the engine-style drag guide: a yellow dot at the drag-start point and a dashed line from it to the cursor. */
	void PaintDragGuide(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry, const FVector2f& InStart, const FVector2f& InCurrent) const;

	/** Draws a shaded delta arc from the rotation pivot spanning the swept angle (the engine rotate-gizmo arc), instead of the dot/line guide. */
	void PaintRotationArc(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry, const FVector2f& InPivot, float InRadius, float InStartAngle, float InSweep) const;

	/** The frame's on-screen scale relative to fullscreen identity (1.0 at reset); used to size the box and to scale line weight with zoom. */
	float GetFrameScaleFactor() const;

private:
	/** Pass being manipulated. */
	TWeakObjectPtr<UCompositePassTransform2D> Pass;

	/** Viewport this gizmo overlays; used to query whether the composite camera is being piloted. */
	TWeakPtr<IAssetViewport> OwnerViewport;

	/** Canvas holding the handle widgets. */
	TSharedPtr<SCanvas> Canvas;

	/** Handle currently being dragged, unset when idle. */
	TOptional<EHandle> ActiveHandle;

	/** Transaction, property finalization, and auto-key for the active drag. */
	TUniquePtr<FCompositeTransform2DEditSession> DragEdit;

	/** Capture owned by this interaction (including a pending Ctrl-click), released on teardown. */
	TWeakPtr<SWidget> CaptureWidget;
	uint32 CaptureUserIndex = 0;
	uint32 CapturePointerIndex = 0;

	/** Mouse position at drag start, in local widget coordinates. */
	FVector2f DragStartLocalPos = FVector2f::ZeroVector;

	/** A Ctrl+LMB press in open space is captured but pending: it becomes a transform once dragged past a threshold, or a pass-through Ctrl-click (viewport selection) if released first. */
	bool bCatcherPending = false;

	/** Local widget position of the pending Ctrl+LMB press (for the drag threshold). */
	FVector2f CatcherDownLocal = FVector2f::ZeroVector;

	/** Translation property value at drag start. */
	FVector2f DragStartTranslation = FVector2f::ZeroVector;

	/** Manual scale at drag start (uniform value splatted when the uniform toggle is on). */
	FVector2f DragStartManualScale = FVector2f::One();

	/** Signed screen-space projection (mouse-to-center, along the scaled axis) at drag start for a box-edge axis scale. */
	float DragStartAxisScaleProj = 0.0f;

	/** Screen-space scale axis direction captured at box-edge drag start. Held fixed for the whole drag — recomputing it live would flip when the frame mirrors through zero scale, causing the scale to oscillate. */
	FVector2f DragStartAxisScaleDir = FVector2f(1.0f, 0.0f);

	/** Image-center screen position captured at box-edge drag start (the scale anchor), held fixed for the whole drag. */
	FVector2f DragStartAxisScaleCenter = FVector2f::ZeroVector;

	/** Last snapped step count along the dragged crosshair axis (Shift translate), for the on-screen increment readout. */
	int32 DragLastSnapIncrements = 0;

	/** Grab position in pre-scale frame space at drag start. */
	FVector2f DragStartFrameSpacePos = FVector2f::ZeroVector;

	/** Scale anchor in pre-scale frame space at drag start: the opposite corner by default, the image center when Alt is held. */
	FVector2f DragAnchorFrameSpacePos = FVector2f::ZeroVector;

	/** True while a corner handle is dragged with Ctrl held: the corner rotates the frame around the pivot instead of scaling. Latched at drag start. */
	bool bCornerRotate = false;

	/** True while the active drag is the empty-space Ctrl+Shift gesture: a uniform, center-anchored scale that ignores held modifiers. Latched at drag start. */
	bool bCatcherCenterScale = false;

	/** Rotation property value at drag start, degrees. */
	float DragStartRotation = 0.0f;

	/** Screen angle (radians) from the pivot to the mouse, updated each move to accumulate across the +-180 wrap. */
	float DragLastScreenAngle = 0.0f;

	/** Screen angle (radians) from the pivot to the mouse captured at rotation drag start; the fixed start of the on-screen delta arc. */
	float DragStartScreenAngle = 0.0f;

	/** Total accumulated rotation delta (radians) since drag start. */
	float DragAccumulatedAngle = 0.0f;

	/** Pivot position in local widget coordinates at drag start (the rotation drag's fixed point). */
	FVector2f DragPivotLocalPos = FVector2f::ZeroVector;

	/** Edge-handle drag modes, latched from modifiers at drag start. */
	enum class EEdgeDragMode : uint8
	{
		CropSide,         // Plain drag: crop the grabbed side.
		CropAllSides,     // Alt: crop all four sides uniformly.
		SoftnessSide,     // Shift: feather the grabbed side.
		SoftnessAllSides, // Ctrl: feather all four sides uniformly.
	};
	EEdgeDragMode EdgeDragMode = EEdgeDragMode::CropSide;

	/** Single source of truth for the edge-handle drag mode from modifiers (used at drag start and on rebaseline). */
	static EEdgeDragMode EdgeModeFromModifiers(bool bShift, bool bCtrl, bool bAlt);

	/** Empty-space (Ctrl-catcher) gesture, resolved from modifiers. Ctrl is mandatory to arm the catcher. */
	enum class ECatcherGesture : uint8 { Translate, CenterScale, Rotate };

	/** Maps the catcher modifiers to a gesture; the single source the click dispatch and the cursor preview both use. */
	static ECatcherGesture ResolveCatcherGesture(bool bShift, bool bAlt);

	/** Crop insets at drag start (X=Left, Y=Top, Z=Right, W=Bottom). */
	FVector4f DragStartCropInsets = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);

	/** Softness-per-side at drag start; baseline for SoftnessSide/AllSides modes. */
	FVector4f DragStartCropSoftness = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);

	/** Mouse inset (inward frame fraction for the grabbed edge) captured at drag start / rebaseline; crop dragging is a delta from this so it doesn't jump after a softness excursion. */
	float DragStartEdgeMouseInset = 0.0f;

	/** Last-seen Shift state during a corner/edge drag; a change rebaselines the drag so modifiers act live. */
	bool bDragShiftActive = false;

	/** Last-seen Ctrl state during a corner/edge drag; a change rebaselines the drag. */
	bool bDragCtrlActive = false;

	/** Last-seen Alt state during a corner/edge drag; a change rebaselines the drag (Alt = scale-from-center on corners / crop-all-sides on edges). */
	bool bDragAltActive = false;

	/** Re-captures drag-start baselines (scale/crop/anchor) at the current mouse pos; called when a modifier toggles mid-drag so the mode change has no visual pop. */
	void RebaselineActiveDrag(const FVector2f& InLocalPos, bool bShiftDown, bool bCtrlDown, bool bAltDown);

	/** Inward inset (frame UV fraction) implied by a local-space mouse position for the given edge handle. */
	float EdgeMouseInset(EHandle InEdge, const FVector2f& InLocalPos) const;

	/** True when a center/catcher translate locks to a single axis (Shift), chosen by dominant motion. */
	bool bTranslateAxisLock = false;

	/** Locked translate axis: INDEX_NONE undecided, 0 = X, 1 = Y. */
	int32 TranslateLockedAxis = INDEX_NONE;

	/** True once a softness drag has cycled the crop falloff via right-click; gates showing the falloff name in the drag readout. Reset each drag start. */
	bool bFalloffCycledThisDrag = false;

	/** Last-seen Shift modifier state, tracked in Tick so the edge handles can repaint when it toggles (Shift = softness look). */
	bool bLastShiftDown = false;

	/** Pivot value last seen in Tick; a change flashes the pivot crosshair on. */
	FVector2f LastPivot = FVector2f(0.5f, 0.5f);

	/** Seconds remaining to show the pivot crosshair after the pivot last changed (fades out, so it appears while adjusting Pivot). */
	float PivotCrosshairFade = 0.0f;

	/** Per-frame cache of the pass's evaluated transform; mutable so the const paint/query paths can populate it.
	 *  Invalidated each Tick and at OnHandleDragged entry. */
	mutable TOptional<UE::Composite::FTransform2D> CachedTransform;
};
