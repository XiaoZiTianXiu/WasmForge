// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SCompositeTransform2DGizmo.h"
#include "CompositeTransform2DEditSession.h"

#include "IAssetViewport.h"
#include "HitProxies.h"
#include "LevelEditor.h"
#include "LevelEditorViewport.h"
#include "SceneView.h"
#include "Modules/ModuleManager.h"
#include "Passes/CompositePassTransform2D.h"
#include "Layers/CompositeLayerMainRender.h"
#include "CompositeActor.h"
#include "Camera/CameraComponent.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/DrawElements.h"
#include "Rendering/RenderingCommon.h"
#include "Textures/SlateShaderResource.h"
#include "Styling/CoreStyle.h"
#include "Styling/AppStyle.h"
#include "Widgets/SCanvas.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SToolTip.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UICommandInfo.h"
#include "LevelViewportActions.h"

#define LOCTEXT_NAMESPACE "CompositeTransform2DGizmo"

namespace
{
	/** Single active gizmo overlay and the viewport hosting it. */
	TSharedPtr<SCompositeTransform2DGizmo> GActiveGizmo;
	TWeakPtr<IAssetViewport> GActiveGizmoViewport;

	constexpr float CornerHandleSize = 11.0f;
	constexpr float DiamondHandleSize = 11.0f;        // Edge "diamond" handles (square rotated 45°), same size as corners.
	constexpr float CenterHandleSize = 32.0f;         // Center translate node hit size (doubled for an easier grab; the crosshair/node mark its position, draw size is unchanged).
	constexpr float CenterNodeDrawSize = 14.0f;       // Drawn size of the center translate node (smaller than its hit slot).
	constexpr float CenterScaleBoxSize = 264.0f;      // Center-scale box: nominal (longer) screen dimension; the shorter side follows the camera aspect.
	constexpr float RotationHandleSize = 16.5f;
	constexpr float RotationHandleDistanceFromCenter = 90.0f;   // Fixed distance from the image center to the rotation handle, local units.
	constexpr float CenterCrosshairArmInner = 30.0f;  // Center crosshair: gap radius around center (clears the node).
	constexpr float CrosshairArmMargin = 35.0f;       // How far each crosshair arm extends past the box edge (so the arms inherit the camera aspect).
	constexpr float CrosshairArmHitThickness = 20.0f; // Grab thickness (full width) of a crosshair arm, frame-local.

	// White-gizmo line weight (box, crosshair, rotation stick): a fixed 1px core inside a 1px dark border each
	// side (halo = core + 2 = 3px). Not scaled with zoom.
	constexpr float GizmoLineCoreThickness = 1.0f;
	constexpr float RotationSnapDegrees = 15.0f;         // Shift-drag snap increment (rotation).
	constexpr float TranslateSnapIncrement = 0.05f;      // Shift-drag snap step for crosshair translate, as a fraction of the image extent along the axis.
	constexpr float ScaleSnapIncrement = 0.1f;           // Shift-drag snap step for box-edge axis scale (10%).
	constexpr float CatcherDragThreshold = 4.0f;         // Pixels of motion before a Ctrl+LMB press in open space becomes a transform drag (vs. a pass-through click).

	constexpr float FlipButtonSize = 27.0f;       // Flip toggle button (square) edge length.
	constexpr float FlipButtonSpacing = 7.5f;     // Vertical gap between the horizontal- and vertical-flip buttons.
	constexpr float FlipButtonEdgePadding = 8.0f; // Gap from the frame's right/top edge to the button chip's near side (distinct from FlipButtonSpacing, which is the inter-button gap).
	constexpr float FlipButtonEdgeInset = 1.5f;   // Multiplier that pushes the chips further inside the frame edge so they don't crowd it.

	// Cursor-still dwell before a handle's hint tool-tip appears. The timer restarts on any cursor movement, so
	// the hint only shows once the cursor has rested this long over the handle — much calmer than Slate's eager
	// global summon (Slate.TooltipSummonDelay, ~0.15s). Enforced per-widget by gating the bound tool-tip text to
	// empty until elapsed (see TooltipDwellElapsed).
	constexpr double GizmoTooltipDelaySeconds = 1.0;

	// Shared gate for the gizmo's delayed hint tool-tips: true once the cursor has held still (within ~1px) on a
	// widget for GizmoTooltipDelaySeconds. Polled every Slate tick while hovered; real movement restarts the
	// dwell. State lives on the caller (mutable, updated each poll) since the level viewport streams move events
	// every frame, so we gate on actual cursor-position change rather than on move events.
	bool TooltipDwellElapsed(double& InOutHoverBeganSeconds, FVector2f& InOutLastCursorPos)
	{
		const double Now = FSlateApplication::Get().GetCurrentTime();
		const FVector2f Cursor(FSlateApplication::Get().GetCursorPos());
		if (InOutHoverBeganSeconds < 0.0 || (Cursor - InOutLastCursorPos).SizeSquared() > 1.0f)
		{
			InOutHoverBeganSeconds = Now;
		}
		InOutLastCursorPos = Cursor;
		return (Now - InOutHoverBeganSeconds) >= GizmoTooltipDelaySeconds;
	}

	/** Short display name for a crop-falloff mode, for the drag readout. */
	const TCHAR* CropFalloffName(ECompositeCropFalloff InFalloff)
	{
		switch (InFalloff)
		{
		case ECompositeCropFalloff::Linear:      return TEXT("Linear");
		case ECompositeCropFalloff::Smooth:      return TEXT("Smooth");
		case ECompositeCropFalloff::Exponential: return TEXT("Exponential");
		case ECompositeCropFalloff::Gaussian:
		default:                                 return TEXT("Gaussian");
		}
	}

	const FLinearColor OutlineColor(1.0f, 0.6f, 0.05f, 0.9f);
	const FLinearColor HandleColor(1.0f, 1.0f, 1.0f, 0.9f);
	const FLinearColor HandleHoveredColor(1.0f, 0.6f, 0.05f, 1.0f);

	// Dark backing drawn under the white drawn-cursor strokes/fills for contrast over bright plates.
	const FLinearColor GlyphHaloColor(0.0f, 0.0f, 0.0f, 0.85f);
	constexpr float GlyphHaloWidth = 2.4f;   // Outward expansion of the filled-arrowhead halo, local px.

	// Edge handles turn blue while Shift is held, signalling a drag now feathers the crop edge instead of moving it.
	const FLinearColor SoftnessColor(0.05f, 0.35f, 1.0f, 0.95f);
	const FLinearColor SoftnessHoveredColor(0.35f, 0.6f, 1.0f, 1.0f);

	float SafeRatio(float Numerator, float Denominator, float Fallback)
	{
		return FMath::Abs(Denominator) > UE_KINDA_SMALL_NUMBER ? Numerator / Denominator : Fallback;
	}

	/** Clamps a scale magnitude into the manual-scale range while preserving its sign (so a mirror/flip survives). */
	float ClampSignedScale(float InValue)
	{
		const float Sign = (InValue < 0.0f) ? -1.0f : 1.0f;
		return Sign * FMath::Clamp(FMath::Abs(InValue), UCompositePassTransform2D::MinManualScale, UCompositePassTransform2D::MaxManualScale);
	}

	/** Square handle widget that forwards drag events to the owning gizmo. */
	class SGizmoHandle : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SGizmoHandle)
			: _HandleSize(CornerHandleSize)
			{ }
			SLATE_ARGUMENT(SCompositeTransform2DGizmo::EHandle, Handle)
			SLATE_ARGUMENT(TWeakPtr<SCompositeTransform2DGizmo>, OwnerGizmo)
			SLATE_ARGUMENT(float, HandleSize)
			SLATE_ARGUMENT(EMouseCursor::Type, DragCursor)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Handle = InArgs._Handle;
			OwnerGizmo = InArgs._OwnerGizmo;
			HandleSize = InArgs._HandleSize;
			SetCursor(InArgs._DragCursor);
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D(HandleSize, HandleSize);
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			// During a drag the softness look latches to the drag mode, so it stays put even if Shift is released.
			const bool bEdge = SCompositeTransform2DGizmo::IsEdgeHandle(Handle);
			bool bSoftnessMode = false;
			if (bEdge)
			{
				if (HasMouseCapture())
				{
					TSharedPtr<SCompositeTransform2DGizmo> Owner = OwnerGizmo.Pin();
					bSoftnessMode = Owner.IsValid() && Owner->IsActiveEdgeDragSoftness();
				}
				else
				{
					bSoftnessMode = FSlateApplication::Get().GetModifierKeys().IsShiftDown();
				}
			}

			// Rotate the whole handle geometry about its center so shapes sit square to the (possibly
			// rotated/aspect-stretched) frame. Edge handles get an extra 45° so the square reads as a
			// diamond that "points" along its drag axis (up/down for top/bottom, left/right for sides).
			float ScreenAngle = 0.0f;
			if (TSharedPtr<SCompositeTransform2DGizmo> Owner = OwnerGizmo.Pin())
			{
				ScreenAngle = Owner->GetScreenRotationAngle(Handle);
			}
			const float DiamondOffset = bEdge ? (UE_PI * 0.25f) : 0.0f;
			const FQuat2D RotationQuat(ScreenAngle + DiamondOffset);
			const FSlateRenderTransform RotationXform(RotationQuat);
			const FGeometry RotatedGeometry = AllottedGeometry.MakeChild(RotationXform);

			// The center-scale box and the center translate node are drawn by the owning gizmo's OnPaint (with
			// the crosshair and stick, in a coordinated two-pass), not here — these widgets are hit-test only.
			if (Handle == SCompositeTransform2DGizmo::EHandle::CenterScale || Handle == SCompositeTransform2DGizmo::EHandle::Center)
			{
				return LayerId;
			}

			// Rotation handle is a circle; corners and edge diamonds are squares (the diamond is just a
			// 45°-rotated square via DiamondOffset above).
			const bool bRotationHandle = (Handle == SCompositeTransform2DGizmo::EHandle::Rotation);
			static const FSlateRoundedBoxBrush OuterCircleBrushRot(FLinearColor::White, RotationHandleSize * 0.5f);
			static const FSlateRoundedBoxBrush InnerCircleBrushRot(FLinearColor::White, (RotationHandleSize - 4.0f) * 0.5f);
			const FSlateBrush* OuterBrush = bRotationHandle ? &OuterCircleBrushRot : FCoreStyle::Get().GetBrush("GenericWhiteBox");
			const FSlateBrush* InnerBrush = bRotationHandle ? &InnerCircleBrushRot : FCoreStyle::Get().GetBrush("GenericWhiteBox");

			// The rotation handle also counts as "hot" whenever a rotation drag is live even if this widget has
			// neither hover nor capture — e.g. the empty-space Ctrl catcher rotate captures the gizmo root, not
			// this handle — so the gold ball lights (and replaces the idle glyph) for the whole rotation.
			bool bRotationActive = false;
			if (bRotationHandle)
			{
				const TSharedPtr<SCompositeTransform2DGizmo> Owner = OwnerGizmo.Pin();
				bRotationActive = Owner.IsValid() && Owner->IsRotationActive();
			}
			const bool bHot = IsHovered() || HasMouseCapture() || bRotationActive;

			const FLinearColor FillColor = bSoftnessMode
				? (bHot ? SoftnessHoveredColor : SoftnessColor)
				: (bHot ? HandleHoveredColor : HandleColor);

			// Soften gizmo: a fading stack of the edge diamond, offset toward the crop source (outward from
			// center), reading as the feather gradient — solid at the feather limit, fading toward the crop edge.
			// The diamond at the handle is 100%, then 50%, then 25% stepping out toward the source.
			if (bEdge && bSoftnessMode)
			{
				float OutwardDeg = -90.0f;   // EdgeTop (outward = up)
				switch (Handle)
				{
				case SCompositeTransform2DGizmo::EHandle::EdgeRight:  OutwardDeg = 0.0f;   break;
				case SCompositeTransform2DGizmo::EHandle::EdgeBottom: OutwardDeg = 90.0f;  break;
				case SCompositeTransform2DGizmo::EHandle::EdgeLeft:   OutwardDeg = 180.0f; break;
				default: break;
				}
				const float OutwardAngle = ScreenAngle + FMath::DegreesToRadians(OutwardDeg);
				const FVector2f Outward(FMath::Cos(OutwardAngle), FMath::Sin(OutwardAngle));
				const FVector2f LocalSize(AllottedGeometry.GetLocalSize());
				const float Spacing = FMath::Min(LocalSize.X, LocalSize.Y) * 0.5f;

				// Drawn faintest-first so the full-opacity diamond at the handle wins on top.
				const float StepMul[3] = { 2.0f, 1.0f, 0.0f };
				const float Opacity[3] = { 0.25f, 0.5f, 1.0f };
				for (int32 Index = 0; Index < 3; ++Index)
				{
					const FVector2f Off = Outward * (Spacing * StepMul[Index]);
					const FGeometry DiamondGeo = AllottedGeometry.MakeChild(
						LocalSize, FSlateLayoutTransform(FVector2D(Off)), RotationXform, FVector2f(0.5f, 0.5f));
					const float Op = Opacity[Index];
					FSlateDrawElement::MakeBox(OutDrawElements, LayerId, DiamondGeo.ToPaintGeometry(),
						OuterBrush, ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, 0.85f * Op));
					FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1,
						DiamondGeo.ToPaintGeometry(DiamondGeo.GetLocalSize() - FVector2D(4.0, 4.0), FSlateLayoutTransform(FVector2D(2.0, 2.0))),
						InnerBrush, ESlateDrawEffect::None, FLinearColor(FillColor.R, FillColor.G, FillColor.B, FillColor.A * Op));
				}
				return LayerId + 1;
			}

			// Idle rotation handle: draw it as the rotate-cursor glyph (a circular arrow) so its purpose is obvious.
			// On hover / drag, fall through to the plain circle instead — the cursor itself becomes the rotate arrow
			// then (see ComputeCursorState / GlyphForHandle), and two overlapping rotate arrows would read as clutter.
			if (bRotationHandle && !bHot)
			{
				if (TSharedPtr<SCompositeTransform2DGizmo> Owner = OwnerGizmo.Pin())
				{
					Owner->PaintRotationHandleGlyph(OutDrawElements, LayerId, AllottedGeometry,
						FVector2f(AllottedGeometry.GetLocalSize()) * 0.5f, /*InAngleRad*/ 0.0f);
				}
				// PaintRotationHandleGlyph draws on LayerId and LayerId + 1.
				return LayerId + 1;
			}

			// Dark backing one pixel larger for contrast against bright plates.
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				LayerId,
				RotatedGeometry.ToPaintGeometry(),
				OuterBrush,
				ESlateDrawEffect::None,
				FLinearColor(0.0f, 0.0f, 0.0f, 0.85f));

			FSlateDrawElement::MakeBox(
				OutDrawElements,
				LayerId + 1,
				RotatedGeometry.ToPaintGeometry(RotatedGeometry.GetLocalSize() - FVector2D(4.0, 4.0), FSlateLayoutTransform(FVector2D(2.0, 2.0))),
				InnerBrush,
				ESlateDrawEffect::None,
				FillColor);

			return LayerId + 1;
		}

		virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			TSharedPtr<SCompositeTransform2DGizmo> Owner = OwnerGizmo.Pin();
			if (Owner && MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				// The center box widget hosts the whole central cluster: resolve the precise sub-handle
				// (a rotated crosshair arm vs. the scale box) before starting the drag.
				if (Handle == SCompositeTransform2DGizmo::EHandle::CenterScale)
				{
					const TOptional<SCompositeTransform2DGizmo::EHandle> Resolved =
						Owner->CentralClusterHandleAtAbsolute(FVector2f(MouseEvent.GetScreenSpacePosition()));
					if (!Resolved.IsSet())
					{
						return FReply::Unhandled();
					}
					return Owner->OnHandleDragStarted(Resolved.GetValue(), MouseEvent, AsShared());
				}
				return Owner->OnHandleDragStarted(Handle, MouseEvent, AsShared());
			}

			// Right-click mid softness-drag (shift-drag on an edge) cycles the crop falloff shape. The handle holds
			// mouse capture during the drag, so the RMB press routes here; consume it (no context menu) and keep
			// the drag alive.
			if (Owner && HasMouseCapture() && MouseEvent.GetEffectingButton() == EKeys::RightMouseButton
				&& Owner->IsActiveEdgeDragSoftness())
			{
				Owner->CycleCropFalloff();
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}

		virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			TSharedPtr<SCompositeTransform2DGizmo> Owner = OwnerGizmo.Pin();
			if (Owner && HasMouseCapture())
			{
				Owner->OnHandleDragged(MouseEvent);
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}

		virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			TSharedPtr<SCompositeTransform2DGizmo> Owner = OwnerGizmo.Pin();
			if (Owner && HasMouseCapture() && MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				Owner->OnHandleDragEnded();
				return FReply::Handled().ReleaseMouseCapture();
			}
			// Swallow the right-button release that pairs with the mid-drag falloff cycle (its press was consumed
			// in OnMouseButtonDown); keeps the left-drag capture and stops the release leaking to the viewport.
			if (Owner && HasMouseCapture() && MouseEvent.GetEffectingButton() == EKeys::RightMouseButton
				&& Owner->IsActiveEdgeDragSoftness())
			{
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}

		virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override
		{
			if (TSharedPtr<SCompositeTransform2DGizmo> Owner = OwnerGizmo.Pin())
			{
				Owner->OnHandleDragEnded();
			}
			SLeafWidget::OnMouseCaptureLost(CaptureLostEvent);
		}

		virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			TSharedPtr<SCompositeTransform2DGizmo> Owner = OwnerGizmo.Pin();
			if (Owner && MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				if (Handle == SCompositeTransform2DGizmo::EHandle::Center)
				{
					Owner->ResetTransform();
					return FReply::Handled();
				}
				if (Handle == SCompositeTransform2DGizmo::EHandle::Rotation)
				{
					Owner->ResetRotation();
					return FReply::Handled();
				}
				if (Handle == SCompositeTransform2DGizmo::EHandle::CenterScale)
				{
					const TOptional<SCompositeTransform2DGizmo::EHandle> Resolved =
						Owner->CentralClusterHandleAtAbsolute(FVector2f(MouseEvent.GetScreenSpacePosition()));
					// The box interior is now free translate, so double-clicking it resets the whole transform (like
					// the center node); the box outline/corners (uniform or an edge strut) reset scale. Crosshair
					// arms are not handled here.
					if (Resolved == SCompositeTransform2DGizmo::EHandle::Center)
					{
						Owner->ResetTransform();
						return FReply::Handled();
					}
					if (Resolved == SCompositeTransform2DGizmo::EHandle::CenterScale
						|| (Resolved.IsSet() && SCompositeTransform2DGizmo::IsBoxScaleHandle(Resolved.GetValue())))
					{
						Owner->ResetScale();
						return FReply::Handled();
					}
					return FReply::Unhandled();
				}
				// Edge handles: double-click resets that side's crop, Shift+double-click its softness,
				// Ctrl+double-click resets softness on all four edges (matching Ctrl = softness-all-sides).
				if (SCompositeTransform2DGizmo::IsEdgeHandle(Handle))
				{
					if (MouseEvent.IsControlDown())
					{
						Owner->ResetAllEdgeSoftness();
					}
					else
					{
						Owner->ResetEdge(Handle, /*bInSoftness*/ MouseEvent.IsShiftDown());
					}
					return FReply::Handled();
				}
			}
			return FReply::Unhandled();
		}

		virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override
		{
			// Edge handles keep their native crop/softness resize cursors. For the other handles the owning
			// gizmo decides: a native crosshair for translate, or a hidden OS cursor (None) for the modes it
			// paints itself (scale / rotate / corner-rotate).
			if (!SCompositeTransform2DGizmo::IsEdgeHandle(Handle))
			{
				if (TSharedPtr<SCompositeTransform2DGizmo> Owner = OwnerGizmo.Pin())
				{
					const FCursorReply Reply = Owner->QueryCursorReply(FVector2f(CursorEvent.GetScreenSpacePosition()));
					if (Reply.IsEventHandled())
					{
						return Reply;
					}
				}
				return FCursorReply::Cursor(EMouseCursor::None);
			}
			return SLeafWidget::OnCursorQuery(MyGeometry, CursorEvent);
		}

		/** Bound as this handle's tool-tip text: empty until the cursor has rested (no real movement) on it for
		 *  GizmoTooltipDelaySeconds (see TooltipDwellElapsed). */
		FText GetDelayedTooltipText() const
		{
			if (!TooltipDwellElapsed(HoverBeganSeconds, LastCursorScreenPos))
			{
				return FText::GetEmpty();
			}

			// The central box widget hosts several sub-handles that overlap in screen space: the interior = free
			// translate, the rotated crosshair arms = axis-constrained translate, the box edges = axis-constrained
			// scale, the corners = uniform scale. Pick the hint for whichever the cursor is currently over.
			if (Handle == SCompositeTransform2DGizmo::EHandle::CenterScale)
			{
				if (const TSharedPtr<SCompositeTransform2DGizmo> Owner = OwnerGizmo.Pin())
				{
					const TOptional<SCompositeTransform2DGizmo::EHandle> Sub =
						Owner->CentralClusterHandleAtAbsolute(FVector2f(FSlateApplication::Get().GetCursorPos()));
					if (Sub.IsSet())
					{
						switch (Sub.GetValue())
						{
						case SCompositeTransform2DGizmo::EHandle::Center:
							return LOCTEXT("HintTranslateFree", "Drag to move  -  hold Shift to lock to an axis  -  double-click to reset all");
						case SCompositeTransform2DGizmo::EHandle::CrosshairX:
							return LOCTEXT("HintTranslateX", "Drag to move left / right (X)  -  hold Shift to snap");
						case SCompositeTransform2DGizmo::EHandle::CrosshairY:
							return LOCTEXT("HintTranslateY", "Drag to move up / down (Y)  -  hold Shift to snap");
						case SCompositeTransform2DGizmo::EHandle::BoxScaleX:
							return LOCTEXT("HintScaleX", "Drag to scale width (X)  -  hold Shift to snap");
						case SCompositeTransform2DGizmo::EHandle::BoxScaleY:
							return LOCTEXT("HintScaleY", "Drag to scale height (Y)  -  hold Shift to snap");
						default:
							break;
						}
					}
				}
				// Box outline corners: uniform scale from the image center.
				return LOCTEXT("HintScaleUniform", "Drag to scale from center  -  hold Shift for non-uniform  -  double-click to reset scale");
			}

			// Edge handles in softness (Shift) mode show the blue soften gizmo; surface the right-click action.
			if (SCompositeTransform2DGizmo::IsEdgeHandle(Handle) && FSlateApplication::Get().GetModifierKeys().IsShiftDown())
			{
				return LOCTEXT("HintSoftenEdge", "Drag to feather this edge  -  right-click to cycle the falloff shape");
			}

			return TooltipMessage;
		}

		/** Sets the hover tool-tip hint. Called by the owner gizmo when (re)building handles; TooltipMessage
		 *  itself is private, and MSVC wrongly allowed the owner to assign it directly while Clang rejected it. */
		void SetTooltipMessage(const FText& InMessage) { TooltipMessage = InMessage; }

	private:
		SCompositeTransform2DGizmo::EHandle Handle = SCompositeTransform2DGizmo::EHandle::Center;
		TWeakPtr<SCompositeTransform2DGizmo> OwnerGizmo;
		float HandleSize = CornerHandleSize;

		/** The hint shown after the hover delay; empty handles have no tool-tip. */
		FText TooltipMessage;
		/** App-time when the current rest-in-place dwell began, restarted on cursor movement; < 0 before the first poll. */
		mutable double HoverBeganSeconds = -1.0;
		/** Cursor screen position at the previous tool-tip poll, to detect real movement (vs. the viewport's per-frame move events). */
		mutable FVector2f LastCursorScreenPos = FVector2f::ZeroVector;

		friend class SCompositeTransform2DGizmo;
	};

	/** Small click-toggle button that mirrors the pass on one axis. Draws a mirror-arrow glyph; highlights when that axis is flipped. */
	class SGizmoFlipButton : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SGizmoFlipButton)
			: _bHorizontal(true)
			{ }
			SLATE_ARGUMENT(TWeakPtr<SCompositeTransform2DGizmo>, OwnerGizmo)
			SLATE_ARGUMENT(bool, bHorizontal)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			OwnerGizmo = InArgs._OwnerGizmo;
			bHorizontal = InArgs._bHorizontal;
			SetCursor(EMouseCursor::Default);

			// Same rest-in-place hint delay as the gizmo handles (see GetDelayedTooltipText).
			const TWeakPtr<SGizmoFlipButton> WeakThis = SharedThis(this);
			SetToolTipText(TAttribute<FText>::CreateLambda([WeakThis]()
			{
				const TSharedPtr<SGizmoFlipButton> Self = WeakThis.Pin();
				return Self.IsValid() ? Self->GetDelayedTooltipText() : FText::GetEmpty();
			}));
		}

		/** Same rest-in-place dwell gate as the gizmo handles (see TooltipDwellElapsed). */
		FText GetDelayedTooltipText() const
		{
			if (!TooltipDwellElapsed(HoverBeganSeconds, LastCursorScreenPos))
			{
				return FText::GetEmpty();
			}

			return bHorizontal
				? LOCTEXT("HintFlipHorizontal", "Flip horizontally (mirror left / right)")
				: LOCTEXT("HintFlipVertical", "Flip vertically (mirror up / down)");
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D(FlipButtonSize, FlipButtonSize);
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			TSharedPtr<SCompositeTransform2DGizmo> Owner = OwnerGizmo.Pin();
			const bool bActive = Owner.IsValid() && Owner->IsAxisFlipped(bHorizontal);
			const bool bHover = IsHovered();

			// Rounded dark backing: a clear click target with contrast over bright plates, kept semi-transparent
			// so it reads as a soft chip rather than a hard black block.
			static const FSlateRoundedBoxBrush BackingBrush(FLinearColor(0.0f, 0.0f, 0.0f, 0.7f), 5.0f);
			FSlateDrawElement::MakeBox(
				OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), &BackingBrush,
				ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, 0.7f));

			// Recolors the glyph's white fill (gold when flipped, light gold on hover) while its baked-in black
			// outline stays black under the multiply tint.
			const FLinearColor GlyphTint = bActive
				? FLinearColor(1.0f, 0.6f, 0.05f, 1.0f)
				: (bHover ? FLinearColor(1.0f, 0.85f, 0.5f, 1.0f) : FLinearColor::White);

			// Glyph: the engine's hardware resize-cursor art (white fill + black outline). Drawn upright for the
			// vertical flip (an up/down double-arrow); the same brush rotated 90 degrees gives the left/right
			// double-arrow for the horizontal flip. Reusing the OS-cursor art keeps the button readable at size.
			const FSlateBrush* CursorBrush = FAppStyle::Get().GetBrush(TEXT("SoftwareCursor_UpDown"));
			const FVector2f Center(AllottedGeometry.GetLocalSize() * 0.5f);
			constexpr float GlyphHeight = 16.5f;
			const FVector2f GlyphSize(GlyphHeight * (16.0f / 20.0f), GlyphHeight);   // preserve the 16x20 source aspect
			const FPaintGeometry GlyphGeo = AllottedGeometry.ToPaintGeometry(
				GlyphSize, FSlateLayoutTransform(FVector2f(Center - GlyphSize * 0.5f)));

			if (bHorizontal)
			{
				FSlateDrawElement::MakeRotatedBox(
					OutDrawElements, LayerId + 1, GlyphGeo, CursorBrush, ESlateDrawEffect::None,
					UE_HALF_PI, TOptional<FVector2f>(), FSlateDrawElement::RelativeToElement, GlyphTint);
			}
			else
			{
				FSlateDrawElement::MakeBox(
					OutDrawElements, LayerId + 1, GlyphGeo, CursorBrush, ESlateDrawEffect::None, GlyphTint);
			}

			return LayerId + 1;
		}

		virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				if (TSharedPtr<SCompositeTransform2DGizmo> Owner = OwnerGizmo.Pin())
				{
					Owner->ToggleFlip(bHorizontal);
				}
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}

	private:
		TWeakPtr<SCompositeTransform2DGizmo> OwnerGizmo;
		bool bHorizontal = true;

		/** App-time when the current rest-in-place dwell began, restarted on cursor movement; < 0 before the first poll. */
		mutable double HoverBeganSeconds = -1.0;
		/** Cursor screen position at the previous tool-tip poll, to detect real movement. */
		mutable FVector2f LastCursorScreenPos = FVector2f::ZeroVector;
	};

	/** Human-readable shortcut for a command's primary binding, or InFallback when unbound / the command set isn't registered. */
	FText GizmoHelpChordText(const TSharedPtr<FUICommandInfo>& InCommand, const FText& InFallback)
	{
		if (InCommand.IsValid())
		{
			const TSharedRef<const FInputChord> Chord = InCommand->GetActiveChord(EMultipleKeyBindingIndex::Primary);
			if (Chord->IsValidChord())
			{
				return Chord->GetInputText();
			}
		}
		return InFallback;
	}

	/** Adds a section header row to the help panel. */
	void AddGizmoHelpSection(const TSharedRef<SVerticalBox>& InBox, const FText& InText)
	{
		InBox->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 9.0f, 0.0f, 1.0f)
		[
			SNew(STextBlock)
			.Text(InText)
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
			.ColorAndOpacity(FSlateColor(FLinearColor(FColor::FromHex(TEXT("F0F0F0")))))
		];
	}

	/** Adds a "label  value" row (label in a fixed-width column; value in white) to the help panel. */
	void AddGizmoHelpRow(const TSharedRef<SVerticalBox>& InBox, const FText& InLabel, const FText& InValue)
	{
		const FSlateFontInfo RowFont = FCoreStyle::GetDefaultFontStyle("Regular", 9);
		InBox->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 1.5f, 0.0f, 1.5f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0.0f, 0.0f, 10.0f, 0.0f)
			[
				SNew(SBox)
				.WidthOverride(128.0f)   // fixed name column (design grid-template-columns: 128px 1fr)
				[
					SNew(STextBlock)
					.Text(InLabel)
					.Font(RowFont)
					.Margin(FMargin(14.0f, 0.0f, 0.0f, 0.0f))   // name indented within its column, per design
					.ColorAndOpacity(FSlateColor(FLinearColor(FColor::FromHex(TEXT("8F8F8F")))))
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(STextBlock)
				.Text(InValue)
				.Font(RowFont)
				.ColorAndOpacity(FSlateColor(FLinearColor(FColor::FromHex(TEXT("E2E2E2")))))
			]
		];
	}

	/**
	 * Builds the extended help panel body: a title plus sections of (tool -> shortcut) rows. Almost every row is
	 * curated text (the tools are modifier+mouse gestures, not key chords); the one genuine key binding — Game
	 * View (G) — is live-queried via FLevelViewportCommands so it tracks any remap.
	 */
	TSharedRef<SWidget> BuildGizmoHelpPanel()
	{
		TSharedPtr<FUICommandInfo> GameViewCmd;
		if (FLevelViewportCommands::IsRegistered())
		{
			GameViewCmd = FLevelViewportCommands::Get().ToggleGameView;
		}
		const FText GameViewKey = GizmoHelpChordText(GameViewCmd, LOCTEXT("HelpKeyGameView", "G"));

		const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);

		Box->AddSlot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 9.0f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("HelpTitle", "Transform 2D - Tools & Shortcuts"))
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
			.ColorAndOpacity(FSlateColor(FLinearColor(FColor::FromHex(TEXT("F4F4F4")))))
		];

		AddGizmoHelpSection(Box, LOCTEXT("HelpSecMove", "MOVE"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpMove", "Move"), LOCTEXT("HelpMoveVal", "drag center / Ctrl+drag"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpConstrain", "Constrain axis"), LOCTEXT("HelpConstrainVal", "Shift + drag"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpMoveArm", "Move along arm"), LOCTEXT("HelpMoveArmVal", "drag crosshair arm"));

		AddGizmoHelpSection(Box, LOCTEXT("HelpSecScale", "SCALE"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpScaleUniform", "Uniform"), LOCTEXT("HelpScaleUniformVal", "drag corner"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpScaleNonUniform", "Non-uniform"), LOCTEXT("HelpScaleNonUniformVal", "Shift + drag corner"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpScaleCenter", "From center"), LOCTEXT("HelpScaleCenterVal", "Alt + drag corner"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpScaleAxis", "One axis"), LOCTEXT("HelpScaleAxisVal", "drag box edge"));

		AddGizmoHelpSection(Box, LOCTEXT("HelpSecRotate", "ROTATE"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpRotate", "Rotate"), LOCTEXT("HelpRotateVal", "drag handle / Ctrl+drag corner"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpRotateSnap", "Snap"), LOCTEXT("HelpRotateSnapVal", "Shift while rotating"));

		AddGizmoHelpSection(Box, LOCTEXT("HelpSecCrop", "CROP & FEATHER"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpCropSide", "Crop side"), LOCTEXT("HelpCropSideVal", "drag frame edge"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpCropAll", "Crop all"), LOCTEXT("HelpCropAllVal", "Alt + drag edge"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpFeatherSide", "Feather side"), LOCTEXT("HelpFeatherSideVal", "Shift + drag edge"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpFeatherAll", "Feather all"), LOCTEXT("HelpFeatherAllVal", "Ctrl + drag edge"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpFalloff", "Cycle falloff"), LOCTEXT("HelpFalloffVal", "Shift-drag edge, right-click"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpResetCrop", "Reset crop"), LOCTEXT("HelpResetCropVal", "double-click edge"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpResetFeather", "Reset feather"), LOCTEXT("HelpResetFeatherVal", "Shift + double-click edge"));

		AddGizmoHelpSection(Box, LOCTEXT("HelpSecFrame", "FRAME"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpFlip", "Flip H / V"), LOCTEXT("HelpFlipVal", "top-right buttons"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpResetAll", "Reset all"), LOCTEXT("HelpResetAllVal", "double-click"));
		AddGizmoHelpRow(Box, LOCTEXT("HelpHideGameView", "Hide (Game View)"), GameViewKey);

		return Box;
	}

	/**
	 * Extended help tool-tip for the gizmo's "?" button: a Content-Browser-style panel listing every tool and its
	 * shortcut. Built lazily in OnOpening() so the live-queried key bindings are current. Attached as a real
	 * IToolTip (not bound tool-tip text), so it uses Slate's standard summon delay rather than the handles'
	 * longer rest-in-place dwell.
	 */
	class SGizmoHelpToolTip : public SToolTip
	{
	public:
		SLATE_BEGIN_ARGS(SGizmoHelpToolTip) {}
			SLATE_ARGUMENT(TWeakPtr<SCompositeTransform2DGizmo>, OwnerGizmo)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			OwnerGizmo = InArgs._OwnerGizmo;

			// Compact panel chrome: solid #383838 fill, #4a4a4a 1px outline, 4px corners.
			// Static so the brush outlives this Construct call.
			static const FSlateRoundedBoxBrush PanelBrush(
				FSlateColor(FLinearColor(FColor::FromHex(TEXT("383838")))), 4.0f,
				FSlateColor(FLinearColor(FColor::FromHex(TEXT("4A4A4A")))), 1.0f);

			// Content padding inside the panel border, in (Left, Top, Right, Bottom) order:
			// 15px on the sides and bottom, with a slightly tighter 12px top so the title hugs the top border.
			static const FMargin PanelContentMargin(15.0f, 12.0f, 15.0f, 15.0f);

			SToolTip::Construct(
				SToolTip::FArguments()
				.TextMargin(PanelContentMargin)
				.BorderImage(&PanelBrush));
		}

		// Slate selects a widget's tool-tip only when !IsEmpty(), and it checks this BEFORE calling OnOpening().
		// A default-constructed SToolTip has no text/content and reports empty, which would skip the tool-tip
		// entirely — so report non-empty (while the gizmo lives) to let OnOpening() build the panel.
		virtual bool IsEmpty() const override { return !OwnerGizmo.IsValid(); }

		// Rebuild on every open so the live key-binding rows reflect the current bindings.
		virtual void OnOpening() override { SetContentWidget(BuildGizmoHelpPanel()); }
		virtual void OnClosed() override { ResetContentWidget(); }

	private:
		TWeakPtr<SCompositeTransform2DGizmo> OwnerGizmo;
	};

	/** Small "?" chip below the flip buttons; hovering it shows the SGizmoHelpToolTip panel. Hover-only (swallows clicks). */
	class SGizmoHelpButton : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SGizmoHelpButton) {}
			SLATE_ARGUMENT(TWeakPtr<SCompositeTransform2DGizmo>, OwnerGizmo)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			OwnerGizmo = InArgs._OwnerGizmo;
			SetCursor(EMouseCursor::Default);

			// A real IToolTip widget → Slate's standard summon delay (the flip/handle hints use a longer custom
			// rest-in-place dwell via bound tool-tip text instead).
			SetToolTip(SNew(SGizmoHelpToolTip).OwnerGizmo(OwnerGizmo));
		}

		virtual FVector2D ComputeDesiredSize(float) const override
		{
			return FVector2D(FlipButtonSize, FlipButtonSize);
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			// Same rounded dark chip as the flip buttons — a consistent look and a clear target over bright plates.
			static const FSlateRoundedBoxBrush BackingBrush(FLinearColor(0.0f, 0.0f, 0.0f, 0.7f), 5.0f);
			FSlateDrawElement::MakeBox(
				OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), &BackingBrush,
				ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, 0.7f));

			// Engine "?" help glyph, white (light gold on hover, matching the flip buttons). Drawn at an explicit
			// size centered in the chip (the source SVG is a flat 16px mark with no baked outline).
			const FSlateBrush* HelpBrush = FAppStyle::Get().GetBrush(TEXT("Icons.Help"));
			const FLinearColor GlyphTint = IsHovered() ? FLinearColor(1.0f, 0.85f, 0.5f, 1.0f) : FLinearColor::White;
			const FVector2f Center(AllottedGeometry.GetLocalSize() * 0.5f);
			constexpr float GlyphSize = 16.5f;
			const FPaintGeometry GlyphGeo = AllottedGeometry.ToPaintGeometry(
				FVector2f(GlyphSize, GlyphSize), FSlateLayoutTransform(FVector2f(Center - FVector2f(GlyphSize * 0.5f))));
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1, GlyphGeo, HelpBrush, ESlateDrawEffect::None, GlyphTint);

			return LayerId + 1;
		}

		// Swallow left-clicks: an unhandled press would fall through the SelfHitTestInvisible root/canvas to the
		// level viewport and deselect the pass (hiding the gizmo). Hover-only otherwise.
		virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
		{
			return MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton ? FReply::Handled() : FReply::Unhandled();
		}

	private:
		TWeakPtr<SCompositeTransform2DGizmo> OwnerGizmo;
	};
}

void SCompositeTransform2DGizmo::Construct(const FArguments& InArgs, UCompositePassTransform2D* InPass)
{
	Pass = InPass;
	LastPivot = InPass ? InPass->Pivot : FVector2f(0.5f, 0.5f);

	// The root spans the whole viewport but must never block clicks: only the handle widgets are hit-testable.
	SetVisibility(EVisibility::SelfHitTestInvisible);

	ChildSlot
	[
		SAssignNew(Canvas, SCanvas)
		.Visibility(EVisibility::SelfHitTestInvisible)
	];

	struct FHandleDesc { EHandle Handle; float Size; EMouseCursor::Type Cursor; };
	const FHandleDesc HandleDescs[] =
	{
		// CenterScale first (bottom): its slot is an oversized bounding square hosting the box + crosshair-arm
		// dispatch, so every other handle is added after it (on top) and wins any overlap — overlapping canvas
		// siblings don't fall through to each other. The small Center node, added last of the central handles,
		// wins the very center.
		{ EHandle::CenterScale, CenterScaleBoxSize, EMouseCursor::None },
		{ EHandle::TopLeft,     CornerHandleSize, EMouseCursor::ResizeSouthEast },
		{ EHandle::TopRight,    CornerHandleSize, EMouseCursor::ResizeSouthWest },
		{ EHandle::BottomRight, CornerHandleSize, EMouseCursor::ResizeSouthEast },
		{ EHandle::BottomLeft,  CornerHandleSize, EMouseCursor::ResizeSouthWest },
		{ EHandle::EdgeTop,     DiamondHandleSize, EMouseCursor::ResizeUpDown },
		{ EHandle::EdgeRight,   DiamondHandleSize, EMouseCursor::ResizeLeftRight },
		{ EHandle::EdgeBottom,  DiamondHandleSize, EMouseCursor::ResizeUpDown },
		{ EHandle::EdgeLeft,    DiamondHandleSize, EMouseCursor::ResizeLeftRight },
		{ EHandle::Center,      CenterHandleSize, EMouseCursor::CardinalCross },
		{ EHandle::Rotation,    RotationHandleSize, EMouseCursor::Hand },
	};

	for (const FHandleDesc& Desc : HandleDescs)
	{
		TSharedRef<SGizmoHandle> HandleWidget =
			SNew(SGizmoHandle)
			.Handle(Desc.Handle)
			.OwnerGizmo(SharedThis(this))
			.HandleSize(Desc.Size)
			.DragCursor(Desc.Cursor);

		// The central widget's slot is an oversized bounding square (it must reach the box corners at any
		// rotation and the protruding crosshair arms). Gate its hit-testability to the precise box/arm
		// geometry so its empty regions pass clicks through to the viewport (overlapping canvas siblings
		// don't fall through to each other). It still paints; an in-progress drag keeps events via capture.
		if (Desc.Handle == EHandle::CenterScale)
		{
			const TWeakPtr<SCompositeTransform2DGizmo> WeakSelf = SharedThis(this);
			HandleWidget->SetVisibility(TAttribute<EVisibility>::CreateLambda([WeakSelf]() -> EVisibility
			{
				if (const TSharedPtr<SCompositeTransform2DGizmo> Self = WeakSelf.Pin())
				{
					if (Self->CentralClusterHandleAtAbsolute(FVector2f(FSlateApplication::Get().GetCursorPos())).IsSet())
					{
						return EVisibility::Visible;
					}
				}
				return EVisibility::SelfHitTestInvisible;
			}));
		}

		// Hover hints (held back by GizmoTooltipDelaySeconds, longer than Slate's eager global delay). The center
		// node resets the whole transform on double-click; the scale square resets scale; the edge diamonds crop,
		// or feather the edge when Shift is held.
		FText HintText;
		switch (Desc.Handle)
		{
		case EHandle::Center:
			HintText = LOCTEXT("HintTranslateFree", "Drag to move  -  hold Shift to lock to an axis  -  double-click to reset all");
			break;
		case EHandle::CenterScale:
			// Placeholder only: it makes the binding attach. The text actually shown for the central box is
			// resolved per sub-region (translate arm / axis scale / uniform scale) in GetDelayedTooltipText.
			// Distinct key from HintScaleUniform (line ~428): same namespace + key with differing text trips
			// the LOCTEXT key-conflict validator.
			HintText = LOCTEXT("HintCenterScalePlaceholder", "Drag to scale from center  -  double-click to reset scale");
			break;
		case EHandle::EdgeTop:
		case EHandle::EdgeRight:
		case EHandle::EdgeBottom:
		case EHandle::EdgeLeft:
			HintText = LOCTEXT("HintCropEdge", "Drag to crop this edge  -  hold Shift to soften (feather) it");
			break;
		case EHandle::Rotation:
			HintText = LOCTEXT("HintRotate", "Drag to rotate  -  hold Shift to snap  -  double-click to reset rotation");
			break;
		default:
			break;
		}
		if (!HintText.IsEmpty())
		{
			HandleWidget->SetTooltipMessage(HintText);
			const TWeakPtr<SGizmoHandle> WeakHandle = HandleWidget;
			HandleWidget->SetToolTipText(TAttribute<FText>::CreateLambda([WeakHandle]()
			{
				const TSharedPtr<SGizmoHandle> Handle = WeakHandle.Pin();
				return Handle.IsValid() ? Handle->GetDelayedTooltipText() : FText::GetEmpty();
			}));
		}

		Canvas->AddSlot()
		.Position(TAttribute<FVector2D>::CreateSP(this, &SCompositeTransform2DGizmo::GetHandleSlotPosition, Desc.Handle))
		.Size(TAttribute<FVector2D>::CreateSP(this, &SCompositeTransform2DGizmo::GetHandleSlotSize, Desc.Handle))
		[
			HandleWidget
		];
	}

	// Flip toggle buttons (horizontal / vertical), a stacked pair just outside the top-right corner.
	for (const bool bHorizontal : { true, false })
	{
		Canvas->AddSlot()
		.Position(TAttribute<FVector2D>::CreateSP(this, &SCompositeTransform2DGizmo::GetFlipButtonSlotPosition, bHorizontal))
		.Size(TAttribute<FVector2D>::CreateLambda([]() { return FVector2D(FlipButtonSize, FlipButtonSize); }))
		[
			SNew(SGizmoFlipButton)
			.OwnerGizmo(SharedThis(this))
			.bHorizontal(bHorizontal)
		];
	}

	// Help "?" button: a third chip stacked directly below the flip pair. Hovering it shows an extended
	// tool-tip listing the gizmo's tools and shortcuts (see SGizmoHelpToolTip).
	Canvas->AddSlot()
	.Position(TAttribute<FVector2D>::CreateSP(this, &SCompositeTransform2DGizmo::GetHelpButtonSlotPosition))
	.Size(TAttribute<FVector2D>::CreateLambda([]() { return FVector2D(FlipButtonSize, FlipButtonSize); }))
	[
		SNew(SGizmoHelpButton)
		.OwnerGizmo(SharedThis(this))
	];
}

void SCompositeTransform2DGizmo::ShowForPass(UCompositePassTransform2D* InPass)
{
	if (GetActivePass() == InPass)
	{
		return;
	}

	Hide();

	if (!InPass)
	{
		return;
	}

	FLevelEditorModule& LevelEditorModule = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor");
	TSharedPtr<IAssetViewport> Viewport = LevelEditorModule.GetFirstActiveViewport();
	if (!Viewport.IsValid())
	{
		return;
	}

	GActiveGizmo = SNew(SCompositeTransform2DGizmo, InPass);
	GActiveGizmo->OwnerViewport = Viewport;
	Viewport->AddOverlayWidget(GActiveGizmo.ToSharedRef());
	GActiveGizmoViewport = Viewport;
}

void SCompositeTransform2DGizmo::Hide()
{
	// Final property notifications may change the selection and re-enter ShowForPass/Hide.
	TSharedPtr<SCompositeTransform2DGizmo> Gizmo = MoveTemp(GActiveGizmo);
	TSharedPtr<IAssetViewport> Viewport = GActiveGizmoViewport.Pin();
	GActiveGizmoViewport.Reset();
	if (Gizmo.IsValid())
	{
		Gizmo->OnHandleDragEnded();
		if (Viewport.IsValid())
		{
			Viewport->RemoveOverlayWidget(Gizmo.ToSharedRef());
		}
	}
}

UCompositePassTransform2D* SCompositeTransform2DGizmo::GetActivePass()
{
	return GActiveGizmo.IsValid() ? GActiveGizmo->Pass.Get() : nullptr;
}

void SCompositeTransform2DGizmo::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	// Catch out-of-band pass changes each frame (details panel, Sequencer, undo/redo, camera); gizmo edits
	// invalidate via NotifyPropertyChanged.
	InvalidateTransformCache();

	// Hide the gizmo while the pass is gone or disabled. The root stays SelfHitTestInvisible rather
	// than Collapsed — collapsed widgets stop ticking, so the gizmo could never bring itself back
	// when the pass is re-enabled. The handle canvas and OnPaint gate on the same condition.
	const bool bPassUsable = Pass.IsValid() && Pass->GetIsEnabled() && IsCompositeCameraPiloted();
	if (Canvas.IsValid())
	{
		const EVisibility CanvasVisibility = bPassUsable ? EVisibility::Visible : EVisibility::Collapsed;
		if (Canvas->GetVisibility() != CanvasVisibility)
		{
			Canvas->SetVisibility(CanvasVisibility);
		}
	}
	if (!bPassUsable)
	{
		OnHandleDragEnded();
		if (GetVisibility() != EVisibility::SelfHitTestInvisible)
		{
			SetVisibility(EVisibility::SelfHitTestInvisible);
		}
		return;
	}

	// Grab-anywhere translate: while Ctrl is held the root catches viewport clicks (handles, being
	// children, still win when hit directly). Leave visibility alone mid-drag so capture stays valid.
	if (!ActiveHandle.IsSet())
	{
		const bool bCatchInput = FSlateApplication::Get().GetModifierKeys().IsControlDown();
		const EVisibility DesiredVisibility = bCatchInput ? EVisibility::Visible : EVisibility::SelfHitTestInvisible;
		if (GetVisibility() != DesiredVisibility)
		{
			SetVisibility(DesiredVisibility);
		}
	}

	// When Shift toggles, the edge handles change look (square vs blue diamond) and position (they ride
	// the softness limit in softness mode), so re-run layout — not just paint — even with no mouse move.
	// Slate's retained UI won't otherwise refresh on a bare key press.
	const bool bShiftDown = FSlateApplication::Get().GetModifierKeys().IsShiftDown();
	if (bShiftDown != bLastShiftDown)
	{
		bLastShiftDown = bShiftDown;
		if (Canvas.IsValid())
		{
			Canvas->Invalidate(EInvalidateWidgetReason::Layout);
		}
	}

	// While dragging, handle slot sizes change as state changes (center handle shrinks once translated;
	// the reset-only boundary enlargement turns off as soon as the plate/crop moves). Re-arrange the
	// canvas each tick during a drag so those size changes track live instead of lagging a frame.
	if (ActiveHandle.IsSet())
	{
		if (Canvas.IsValid())
		{
			Canvas->Invalidate(EInvalidateWidgetReason::Layout);
		}
		// Repaint the root each frame during a drag so the live outline / box / value readout track the drag.
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	// Live modifiers even without mouse motion: if Shift/Ctrl toggles while a corner/edge handle is held
	// stationary, switch the drag mode and rebaseline from the current cursor position. (Motion-driven
	// changes are also handled in OnHandleDragged; the bDrag*Active guards keep this from double-firing.)
	if (ActiveHandle.IsSet() && ((IsCornerHandle(ActiveHandle.GetValue()) && !bCornerRotate) || IsEdgeHandle(ActiveHandle.GetValue())))
	{
		const FModifierKeysState Mods = FSlateApplication::Get().GetModifierKeys();
		if (Mods.IsShiftDown() != bDragShiftActive || Mods.IsControlDown() != bDragCtrlActive || Mods.IsAltDown() != bDragAltActive)
		{
			bDragShiftActive = Mods.IsShiftDown();
			bDragCtrlActive = Mods.IsControlDown();
			bDragAltActive = Mods.IsAltDown();
			const FVector2f CursorLocal(GetTickSpaceGeometry().AbsoluteToLocal(FSlateApplication::Get().GetCursorPos()));
			RebaselineActiveDrag(CursorLocal, bDragShiftActive, bDragCtrlActive, bDragAltActive);
			if (Canvas.IsValid())
			{
				Canvas->Invalidate(EInvalidateWidgetReason::Layout);
			}
		}
	}

	// The custom cursor glyphs (scale / rotate / corner-rotate) are painted by this widget, not the OS, so
	// keep the root repainting each frame while one is live so it tracks the pointer — on idle hover the
	// root isn't on the mouse-move hit path and would otherwise only refresh when something else invalidates
	// it. Translate uses the native crosshair, which the OS moves for us, so it needs no repaint.
	{
		const FVector2f MouseLocal(GetTickSpaceGeometry().AbsoluteToLocal(FSlateApplication::Get().GetCursorPos()));
		// Repaint while a drawn cursor glyph is live, or while hovering any central-cluster element, so the
		// box-edge / crosshair / box highlights track the cursor.
		const bool bRepaint = IsDrawnGlyph(ComputeCursorState(MouseLocal).Glyph) || ResolveCentralClusterHit(MouseLocal).IsSet();
		if (bRepaint)
		{
			Invalidate(EInvalidateWidgetReason::Paint);
		}
	}

	// Pivot crosshair: flash it on whenever the pivot changes (i.e. while the Pivot field is being dragged),
	// then fade out. Repaint while it's visible so the fade animates and tracks the pivot position.
	if (const UCompositePassTransform2D* PassPtr = Pass.Get())
	{
		constexpr float PivotCrosshairDuration = 0.75f;
		if (!PassPtr->Pivot.Equals(LastPivot))
		{
			LastPivot = PassPtr->Pivot;
			PivotCrosshairFade = PivotCrosshairDuration;
		}
		else if (PivotCrosshairFade > 0.0f)
		{
			PivotCrosshairFade = FMath::Max(0.0f, PivotCrosshairFade - InDeltaTime);
		}

		if (PivotCrosshairFade > 0.0f)
		{
			Invalidate(EInvalidateWidgetReason::Paint);
		}
	}
}

SCompositeTransform2DGizmo::EEdgeDragMode SCompositeTransform2DGizmo::EdgeModeFromModifiers(bool bShift, bool bCtrl, bool bAlt)
{
	return bCtrl ? EEdgeDragMode::SoftnessAllSides
		: bAlt ? EEdgeDragMode::CropAllSides
		: bShift ? EEdgeDragMode::SoftnessSide
		: EEdgeDragMode::CropSide;
}

SCompositeTransform2DGizmo::ECatcherGesture SCompositeTransform2DGizmo::ResolveCatcherGesture(bool bShift, bool bAlt)
{
	// Alt before Shift so Ctrl+Shift+Alt resolves to rotate.
	return bAlt ? ECatcherGesture::Rotate
		: bShift ? ECatcherGesture::CenterScale
		: ECatcherGesture::Translate;
}

FReply SCompositeTransform2DGizmo::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!MouseEvent.IsControlDown() || !Pass.IsValid())
	{
		return FReply::Unhandled();
	}

	const FKey Button = MouseEvent.GetEffectingButton();
	const bool bChord =
		(Button == EKeys::LeftMouseButton && MouseEvent.IsMouseButtonDown(EKeys::RightMouseButton)) ||
		(Button == EKeys::RightMouseButton && MouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton));

	// Empty-space gesture map (Ctrl is mandatory — it arms the catcher):
	//   Ctrl + L+R chord  -> rotate    Ctrl + Alt + L -> rotate
	//   Ctrl + Shift + L  -> scale (uniform, from image center)
	//   Ctrl + L          -> translate
	// Alt is checked before Shift so Ctrl+Shift+Alt resolves to rotate.

	// Ctrl + both buttons: rotate from anywhere (ends an in-progress catcher drag first).
	if (bChord)
	{
		if (ActiveHandle.IsSet())
		{
			OnHandleDragEnded();
		}
		return OnHandleDragStarted(EHandle::Rotation, MouseEvent, AsShared());
	}

	if (Button == EKeys::LeftMouseButton && !ActiveHandle.IsSet())
	{
		// Defer: capture but don't transform yet. A move past CatcherDragThreshold starts the gesture
		// (OnMouseMove); releasing first leaves it a Ctrl-click, forwarded to viewport selection (OnMouseButtonUp).
		bCatcherPending = true;
		CatcherDownLocal = FVector2f(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
		CaptureWidget = AsShared();
		CaptureUserIndex = MouseEvent.GetUserIndex();
		CapturePointerIndex = MouseEvent.GetPointerIndex();
		return FReply::Handled().CaptureMouse(AsShared());
	}

	return FReply::Unhandled();
}

FReply SCompositeTransform2DGizmo::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	// A pending Ctrl+LMB becomes a transform drag once it moves past the threshold; until then it may still
	// release as a click (handled in OnMouseButtonUp).
	if (bCatcherPending && HasMouseCapture())
	{
		const FVector2f Local(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
		if ((Local - CatcherDownLocal).Size() >= CatcherDragThreshold)
		{
			bCatcherPending = false;
			switch (ResolveCatcherGesture(MouseEvent.IsShiftDown(), MouseEvent.IsAltDown()))
			{
			case ECatcherGesture::Rotate:
				OnHandleDragStarted(EHandle::Rotation, MouseEvent, AsShared());
				break;
			case ECatcherGesture::CenterScale:
				OnHandleDragStarted(EHandle::TopLeft, MouseEvent, AsShared(), /*bInForceCenterScale*/ true);
				break;
			case ECatcherGesture::Translate:
			default:
				OnHandleDragStarted(EHandle::Center, MouseEvent, AsShared());
				break;
			}
		}
		return FReply::Handled();
	}

	if (HasMouseCapture())
	{
		OnHandleDragged(MouseEvent);
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SCompositeTransform2DGizmo::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!HasMouseCapture())
	{
		return FReply::Unhandled();
	}

	const FKey Button = MouseEvent.GetEffectingButton();

	// Pending Ctrl+LMB released without dragging past the threshold = a Ctrl-click in open space: forward it
	// to the viewport's normal selection rather than consuming it.
	if (bCatcherPending && Button == EKeys::LeftMouseButton)
	{
		bCatcherPending = false;
		ForwardCtrlClickToViewport();
		return FReply::Handled().ReleaseMouseCapture();
	}

	// Chord rotation ends when either button lifts; releasing only the right button falls back
	// into a fresh translate drag so the gesture flows without re-grabbing.
	if (ActiveHandle.IsSet() && ActiveHandle.GetValue() == EHandle::Rotation
		&& (Button == EKeys::LeftMouseButton || Button == EKeys::RightMouseButton))
	{
		OnHandleDragEnded();

		if (Button == EKeys::RightMouseButton && MouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton) && MouseEvent.IsControlDown())
		{
			return OnHandleDragStarted(EHandle::Center, MouseEvent, AsShared());
		}
		return FReply::Handled().ReleaseMouseCapture();
	}

	if (Button == EKeys::LeftMouseButton)
	{
		OnHandleDragEnded();
		return FReply::Handled().ReleaseMouseCapture();
	}

	return FReply::Unhandled();
}

void SCompositeTransform2DGizmo::OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	OnHandleDragEnded();
	SCompoundWidget::OnMouseCaptureLost(CaptureLostEvent);
}

FCursorReply SCompositeTransform2DGizmo::OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const
{
	// The root only answers cursor queries while it is hit-testable: during a drag captured to the root
	// (the Ctrl gestures) or while the Ctrl catcher is armed. In all those cases a custom glyph applies,
	// so hide the OS cursor and let OnPaint draw it; fall back to a crosshair if no glyph is resolved.
	if (GetVisibility() == EVisibility::Visible)
	{
		const FVector2f Local(MyGeometry.AbsoluteToLocal(CursorEvent.GetScreenSpacePosition()));
		const FCursorReply Reply = CursorReplyForGlyph(ComputeCursorState(Local).Glyph);
		if (Reply.IsEventHandled())
		{
			return Reply;
		}
		return FCursorReply::Cursor(EMouseCursor::CardinalCross);
	}
	return SCompoundWidget::OnCursorQuery(MyGeometry, CursorEvent);
}

int32 SCompositeTransform2DGizmo::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	// Evaluated once — IsCompositeCameraPiloted() does viewport/actor-lock lookups; the state is constant
	// within a single paint, and the outline, pivot-crosshair, and cursor-glyph blocks all gate on it.
	const bool bPassUsable = Pass.IsValid() && Pass->GetIsEnabled() && IsCompositeCameraPiloted();

	if (bPassUsable)
	{
		// Closed loop through the four transformed frame corners.
		TArray<FVector2f> Points;
		Points.Reserve(5);
		for (const EHandle Corner : { EHandle::TopLeft, EHandle::TopRight, EHandle::BottomRight, EHandle::BottomLeft, EHandle::TopLeft })
		{
			Points.Add(OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(Corner))));
		}

		FSlateDrawElement::MakeLines(
			OutDrawElements,
			LayerId,
			AllottedGeometry.ToPaintGeometry(),
			Points,
			ESlateDrawEffect::None,
			OutlineColor,
			/*bAntialias*/ true,
			/*Thickness*/ 1.5f);

		// Crop rect outline (where the edge handles ride), when any side is cropped.
		const UCompositePassTransform2D* PassPtr = Pass.Get();
		const FVector4f& Insets = PassPtr->CropInsets;
		if (PassPtr->bCropToFrame
			&& (Insets.X > UE_SMALL_NUMBER || Insets.Y > UE_SMALL_NUMBER || Insets.Z > UE_SMALL_NUMBER || Insets.W > UE_SMALL_NUMBER))
		{
			const FVector2f CropCorners[] =
			{
				FVector2f(Insets.X,        Insets.Y),
				FVector2f(1.0f - Insets.Z, Insets.Y),
				FVector2f(1.0f - Insets.Z, 1.0f - Insets.W),
				FVector2f(Insets.X,        1.0f - Insets.W),
				FVector2f(Insets.X,        Insets.Y),
			};

			TArray<FVector2f> CropPoints;
			CropPoints.Reserve(5);
			for (const FVector2f& Corner : CropCorners)
			{
				CropPoints.Add(OutputUVToLocal(GetTransform().InputUVToOutputUV(Corner)));
			}

			FSlateDrawElement::MakeLines(
				OutDrawElements,
				LayerId,
				AllottedGeometry.ToPaintGeometry(),
				CropPoints,
				ESlateDrawEffect::None,
				OutlineColor.CopyWithNewOpacity(0.75f),
				/*bAntialias*/ true,
				/*Thickness*/ 1.0f);
		}

		// The white-gizmo central cluster (box, crosshair, rotation stick, center node) — two passes (all dark
		// halos on LayerId+1, all white/highlight cores on LayerId+2) so white always wins where lines cross.
		PaintCentralCluster(OutDrawElements, LayerId + 1, LayerId + 2, AllottedGeometry);
	}

	// Paint handle children (corners / edges / rotation circle / flip buttons) above the central cluster.
	const int32 ChildLayer = SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId + 3, InWidgetStyle, bParentEnabled);
	int32 TopLayer = ChildLayer;

	// Pivot crosshair, above the handles, while the pivot is being adjusted (fades out).
	if (PivotCrosshairFade > 0.0f && bPassUsable)
	{
		const float Opacity = FMath::Clamp(PivotCrosshairFade / 0.75f, 0.0f, 1.0f);
		PaintPivotCrosshair(OutDrawElements, TopLayer + 1, AllottedGeometry, Opacity);
		TopLayer += 2;
	}

	// Drag visualization + value readout, matching the editor gizmos: rotation draws a shaded delta arc from
	// the pivot; everything else draws a yellow start dot and a dashed line to the cursor.
	if (bPassUsable && ActiveHandle.IsSet())
	{
		const FVector2f MouseLocal(AllottedGeometry.AbsoluteToLocal(FSlateApplication::Get().GetCursorPos()));
		const EHandle Active = ActiveHandle.GetValue();
		const bool bRotating = (Active == EHandle::Rotation) || (IsCornerHandle(Active) && bCornerRotate);

		// Scale drags (box edges, uniform box, and frame corners) show no dot/line guide — only the readout.
		const bool bScaling = IsBoxScaleHandle(Active) || (Active == EHandle::CenterScale) || (IsCornerHandle(Active) && !bCornerRotate);
		if (bRotating)
		{
			// Fixed start (captured at drag start) and fixed radius (to the rotation ball); the arc sweeps the
			// accumulated angle so its leading edge tracks the rotation while its start stays put.
			const float Radius = (GetHandleCenter(EHandle::Rotation) - DragPivotLocalPos).Size();
			PaintRotationArc(OutDrawElements, TopLayer + 1, AllottedGeometry, DragPivotLocalPos, Radius, DragStartScreenAngle, DragAccumulatedAngle);
			TopLayer += 3;
		}
		else if (!bScaling)
		{
			// Guide starts at the mouse-down point. Axis-locked drags constrain the line's end to their drag
			// axis (the mouse projected onto it): the crosshair arms, and crop (non-softness) edges (left/right
			// edges = horizontal, top/bottom edges = vertical). The free center-node translate follows the mouse.
			const float Angle = GetScreenRotationAngle(EHandle::Center);
			const FVector2f AxisX(FMath::Cos(Angle), FMath::Sin(Angle));
			const FVector2f AxisY(-AxisX.Y, AxisX.X);
			FVector2f AxisDir = FVector2f::ZeroVector;
			if (Active == EHandle::CrosshairX || Active == EHandle::EdgeLeft || Active == EHandle::EdgeRight)
			{
				AxisDir = AxisX;
			}
			else if (Active == EHandle::CrosshairY || Active == EHandle::EdgeTop || Active == EHandle::EdgeBottom)
			{
				AxisDir = AxisY;
			}

			FVector2f GuideStart = DragStartLocalPos;
			FVector2f GuideEnd = MouseLocal;
			if (IsEdgeHandle(Active) && IsActiveEdgeDragSoftness() && Pass.IsValid())
			{
				// Softness drag: show the feather span itself — a dotted line from this side's source/crop edge
				// out to the softness handle (which rides the feather limit), instead of the drag-start guide.
				GuideStart = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCropEdgeMidpointUV(Active)));   // source/crop edge (dot)
				GuideEnd = GetHandleCenter(Active);                                              // softness handle (feather limit)
			}
			else if (!AxisDir.IsNearlyZero())
			{
				GuideEnd = DragStartLocalPos + AxisDir * FVector2f::DotProduct(MouseLocal - DragStartLocalPos, AxisDir);
			}
			PaintDragGuide(OutDrawElements, TopLayer + 1, AllottedGeometry, GuideStart, GuideEnd);
			TopLayer += 3;
		}

		const FVector2f ReadoutAnchor = MouseLocal + FVector2f(58.0f, -34.0f);
		if (bRotating && Pass.IsValid())
		{
			PaintReadout(OutDrawElements, TopLayer + 1, AllottedGeometry, FString::Printf(TEXT("%+.1f"), Pass->RotationAngle) + FString::Chr(static_cast<TCHAR>(0x00B0)), ReadoutAnchor);
			TopLayer += 2;
		}
		else if (IsCrosshairHandle(Active) && FSlateApplication::Get().GetModifierKeys().IsShiftDown())
		{
			const TCHAR* AxisLabel = (Active == EHandle::CrosshairX) ? TEXT("X ") : TEXT("Y ");
			PaintReadout(OutDrawElements, TopLayer + 1, AllottedGeometry, FString::Printf(TEXT("%s%+d"), AxisLabel, DragLastSnapIncrements), ReadoutAnchor);
			TopLayer += 2;
		}
		else if (Active == EHandle::BoxScaleX && Pass.IsValid())
		{
			PaintReadout(OutDrawElements, TopLayer + 1, AllottedGeometry, FString::Printf(TEXT("X %.2f"), Pass->ManualScale.X), ReadoutAnchor);
			TopLayer += 2;
		}
		else if (Active == EHandle::BoxScaleY && Pass.IsValid())
		{
			PaintReadout(OutDrawElements, TopLayer + 1, AllottedGeometry, FString::Printf(TEXT("Y %.2f"), Pass->ManualScale.Y), ReadoutAnchor);
			TopLayer += 2;
		}
		else if (Active == EHandle::CenterScale && Pass.IsValid())
		{
			PaintReadout(OutDrawElements, TopLayer + 1, AllottedGeometry, FString::Printf(TEXT("%.2f"), Pass->GetUniformManualScale()), ReadoutAnchor);
			TopLayer += 2;
		}
		else if (IsEdgeHandle(Active) && Pass.IsValid())
		{
			// Crop / softness edge drag: show the grabbed side's value. Once a softness drag has cycled the
			// falloff (shift-drag + right-click), also show the current falloff shape.
			const int32 Side = EdgeToLTRBComponent(Active);
			const bool bSoft = IsActiveEdgeDragSoftness();
			const FVector4f& Values = bSoft ? Pass->CropSoftnessPerSide : Pass->CropInsets;
			FString Text = FString::Printf(TEXT("%s %.2f"), bSoft ? TEXT("Soft") : TEXT("Crop"), Values[Side]);
			if (bSoft && bFalloffCycledThisDrag)
			{
				Text += FString::Printf(TEXT("  %s"), CropFalloffName(Pass->CropFalloff));
			}
			PaintReadout(OutDrawElements, TopLayer + 1, AllottedGeometry, Text, ReadoutAnchor);
			TopLayer += 2;
		}
	}

	// Custom drawn cursor on top of everything, when a transform mode is live (see ECursorGlyph).
	if (bPassUsable)
	{
		const FVector2f MouseLocal(AllottedGeometry.AbsoluteToLocal(FSlateApplication::Get().GetCursorPos()));
		const FCursorGlyphState CursorState = ComputeCursorState(MouseLocal);
		if (IsDrawnGlyph(CursorState.Glyph))
		{
			PaintCursorGlyph(OutDrawElements, TopLayer + 1, AllottedGeometry, MouseLocal, CursorState.Glyph, CursorState.Angle);
			return TopLayer + 4;
		}
	}

	return TopLayer;
}

FCursorReply SCompositeTransform2DGizmo::QueryCursorReply(const FVector2f& InAbsolutePos) const
{
	const FVector2f Local(GetTickSpaceGeometry().AbsoluteToLocal(InAbsolutePos));
	return CursorReplyForGlyph(ComputeCursorState(Local).Glyph);
}

FCursorReply SCompositeTransform2DGizmo::CursorReplyForGlyph(ECursorGlyph InGlyph) const
{
	switch (InGlyph)
	{
	case ECursorGlyph::Translate:
		// Native 4-way move cursor, used everywhere a translate mode is live (replaces the old drawn 4-way arrow).
		return FCursorReply::Cursor(EMouseCursor::CardinalCross);
	case ECursorGlyph::ScaleNative:
	case ECursorGlyph::ScaleAxisX:
		// Native horizontal resize cursor (open-space scale, and the left/right box-edge X-scale strut).
		return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
	case ECursorGlyph::ScaleAxisY:
		// Native vertical resize cursor for the top/bottom box-edge Y-scale strut.
		return FCursorReply::Cursor(EMouseCursor::ResizeUpDown);
	case ECursorGlyph::ScaleDiagNWSE:
		// Native NW-SE diagonal resize cursor (corner scale).
		return FCursorReply::Cursor(EMouseCursor::ResizeSouthEast);
	case ECursorGlyph::ScaleDiagNESW:
		// Native NE-SW diagonal resize cursor (corner scale).
		return FCursorReply::Cursor(EMouseCursor::ResizeSouthWest);
	case ECursorGlyph::Scale:
	case ECursorGlyph::Rotate:
	case ECursorGlyph::CornerRotate:
		// Hide the OS cursor; OnPaint draws the custom glyph at the pointer.
		return FCursorReply::Cursor(EMouseCursor::None);
	default:
		return FCursorReply::Unhandled();
	}
}

TOptional<SCompositeTransform2DGizmo::EHandle> SCompositeTransform2DGizmo::ResolveCentralClusterHit(const FVector2f& InLocalPos) const
{
	const FVector2f Center = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::Center)));
	const float Angle = GetScreenRotationAngle(EHandle::Center);

	// Into frame-local space (un-rotate about the center) so the rotated arms test as axis-aligned.
	const FVector2f D = InLocalPos - Center;
	const float CosA = FMath::Cos(Angle);
	const float SinA = FMath::Sin(Angle);
	const FVector2f F(D.X * CosA + D.Y * SinA, -D.X * SinA + D.Y * CosA);

	// Center node (free translate) — highest priority.
	const float HalfNode = CenterHandleSize * 0.5f;
	if (FMath::Abs(F.X) <= HalfNode && FMath::Abs(F.Y) <= HalfNode)
	{
		return EHandle::Center;
	}

	// Crosshair arms (per-axis translate), checked before the box edges so they win where they cross.
	const float HalfT = CrosshairArmHitThickness * 0.5f;
	const FVector2f ArmOuter = GetCrosshairArmOuter();
	if (FMath::Abs(F.Y) <= HalfT && FMath::Abs(F.X) >= CenterCrosshairArmInner && FMath::Abs(F.X) <= ArmOuter.X)
	{
		return EHandle::CrosshairX;
	}
	if (FMath::Abs(F.X) <= HalfT && FMath::Abs(F.Y) >= CenterCrosshairArmInner && FMath::Abs(F.Y) <= ArmOuter.Y)
	{
		return EHandle::CrosshairY;
	}

	// The box outline scales: a left/right edge scales X, a top/bottom edge scales Y, corners scale uniformly.
	// The interior — everything clear of the outline bands — is free translate, so dragging (not scaling) is the
	// default action anywhere inside the box up to the scale outline.
	const FVector2f HalfBox = GetCenterScaleBoxExtent() * 0.5f;
	constexpr float EdgeBand = 12.0f;     // grab tolerance around an edge line
	constexpr float CornerBand = 26.0f;   // distance from a corner that stays uniform
	if (FMath::Abs(F.X) <= HalfBox.X + EdgeBand && FMath::Abs(F.Y) <= HalfBox.Y + EdgeBand)
	{
		const bool bNearLeftRight = FMath::Abs(FMath::Abs(F.X) - HalfBox.X) <= EdgeBand;
		const bool bNearTopBottom = FMath::Abs(FMath::Abs(F.Y) - HalfBox.Y) <= EdgeBand;
		if (bNearLeftRight && FMath::Abs(F.Y) <= HalfBox.Y - CornerBand)
		{
			return EHandle::BoxScaleX;
		}
		if (bNearTopBottom && FMath::Abs(F.X) <= HalfBox.X - CornerBand)
		{
			return EHandle::BoxScaleY;
		}
		if (bNearLeftRight || bNearTopBottom)
		{
			return EHandle::CenterScale;   // corner: uniform scale from center
		}
		return EHandle::Center;            // interior: free translate (default action)
	}

	return TOptional<EHandle>();
}

TOptional<SCompositeTransform2DGizmo::EHandle> SCompositeTransform2DGizmo::CentralClusterHandleAtAbsolute(const FVector2f& InAbsolutePos) const
{
	return ResolveCentralClusterHit(FVector2f(GetTickSpaceGeometry().AbsoluteToLocal(InAbsolutePos)));
}

TOptional<SCompositeTransform2DGizmo::EHandle> SCompositeTransform2DGizmo::HandleAtLocal(const FVector2f& InLocalPos) const
{
	// Iterate in canvas add-order so the topmost (last-added) wins on overlap. CenterScale is the bottom-most
	// (its bounding square is large); every precise handle is listed after it and overrides it, with the
	// small Center translate node winning the very center.
	static const EHandle Order[] =
	{
		EHandle::CenterScale,
		EHandle::TopLeft, EHandle::TopRight, EHandle::BottomRight, EHandle::BottomLeft,
		EHandle::EdgeTop, EHandle::EdgeRight, EHandle::EdgeBottom, EHandle::EdgeLeft,
		EHandle::Center, EHandle::Rotation,
	};

	TOptional<EHandle> Hit;
	for (const EHandle Handle : Order)
	{
		// The central cluster (box + rotated arms) resolves precisely rather than by its bounding-square slot.
		if (Handle == EHandle::CenterScale)
		{
			if (const TOptional<EHandle> Central = ResolveCentralClusterHit(InLocalPos))
			{
				Hit = Central.GetValue();
			}
			continue;
		}

		const FVector2f Center = GetHandleCenter(Handle);
		const FVector2D Size = GetHandleSlotSize(Handle);
		if (FMath::Abs(InLocalPos.X - Center.X) <= Size.X * 0.5f && FMath::Abs(InLocalPos.Y - Center.Y) <= Size.Y * 0.5f)
		{
			Hit = Handle;
		}
	}
	return Hit;
}

SCompositeTransform2DGizmo::FCursorGlyphState SCompositeTransform2DGizmo::ComputeCursorState(const FVector2f& InMouseLocal) const
{
	const UCompositePassTransform2D* PassPtr = Pass.Get();
	if (!PassPtr || !PassPtr->GetIsEnabled() || !IsCompositeCameraPiloted())
	{
		return FCursorGlyphState{};
	}

	// Screen angle from the rotation pivot (or frame center) out to a corner — orients the scale arrow
	// along the corner's diagonal and the corner-rotate arc radially outward from the pivot.
	auto CornerAngle = [this, PassPtr](EHandle Corner, bool bFromPivot) -> float
	{
		FVector2f Origin;
		if (bFromPivot)
		{
			Origin = GetPivotLocalPos();
		}
		else
		{
			Origin = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::Center)));
		}
		const FVector2f Dir = GetHandleCenter(Corner) - Origin;
		return Dir.IsNearlyZero() ? 0.0f : FMath::Atan2(Dir.Y, Dir.X);
	};

	// Screen angle from the image center out to the mouse — orients the center-scale arrow radially
	// (so it reads as "scale outward from center").
	auto CenterToMouseAngle = [this, &InMouseLocal]() -> float
	{
		const FVector2f Center = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::Center)));
		const FVector2f Dir = InMouseLocal - Center;
		return Dir.IsNearlyZero() ? 0.0f : FMath::Atan2(Dir.Y, Dir.X);
	};

	// Maps a screen angle to the nearest native resize cursor (H / V / either diagonal) — shared by the frame
	// corners and the box corners so a rotated handle still shows a sensible resize cursor.
	auto ResizeGlyphForAngle = [](float InAngleRad) -> ECursorGlyph
	{
		float Deg = FMath::Fmod(FMath::RadiansToDegrees(InAngleRad), 180.0f);
		if (Deg < 0.0f) { Deg += 180.0f; }
		if (Deg < 22.5f || Deg >= 157.5f) { return ECursorGlyph::ScaleAxisX; }     // horizontal
		if (Deg < 67.5f)                  { return ECursorGlyph::ScaleDiagNWSE; }   // \ (down-right)
		if (Deg < 112.5f)                 { return ECursorGlyph::ScaleAxisY; }      // vertical
		return ECursorGlyph::ScaleDiagNESW;                                         // / (down-left)
	};

	// Center-scale box cursor: a native resize cursor (H / V / diagonal) chosen by the cursor's direction from
	// the image center, for both the interior and the corners — no drawn glyph.
	auto CenterScaleGlyph = [&]() -> FCursorGlyphState
	{
		return FCursorGlyphState{ ResizeGlyphForAngle(CenterToMouseAngle()), 0.0f };
	};

	auto GlyphForHandle = [&](EHandle Handle, bool bRotateModifier) -> FCursorGlyphState
	{
		if (Handle == EHandle::Center)
		{
			return { ECursorGlyph::Translate, 0.0f };   // free translate -> 4-way move
		}
		if (Handle == EHandle::CrosshairX || Handle == EHandle::BoxScaleX)
		{
			// X crosshair / left-right box edge: resize cursor following the frame's on-screen X direction, so a
			// rotated frame shows the correct cursor (e.g. vertical resize once rotated 90 degrees).
			return FCursorGlyphState{ ResizeGlyphForAngle(GetScreenRotationAngle(Handle)), 0.0f };
		}
		if (Handle == EHandle::CrosshairY || Handle == EHandle::BoxScaleY)
		{
			// Y crosshair / top-bottom box edge: the X direction turned 90 degrees.
			return FCursorGlyphState{ ResizeGlyphForAngle(GetScreenRotationAngle(Handle) + UE_HALF_PI), 0.0f };
		}
		if (Handle == EHandle::CenterScale)
		{
			return CenterScaleGlyph();
		}
		if (Handle == EHandle::Rotation)
		{
			return { ECursorGlyph::Rotate, 0.0f };
		}
		if (IsCornerHandle(Handle))
		{
			if (bRotateModifier)
			{
				return FCursorGlyphState{ ECursorGlyph::CornerRotate, CornerAngle(Handle, /*bFromPivot*/ true) };
			}
			// Scale: the nearest native resize cursor for the corner's on-screen direction (rotation-aware).
			return FCursorGlyphState{ ResizeGlyphForAngle(CornerAngle(Handle, /*bFromPivot*/ false)), 0.0f };
		}
		return FCursorGlyphState{};   // Edge handles keep their native crop/softness cursors.
	};

	// Mid-drag: the active handle (and the latched corner-rotate flag) decides the glyph. The open-space
	// scale uses the native horizontal-resize cursor, not the drawn diagonal glyph.
	if (ActiveHandle.IsSet())
	{
		// The center-scale box: diagonal resize at the corners, radial scale glyph in the interior (checked
		// before the open-space catcher, which also sets bCatcherCenterScale but wants ScaleNative instead).
		if (ActiveHandle.GetValue() == EHandle::CenterScale)
		{
			return CenterScaleGlyph();
		}
		if (bCatcherCenterScale)
		{
			return FCursorGlyphState{ ECursorGlyph::ScaleNative, 0.0f };
		}
		return GlyphForHandle(ActiveHandle.GetValue(), bCornerRotate);
	}

	const FModifierKeysState Mods = FSlateApplication::Get().GetModifierKeys();

	// Idle hover over a handle: Ctrl over a corner previews the corner-rotate gesture.
	const TOptional<EHandle> Hovered = HandleAtLocal(InMouseLocal);
	if (Hovered.IsSet())
	{
		return GlyphForHandle(Hovered.GetValue(), Mods.IsControlDown());
	}

	// Ctrl catcher armed over open viewport: same gesture map as the click dispatch (ResolveCatcherGesture).
	if (GetVisibility() == EVisibility::Visible && Mods.IsControlDown())
	{
		switch (ResolveCatcherGesture(Mods.IsShiftDown(), Mods.IsAltDown()))
		{
		case ECatcherGesture::Rotate:      return FCursorGlyphState{ ECursorGlyph::Rotate, 0.0f };
		case ECatcherGesture::CenterScale: return FCursorGlyphState{ ECursorGlyph::ScaleNative, 0.0f };
		case ECatcherGesture::Translate:
		default:                           return FCursorGlyphState{ ECursorGlyph::Translate, 0.0f };
		}
	}

	return FCursorGlyphState{};
}

void SCompositeTransform2DGizmo::PaintCursorGlyph(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry, const FVector2f& InCenter, ECursorGlyph InGlyph, float InAngleRad) const
{
	const float CosA = FMath::Cos(InAngleRad);
	const float SinA = FMath::Sin(InAngleRad);
	// Overall glyph scale, applied to the local shape coordinates before rotation.
	constexpr float GlyphScale = 1.25f;
	auto ToLocal = [&](const FVector2f& P)
	{
		const FVector2f S = P * GlyphScale;
		return InCenter + FVector2f(S.X * CosA - S.Y * SinA, S.X * SinA + S.Y * CosA);
	};

	const FPaintGeometry PaintGeometry = AllottedGeometry.ToPaintGeometry();

	// Shared white-box brush resource for the solid filled arrowheads (MakeCustomVerts gives a crisp apex).
	// The brush pointer is stable for the app lifetime, so resolve the style lookup once; the render
	// resource handle is re-fetched per paint since it can be invalidated by a renderer/device reset.
	static const FSlateBrush* const WhiteBrush = FCoreStyle::Get().GetBrush("GenericWhiteBox");
	const FSlateResourceHandle Handle = WhiteBrush->GetRenderingResource();
	const FSlateShaderResourceProxy* Proxy = Handle.GetResourceProxy();
	const FVector2f UV = Proxy ? FVector2f(Proxy->StartUV + 0.5f * Proxy->SizeUV) : FVector2f::ZeroVector;

	auto EmitTri = [&](const FVector2f& A, const FVector2f& B, const FVector2f& C, const FColor& Col, int32 Layer)
	{
		TArray<FSlateVertex> Verts;
		Verts.Reserve(3);
		for (const FVector2f& P : { A, B, C })
		{
			Verts.AddZeroed();
			FSlateVertex& V = Verts.Last();
			const FVector2D Abs = AllottedGeometry.LocalToAbsolute(FVector2D(P));
			V.Position[0] = static_cast<float>(Abs.X);
			V.Position[1] = static_cast<float>(Abs.Y);
			V.TexCoords[0] = UV.X; V.TexCoords[1] = UV.Y; V.TexCoords[2] = 1.0f; V.TexCoords[3] = 1.0f;
			V.Color = Col;
		}
		static const TArray<SlateIndex> Indices = { 0, 1, 2 };
		FSlateDrawElement::MakeCustomVerts(OutDrawElements, Layer, Handle, Verts, Indices, nullptr, 0, 0);
	};

	// Filled-triangle arrowhead (tip at TipGlyph, pointing DirGlyph) over a dark halo triangle; shared by the
	// scale and rotate cursors. BaseExtend pushes the base back along -Dir so the head overlaps the shaft/arc it
	// caps (otherwise the arc's halo shows through the seam). HaloWidth is the uniform outline width.
	auto DrawFilledArrow = [&](const FVector2f& TipGlyph, const FVector2f& DirGlyph, float Len, float Half,
		float BaseExtend = 0.0f, float HaloWidth = GlyphHaloWidth)
	{
		const FVector2f D = DirGlyph.GetSafeNormal();
		const FVector2f N(-D.Y, D.X);
		const FVector2f TipP = ToLocal(TipGlyph);
		const FVector2f BaseL = ToLocal(TipGlyph - D * (Len + BaseExtend) + N * Half);
		const FVector2f BaseR = ToLocal(TipGlyph - D * (Len + BaseExtend) - N * Half);

		// Expand one triangle vertex outward along its angle bisector so every edge is offset by exactly Width —
		// a uniform-width outline. (Offsetting the verts along fixed axes instead thins the halo toward the sharp
		// tip, which reads as a taper.)
		auto ExpandVertex = [](const FVector2f& V, const FVector2f& Adj1, const FVector2f& Adj2, float Width) -> FVector2f
		{
			const FVector2f U1 = (Adj1 - V).GetSafeNormal();
			const FVector2f U2 = (Adj2 - V).GetSafeNormal();
			FVector2f Inward = U1 + U2;   // points into the triangle (mean of the two edge directions out of V)
			if (Inward.SizeSquared() < UE_KINDA_SMALL_NUMBER) { return V; }
			Inward = Inward.GetSafeNormal();
			const float SinHalf = FMath::Abs(FVector2f::CrossProduct(U1, Inward));   // sin(half the interior angle)
			const float Dist = (SinHalf > UE_KINDA_SMALL_NUMBER) ? (Width / SinHalf) : Width;
			return V - Inward * Dist;
		};

		const FVector2f HaloTip = ExpandVertex(TipP, BaseL, BaseR, HaloWidth);
		const FVector2f HaloL = ExpandVertex(BaseL, TipP, BaseR, HaloWidth);
		const FVector2f HaloR = ExpandVertex(BaseR, TipP, BaseL, HaloWidth);

		// Halo on the shared LayerId (with the shaft/arc halo), white fill on LayerId+1 (with the shaft/arc core),
		// so every white draws above every black. MakeCustomVerts triangles have hard (aliased) edges, so trace
		// each silhouette with a 1px anti-aliased stroke of the same colour to smooth it.
		EmitTri(HaloTip, HaloL, HaloR, GlyphHaloColor.ToFColor(true), LayerId);
		EmitTri(TipP, BaseL, BaseR, FColor::White, LayerId + 1);

		const TArray<FVector2f> HaloLoop = { HaloTip, HaloL, HaloR, HaloTip };
		const TArray<FVector2f> FillLoop = { TipP, BaseL, BaseR, TipP };
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, PaintGeometry, HaloLoop, ESlateDrawEffect::None, GlyphHaloColor, /*bAntialias*/ true, /*Thickness*/ 1.0f);
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, PaintGeometry, FillLoop, ESlateDrawEffect::None, FLinearColor::White, /*bAntialias*/ true, /*Thickness*/ 1.0f);
	};

	// Same arrowhead size on every cursor that uses one — bold, to match the reference icons.
	constexpr float HeadLen = 8.5f, HeadHalf = 5.5f;

	if (InGlyph == ECursorGlyph::Scale)
	{
		// Double-thick shaft + solid arrowheads along the corner diagonal.
		constexpr float TipDist = 12.0f, ShaftEnd = 6.5f;
		const TArray<FVector2f> Shaft = { ToLocal(FVector2f(-ShaftEnd, 0.0f)), ToLocal(FVector2f(ShaftEnd, 0.0f)) };
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, PaintGeometry, Shaft, ESlateDrawEffect::None, GlyphHaloColor, /*bAntialias*/ true, /*Thickness*/ 8.0f);
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, PaintGeometry, Shaft, ESlateDrawEffect::None, FLinearColor::White, /*bAntialias*/ true, /*Thickness*/ 4.0f);
		DrawFilledArrow(FVector2f(TipDist, 0.0f), FVector2f(1.0f, 0.0f), HeadLen, HeadHalf);
		DrawFilledArrow(FVector2f(-TipDist, 0.0f), FVector2f(-1.0f, 0.0f), HeadLen, HeadHalf);
		return;
	}

	if (InGlyph == ECursorGlyph::Rotate || InGlyph == ECursorGlyph::CornerRotate)
	{
		const bool bCorner = (InGlyph == ECursorGlyph::CornerRotate);
		constexpr float Radius = 9.0f;
		// Rotate: a near-full ring with one arrowhead. Corner-rotate: a short arc symmetric about local +X
		// (so it bulges radially outward once rotated to the corner) with a head at each end.
		const float Start = bCorner ? FMath::DegreesToRadians(-65.0f) : FMath::DegreesToRadians(40.0f);
		const float Sweep = bCorner ? FMath::DegreesToRadians(130.0f) : FMath::DegreesToRadians(290.0f);
		constexpr int32 Segments = 22;

		// Small, stubby arrowhead for a light rotate glyph: ~33% smaller again and shorter relative to its width
		// (length cut more than half-width) so it reads as less pointy.
		const float RotHeadLen = HeadLen * 0.374f;
		const float RotHeadHalf = HeadHalf * 0.55f;

		TArray<FVector2f> Arc;
		Arc.Reserve(Segments + 1);
		for (int32 Index = 0; Index <= Segments; ++Index)
		{
			const float A = Start + Sweep * static_cast<float>(Index) / static_cast<float>(Segments);
			Arc.Add(ToLocal(FVector2f(Radius * FMath::Cos(A), Radius * FMath::Sin(A))));
		}

		// The white core spans the arc exactly; the black halo runs a touch past the tail (Start) on the
		// single-headed cursor so it caps the core's open end with a terminator. The corner cursor has a head at
		// both ends, so its halo matches the core.
		TArray<FVector2f> HaloArc = Arc;
		if (!bCorner)
		{
			const float TailAngle = Start - FMath::DegreesToRadians(12.0f);
			HaloArc.Insert(ToLocal(FVector2f(Radius * FMath::Cos(TailAngle), Radius * FMath::Sin(TailAngle))), 0);
		}
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, PaintGeometry, HaloArc, ESlateDrawEffect::None, GlyphHaloColor, /*bAntialias*/ true, /*Thickness*/ 9.5f);
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, PaintGeometry, Arc, ESlateDrawEffect::None, FLinearColor::White, /*bAntialias*/ true, /*Thickness*/ 5.5f);

		// Filled-triangle arrowhead(s) capping the arc end(s), tangent to the circle and continuing the curve
		// off each tip. Placed so the BASE sits on the arc terminus and the tip extends one head-length beyond
		// (apex = arcEnd + Dir*HeadLen). The circular cursor reads as a clockwise curved arrow; the
		// corner-rotate as a double-headed (diverging) curved arrow.
		{
			const float A = Start + Sweep;
			const FVector2f ArcEnd(Radius * FMath::Cos(A), Radius * FMath::Sin(A));
			FVector2f Dir(-FMath::Sin(A), FMath::Cos(A));
			// The circular cursor's single head has a 25% wider base (length/angle unchanged); the corner cursor
			// keeps the base width shared with its second head below.
			float HeadHalfHere = RotHeadHalf;
			if (!bCorner)
			{
				// Tilt the single arrowhead 20 degrees anticlockwise about the arc end (screen space is Y-down,
				// so a visually anticlockwise turn is a negative angle).
				Dir = FQuat2D(FMath::DegreesToRadians(-20.0f)).TransformPoint(Dir);
				HeadHalfHere = RotHeadHalf * 1.25f;
			}
			DrawFilledArrow(ArcEnd + Dir * RotHeadLen, Dir, RotHeadLen, HeadHalfHere, /*BaseExtend*/ 4.0f, /*HaloWidth*/ 1.6f);
		}
		if (bCorner)
		{
			const float A = Start;
			const FVector2f ArcEnd(Radius * FMath::Cos(A), Radius * FMath::Sin(A));
			const FVector2f Dir(FMath::Sin(A), -FMath::Cos(A));
			DrawFilledArrow(ArcEnd + Dir * RotHeadLen, Dir, RotHeadLen, RotHeadHalf, /*BaseExtend*/ 4.0f, /*HaloWidth*/ 1.6f);
		}
		return;
	}
}

FVector2f SCompositeTransform2DGizmo::GetPivotLocalPos() const
{
	return OutputUVToLocal(GetTransform().GetOutputUVPivot());
}

void SCompositeTransform2DGizmo::PaintPivotCrosshair(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry, float InOpacity) const
{
	const FVector2f C = GetPivotLocalPos();
	const FPaintGeometry Geo = AllottedGeometry.ToPaintGeometry();

	constexpr float Ring = 6.0f;
	constexpr float ArmInner = 3.5f;   // gap from center so the ring reads
	constexpr float ArmOuter = 12.0f;  // cross-arm reach

	TArray<TArray<FVector2f>> Strokes;

	// Ring.
	{
		constexpr int32 Segments = 24;
		TArray<FVector2f> Circle;
		Circle.Reserve(Segments + 1);
		for (int32 Index = 0; Index <= Segments; ++Index)
		{
			const float A = (2.0f * UE_PI * Index) / Segments;
			Circle.Add(C + FVector2f(Ring * FMath::Cos(A), Ring * FMath::Sin(A)));
		}
		Strokes.Add(Circle);
	}

	// Four cross arms with a gap through the center.
	Strokes.Add({ C + FVector2f(-ArmOuter, 0.0f), C + FVector2f(-ArmInner, 0.0f) });
	Strokes.Add({ C + FVector2f(ArmInner, 0.0f), C + FVector2f(ArmOuter, 0.0f) });
	Strokes.Add({ C + FVector2f(0.0f, -ArmOuter), C + FVector2f(0.0f, -ArmInner) });
	Strokes.Add({ C + FVector2f(0.0f, ArmInner), C + FVector2f(0.0f, ArmOuter) });

	const FLinearColor Halo(0.0f, 0.0f, 0.0f, 0.85f * InOpacity);
	const FLinearColor Core(1.0f, 1.0f, 1.0f, InOpacity);
	for (const TArray<FVector2f>& Stroke : Strokes)
	{
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, Geo, Stroke, ESlateDrawEffect::None, Halo, /*bAntialias*/ true, /*Thickness*/ 3.5f);
	}
	for (const TArray<FVector2f>& Stroke : Strokes)
	{
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, Geo, Stroke, ESlateDrawEffect::None, Core, /*bAntialias*/ true, /*Thickness*/ 1.5f);
	}
}

void SCompositeTransform2DGizmo::PaintRotationHandleGlyph(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry, const FVector2f& InLocalCenter, float InAngleRad) const
{
	// Reuse the rotate cursor art (circular arrow) so the idle handle reads unmistakably as a rotate control.
	PaintCursorGlyph(OutDrawElements, LayerId, AllottedGeometry, InLocalCenter, ECursorGlyph::Rotate, InAngleRad);
}

bool SCompositeTransform2DGizmo::IsRotationActive() const
{
	if (!ActiveHandle.IsSet())
	{
		return false;
	}
	const EHandle Active = ActiveHandle.GetValue();
	// The empty-space Ctrl catcher rotate starts a drag on EHandle::Rotation (capturing the root); a Ctrl+corner
	// drag rotates via a corner handle with bCornerRotate latched.
	return Active == EHandle::Rotation || (IsCornerHandle(Active) && bCornerRotate);
}

void SCompositeTransform2DGizmo::PaintCentralCluster(FSlateWindowElementList& OutDrawElements, int32 InHaloLayer, int32 InCoreLayer, const FGeometry& AllottedGeometry) const
{
	const FVector2f C = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::Center)));
	const float Angle = GetScreenRotationAngle(EHandle::Center);
	const float CosA = FMath::Cos(Angle);
	const float SinA = FMath::Sin(Angle);
	auto P = [&](float X, float Y) { return C + FVector2f(X * CosA - Y * SinA, X * SinA + Y * CosA); };

	// Shared white-box brush for the filled quad-bars (crisp square caps that join cleanly at corners).
	static const FSlateBrush* const WhiteBrush = FCoreStyle::Get().GetBrush("GenericWhiteBox");
	const FSlateResourceHandle Handle = WhiteBrush->GetRenderingResource();
	const FSlateShaderResourceProxy* Proxy = Handle.GetResourceProxy();
	const FVector2f UV = Proxy ? FVector2f(Proxy->StartUV + 0.5f * Proxy->SizeUV) : FVector2f::ZeroVector;

	auto EmitTri = [&](const FVector2f& A, const FVector2f& B, const FVector2f& Tri, const FColor& Col, int32 Layer)
	{
		TArray<FSlateVertex> Verts;
		Verts.Reserve(3);
		for (const FVector2f& Pt : { A, B, Tri })
		{
			Verts.AddZeroed();
			FSlateVertex& V = Verts.Last();
			const FVector2D Abs = AllottedGeometry.LocalToAbsolute(FVector2D(Pt));
			V.Position[0] = static_cast<float>(Abs.X);
			V.Position[1] = static_cast<float>(Abs.Y);
			V.TexCoords[0] = UV.X; V.TexCoords[1] = UV.Y; V.TexCoords[2] = 1.0f; V.TexCoords[3] = 1.0f;
			V.Color = Col;
		}
		static const TArray<SlateIndex> Indices = { 0, 1, 2 };
		FSlateDrawElement::MakeCustomVerts(OutDrawElements, Layer, Handle, Verts, Indices, nullptr, 0, 0);
	};

	// A thick line segment as a filled quad with square caps (extended half-thickness past each end, so
	// perpendicular bars overlap into a clean solid corner — no gap, no protruding nub).
	auto DrawBar = [&](const FVector2f& A, const FVector2f& B, float Thickness, const FColor& Col, int32 Layer)
	{
		FVector2f Dir = B - A;
		if (!Dir.Normalize())
		{
			return;
		}
		const FVector2f Perp(-Dir.Y, Dir.X);
		const float H = Thickness * 0.5f;
		const FVector2f A2 = A - Dir * H;
		const FVector2f B2 = B + Dir * H;
		const FVector2f P0 = A2 + Perp * H;
		const FVector2f P1 = B2 + Perp * H;
		const FVector2f P2 = B2 - Perp * H;
		const FVector2f P3 = A2 - Perp * H;
		EmitTri(P0, P1, P2, Col, Layer);
		EmitTri(P0, P2, P3, Col, Layer);
	};

	const FVector2f HalfBox = GetCenterScaleBoxExtent() * 0.5f;
	const FVector2f ArmOuter = GetCrosshairArmOuter();
	const float In = CenterCrosshairArmInner;

	// Snap corners to the pixel grid so the (un-antialiased) dark border renders as a consistent 1px on
	// every edge instead of 1px on one side and 2px on the other from sub-pixel positioning.
	auto Snap = [](const FVector2f& V) { return FVector2f(FMath::RoundToFloat(V.X), FMath::RoundToFloat(V.Y)); };
	const FVector2f BTL = Snap(P(-HalfBox.X, -HalfBox.Y));
	const FVector2f BTR = Snap(P( HalfBox.X, -HalfBox.Y));
	const FVector2f BBR = Snap(P( HalfBox.X,  HalfBox.Y));
	const FVector2f BBL = Snap(P(-HalfBox.X,  HalfBox.Y));

	// Hot element: the one being dragged, or (idle) the one under the cursor.
	TOptional<EHandle> Hot;
	if (ActiveHandle.IsSet())
	{
		const EHandle Active = ActiveHandle.GetValue();
		if (IsCrosshairHandle(Active) || IsBoxScaleHandle(Active) || Active == EHandle::CenterScale || Active == EHandle::Center)
		{
			Hot = Active;
		}
	}
	else
	{
		const FVector2f MouseLocal(GetTickSpaceGeometry().AbsoluteToLocal(FSlateApplication::Get().GetCursorPos()));
		Hot = ResolveCentralClusterHit(MouseLocal);
	}

	// Highlighting:
	//  - uniform scale (box interior/corner) lights all four edges;
	//  - an edge strut lights only its parallel pair (left/right for X, top/bottom for Y);
	//  - the center node (translate) lights the crosshair arms instead of the box.
	const bool bUniformHot = Hot.IsSet() && Hot.GetValue() == EHandle::CenterScale;
	const bool bScaleXHot = Hot.IsSet() && Hot.GetValue() == EHandle::BoxScaleX;
	const bool bScaleYHot = Hot.IsSet() && Hot.GetValue() == EHandle::BoxScaleY;
	const bool bCenterHot = Hot.IsSet() && Hot.GetValue() == EHandle::Center;
	const bool bArmXHot = bCenterHot || (Hot.IsSet() && Hot.GetValue() == EHandle::CrosshairX);
	const bool bArmYHot = bCenterHot || (Hot.IsSet() && Hot.GetValue() == EHandle::CrosshairY);

	// Fixed line weight: a 1px white core inside a 1px dark border each side (halo = core + 2).
	const float Core = GizmoLineCoreThickness;
	const float Halo = Core + 2.0f;

	const FColor Black = FLinearColor(0.0f, 0.0f, 0.0f, 0.85f).ToFColor(true);
	const FColor White = FColor::White;
	const FColor Highlight = HandleHoveredColor.ToFColor(true);
	const FColor VertEdgeCore = (bUniformHot || bScaleXHot) ? Highlight : White;   // left/right edges scale X
	const FColor HorzEdgeCore = (bUniformHot || bScaleYHot) ? Highlight : White;   // top/bottom edges scale Y

	struct FArm { FVector2f A; FVector2f B; EHandle Axis; };
	const FArm Arms[] =
	{
		{ P(In, 0.0f),  P(ArmOuter.X, 0.0f),  EHandle::CrosshairX },
		{ P(-In, 0.0f), P(-ArmOuter.X, 0.0f), EHandle::CrosshairX },
		{ P(0.0f, In),  P(0.0f, ArmOuter.Y),  EHandle::CrosshairY },
		{ P(0.0f, -In), P(0.0f, -ArmOuter.Y), EHandle::CrosshairY },
	};

	// ---- Halo pass: every dark line on the lower layer ----
	DrawBar(BTL, BTR, Halo, Black, InHaloLayer);
	DrawBar(BTR, BBR, Halo, Black, InHaloLayer);
	DrawBar(BBR, BBL, Halo, Black, InHaloLayer);
	DrawBar(BBL, BTL, Halo, Black, InHaloLayer);
	for (const FArm& Arm : Arms)
	{
		DrawBar(Arm.A, Arm.B, Halo, Black, InHaloLayer);
	}

	// ---- Core pass: every white/highlight line on the upper layer (so it wins every crossing) ----
	DrawBar(BTL, BTR, Core, HorzEdgeCore, InCoreLayer);   // top
	DrawBar(BTR, BBR, Core, VertEdgeCore, InCoreLayer);   // right
	DrawBar(BBR, BBL, Core, HorzEdgeCore, InCoreLayer);   // bottom
	DrawBar(BBL, BTL, Core, VertEdgeCore, InCoreLayer);   // left
	for (const FArm& Arm : Arms)
	{
		const bool bHotArm = (Arm.Axis == EHandle::CrosshairX) ? bArmXHot : bArmYHot;
		DrawBar(Arm.A, Arm.B, Core, bHotArm ? Highlight : White, InCoreLayer);
	}

	// Center translate node: a small filled square with a 2px dark edge, matching the corner handles. It draws at
	// 1.5x size while sitting at its default (un-translated) position — a clearer initial grab target before the
	// image has been moved — and lights gold when hovered/dragged like the other handles.
	{
		const UCompositePassTransform2D* PassPtr = Pass.Get();
		const bool bAtDefault = !PassPtr || PassPtr->Translation.IsNearlyZero();
		const float NodeDraw = bAtDefault ? CenterNodeDrawSize * 1.5f : CenterNodeDrawSize;
		const FVector2D NodeBlack(NodeDraw, NodeDraw);
		const FVector2D NodeWhite(NodeDraw - 4.0f, NodeDraw - 4.0f);
		const FLinearColor NodeCore = bCenterHot ? HandleHoveredColor : HandleColor;
		FSlateDrawElement::MakeBox(
			OutDrawElements, InHaloLayer,
			AllottedGeometry.ToPaintGeometry(NodeBlack, FSlateLayoutTransform(FVector2D(C) - NodeBlack * 0.5)),
			WhiteBrush, ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, 0.85f));
		FSlateDrawElement::MakeBox(
			OutDrawElements, InCoreLayer,
			AllottedGeometry.ToPaintGeometry(NodeWhite, FSlateLayoutTransform(FVector2D(C) - NodeWhite * 0.5)),
			WhiteBrush, ESlateDrawEffect::None, NodeCore);
	}
}

void SCompositeTransform2DGizmo::PaintReadout(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry, const FString& InText, const FVector2f& InAnchorCenter) const
{
	// A dark rounded box with white text, matching the editor transform gizmos' value readout
	// (black 0.65 opacity, 4px radius, ~28px tall / 80px min width).
	const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", 10);
	const TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FVector2f TextSize(FontMeasure->Measure(InText, Font));
	const FVector2f Pad(12.0f, 7.0f);
	const FVector2f BoxSize(FMath::Max(TextSize.X + Pad.X * 2.0f, 80.0f), FMath::Max(TextSize.Y + Pad.Y * 2.0f, 28.0f));
	const FVector2f BoxPos = InAnchorCenter - BoxSize * 0.5f;
	const FVector2f TextPos = InAnchorCenter - TextSize * 0.5f;   // centered within the (min-width) box

	static const FSlateRoundedBoxBrush BoxBrush(FLinearColor(0.0f, 0.0f, 0.0f, 0.65f), 4.0f);
	FSlateDrawElement::MakeBox(
		OutDrawElements, LayerId,
		AllottedGeometry.ToPaintGeometry(FVector2D(BoxSize), FSlateLayoutTransform(FVector2D(BoxPos))),
		&BoxBrush, ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, 0.65f));
	FSlateDrawElement::MakeText(
		OutDrawElements, LayerId + 1,
		AllottedGeometry.ToPaintGeometry(FVector2D(TextSize), FSlateLayoutTransform(FVector2D(TextPos))),
		InText, Font, ESlateDrawEffect::None, FLinearColor::White);
}

void SCompositeTransform2DGizmo::PaintDragGuide(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry, const FVector2f& InStart, const FVector2f& InCurrent) const
{
	const FPaintGeometry Geo = AllottedGeometry.ToPaintGeometry();

	// Dashed guide line from the drag-start point to the cursor (black halo + white core so it reads on any plate).
	const FVector2f Delta = InCurrent - InStart;
	const float Len = Delta.Size();
	if (Len > 2.0f)
	{
		const FVector2f Unit = Delta / Len;
		constexpr float Dash = 5.0f;
		constexpr float Gap = 4.0f;
		for (float D = 0.0f; D < Len; D += Dash + Gap)
		{
			const TArray<FVector2f> Seg = { InStart + Unit * D, InStart + Unit * FMath::Min(D + Dash, Len) };
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId, Geo, Seg, ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, 0.8f), /*bAntialias*/ true, /*Thickness*/ 3.0f);
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, Geo, Seg, ESlateDrawEffect::None, FLinearColor::White, /*bAntialias*/ true, /*Thickness*/ 1.5f);
		}
	}

	// Yellow start dot with a dark edge (the color comes from the draw tint; see PaintReadout).
	static const FSlateRoundedBoxBrush DotOuter(FLinearColor::White, 5.0f);
	static const FSlateRoundedBoxBrush DotInner(FLinearColor::White, 3.5f);
	const FVector2D OuterSz(10.0, 10.0);
	const FVector2D InnerSz(7.0, 7.0);
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(OuterSz, FSlateLayoutTransform(FVector2D(InStart) - OuterSz * 0.5)), &DotOuter, ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, 0.85f));
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(InnerSz, FSlateLayoutTransform(FVector2D(InStart) - InnerSz * 0.5)), &DotInner, ESlateDrawEffect::None, FLinearColor(1.0f, 0.84f, 0.0f, 1.0f));
}

void SCompositeTransform2DGizmo::PaintRotationArc(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry, const FVector2f& InPivot, float InRadius, float InStartAngle, float InSweep) const
{
	if (InRadius < 4.0f || FMath::IsNearlyZero(InSweep))
	{
		return;
	}

	const int32 Segments = FMath::Clamp(FMath::CeilToInt(FMath::Abs(InSweep) / (UE_PI / 48.0f)), 2, 1024);
	auto Pt = [&](float Ang) { return InPivot + FVector2f(FMath::Cos(Ang), FMath::Sin(Ang)) * InRadius; };

	// Half-tone (screen-door) fill: small grey squares on a screen-aligned grid, clipped to the swept sector —
	// matching the engine rotation arc's dithered look. It only draws during a drag and batches every dot into
	// a single custom-verts call, so the dot count is cheap.
	static const FSlateBrush* const WhiteBrush = FCoreStyle::Get().GetBrush("GenericWhiteBox");
	const FSlateResourceHandle BrushHandle = WhiteBrush->GetRenderingResource();
	const FSlateShaderResourceProxy* Proxy = BrushHandle.GetResourceProxy();
	const FVector2f UV = Proxy ? FVector2f(Proxy->StartUV + 0.5f * Proxy->SizeUV) : FVector2f::ZeroVector;
	const FColor DotCol(70, 70, 70, 150);   // dark-grey screen-door dots; alpha < 255 lightens the arc (was 255 = opaque, 50% screen-door coverage)

	const float AbsSweep = FMath::Abs(InSweep);
	auto InSector = [&](const FVector2f& P) -> bool
	{
		const FVector2f D = P - InPivot;
		const float Dist = D.Size();
		if (Dist > InRadius || Dist < 1.0f)
		{
			return false;
		}
		if (AbsSweep >= 2.0f * UE_PI)
		{
			return true;
		}
		float A = FMath::Atan2(D.Y, D.X) - InStartAngle;
		if (InSweep < 0.0f)
		{
			A = -A;
		}
		A = FMath::Fmod(A, 2.0f * UE_PI);
		if (A < 0.0f)
		{
			A += 2.0f * UE_PI;
		}
		return A <= AbsSweep;
	};

	TArray<FSlateVertex> Verts;
	TArray<SlateIndex> Indices;
	auto AddCell = [&](const FVector2f& TopLeft, float Size)
	{
		const FVector2f Corners[4] =
		{
			TopLeft, TopLeft + FVector2f(Size, 0.0f), TopLeft + FVector2f(Size, Size), TopLeft + FVector2f(0.0f, Size),
		};
		const int32 Base = Verts.Num();
		for (const FVector2f& Corner : Corners)
		{
			Verts.AddZeroed();
			FSlateVertex& V = Verts.Last();
			const FVector2D Abs = AllottedGeometry.LocalToAbsolute(FVector2D(Corner));
			V.Position[0] = static_cast<float>(Abs.X);
			V.Position[1] = static_cast<float>(Abs.Y);
			V.TexCoords[0] = UV.X; V.TexCoords[1] = UV.Y; V.TexCoords[2] = 1.0f; V.TexCoords[3] = 1.0f;
			V.Color = DotCol;
		}
		Indices.Add(Base); Indices.Add(Base + 1); Indices.Add(Base + 2);
		Indices.Add(Base); Indices.Add(Base + 2); Indices.Add(Base + 3);
	};

	// Fine 1px checkerboard screen-door (50% coverage), pixel-aligned and clipped to the sector.
	constexpr float Cell = 1.0f;
	const float X0 = FMath::FloorToFloat((InPivot.X - InRadius) / Cell) * Cell;
	const float Y0 = FMath::FloorToFloat((InPivot.Y - InRadius) / Cell) * Cell;
	int32 J = 0;
	for (float Y = Y0; Y <= InPivot.Y + InRadius; Y += Cell, ++J)
	{
		int32 I = 0;
		for (float X = X0; X <= InPivot.X + InRadius; X += Cell, ++I)
		{
			if (((I + J) & 1) == 0)
			{
				continue;   // checkerboard
			}
			if (InSector(FVector2f(X + Cell * 0.5f, Y + Cell * 0.5f)))
			{
				AddCell(FVector2f(X, Y), Cell);
			}
		}
	}
	if (Indices.Num() > 0)
	{
		FSlateDrawElement::MakeCustomVerts(OutDrawElements, LayerId, BrushHandle, Verts, Indices, nullptr, 0, 0);
	}

	// Outline: the two pivot radii plus the arc edge (white core over a dark halo).
	TArray<FVector2f> Outline;
	Outline.Reserve(Segments + 3);
	Outline.Add(InPivot);
	for (int32 Index = 0; Index <= Segments; ++Index)
	{
		Outline.Add(Pt(InStartAngle + InSweep * (static_cast<float>(Index) / static_cast<float>(Segments))));
	}
	Outline.Add(InPivot);
	const FPaintGeometry Geo = AllottedGeometry.ToPaintGeometry();
	// Gold outline + start/finish radii, matching the engine screen-rotation color (ScreenAxisColor), over a dark halo.
	const FLinearColor Gold(0.76f, 0.72f, 0.14f, 1.0f);
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, Geo, Outline, ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, 0.6f), /*bAntialias*/ true, /*Thickness*/ 3.0f);
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, Geo, Outline, ESlateDrawEffect::None, Gold, /*bAntialias*/ true, /*Thickness*/ 1.5f);
}

FVector2f SCompositeTransform2DGizmo::GetCornerInputUV(EHandle InHandle)
{
	switch (InHandle)
	{
	case EHandle::TopLeft:     return FVector2f(0.0f, 0.0f);
	case EHandle::TopRight:    return FVector2f(1.0f, 0.0f);
	case EHandle::BottomRight: return FVector2f(1.0f, 1.0f);
	case EHandle::BottomLeft:  return FVector2f(0.0f, 1.0f);
	case EHandle::EdgeTop:     return FVector2f(0.5f, 0.0f);
	case EHandle::EdgeRight:   return FVector2f(1.0f, 0.5f);
	case EHandle::EdgeBottom:  return FVector2f(0.5f, 1.0f);
	case EHandle::EdgeLeft:    return FVector2f(0.0f, 0.5f);
	case EHandle::Center:
	default:                   return FVector2f(0.5f, 0.5f);
	}
}

const UE::Composite::FTransform2D& SCompositeTransform2DGizmo::GetTransform() const
{
	if (!CachedTransform.IsSet())
	{
		const UCompositePassTransform2D* PassPtr = Pass.Get();
		CachedTransform = PassPtr ? PassPtr->GetTransform() : UE::Composite::FTransform2D{};
	}
	return CachedTransform.GetValue();
}

void SCompositeTransform2DGizmo::InvalidateTransformCache() const
{
	CachedTransform.Reset();
}

FVector2D SCompositeTransform2DGizmo::GetHandleSlotPosition(EHandle InHandle) const
{
	const FVector2D HandleSize = GetHandleSlotSize(InHandle);
	const FVector2f Center = GetHandleCenter(InHandle);
	return FVector2D(Center.X - HandleSize.X * 0.5f, Center.Y - HandleSize.Y * 0.5f);
}

float SCompositeTransform2DGizmo::GetFrameScaleFactor() const
{
	// The displayed frame's on-screen scale relative to fullscreen identity (1.0 at reset): its width/height
	// over the image rect's. Averaged across the two axes for a single uniform factor. Measured geometrically
	// from the frame extent — no pass internals needed.
	const FSlateRect ImageRect = GetImageRect();
	const float ImgW = FMath::Max(ImageRect.Right - ImageRect.Left, 1.0f);
	const float ImgH = FMath::Max(ImageRect.Bottom - ImageRect.Top, 1.0f);
	const FVector2f WidthVec = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::EdgeRight))) - OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::EdgeLeft)));
	const FVector2f HeightVec = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::EdgeBottom))) - OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::EdgeTop)));
	return FMath::Max(0.2f, 0.5f * (WidthVec.Size() / ImgW + HeightVec.Size() / ImgH));
}

FVector2f SCompositeTransform2DGizmo::GetCenterScaleBoxExtent() const
{
	// Camera-aspect rectangle (a mini camera frame) whose width/height track the frame's PER-AXIS on-screen
	// scale, so a single-axis scale grows the box on that axis only (matching the grabbed edge).
	const FSlateRect ImageRect = GetImageRect();
	const float ImgW = FMath::Max(ImageRect.Right - ImageRect.Left, 1.0f);
	const float ImgH = FMath::Max(ImageRect.Bottom - ImageRect.Top, 1.0f);
	const float CameraAspect = ImgW / ImgH;

	const FVector2f WidthVec = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::EdgeRight))) - OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::EdgeLeft)));
	const FVector2f HeightVec = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::EdgeBottom))) - OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::EdgeTop)));
	const float ScaleX = FMath::Max(0.2f, WidthVec.Size() / ImgW);
	const float ScaleY = FMath::Max(0.2f, HeightVec.Size() / ImgH);

	// Camera-aspect base (nominal longer side = CenterScaleBoxSize), scaled per axis.
	const float BaseW = (CameraAspect >= 1.0f) ? CenterScaleBoxSize : CenterScaleBoxSize * CameraAspect;
	const float BaseH = (CameraAspect >= 1.0f) ? CenterScaleBoxSize / CameraAspect : CenterScaleBoxSize;
	return FVector2f(BaseW * ScaleX, BaseH * ScaleY);
}

FVector2f SCompositeTransform2DGizmo::GetCrosshairArmOuter() const
{
	// A fixed margin past each box edge, so the arms extend equally on all sides and inherit the camera aspect.
	const FVector2f HalfBox = GetCenterScaleBoxExtent() * 0.5f;
	return FVector2f(HalfBox.X + CrosshairArmMargin, HalfBox.Y + CrosshairArmMargin);
}

FVector2D SCompositeTransform2DGizmo::GetHandleSlotSize(EHandle InHandle) const
{
	const UCompositePassTransform2D* PassPtr = Pass.Get();

	// The central widget's slot is an oversized bounding square that must contain both the (scalable)
	// camera-aspect box and the crosshair arms at any rotation, so clicks anywhere on them reach it; the
	// precise box-vs-arm decision happens in ResolveCentralClusterHit.
	if (InHandle == EHandle::CenterScale)
	{
		// Bounding square large enough to contain the rotated box (its half-diagonal) and the crosshair arms.
		// Hit-testing within it is gated to the precise box/arm geometry by the widget's Visibility attribute.
		const FVector2f Box = GetCenterScaleBoxExtent();
		const FVector2f ArmOuter = GetCrosshairArmOuter();
		const float Half = FMath::Max3(ArmOuter.X, ArmOuter.Y, Box.Size() * 0.5f) + CrosshairArmHitThickness;
		return FVector2D(2.0f * Half, 2.0f * Half);
	}

	float HandleSize;
	if (InHandle == EHandle::Center)
	{
		// Constant: the center crosshair marks its position and it always sits mid-frame, so no enlargement is needed.
		HandleSize = CenterHandleSize;
	}
	else if (InHandle == EHandle::Rotation)
	{
		HandleSize = RotationHandleSize;
	}
	else if (IsEdgeHandle(InHandle))
	{
		HandleSize = DiamondHandleSize;
	}
	else
	{
		HandleSize = CornerHandleSize;
	}

	// Corner/edge handles sitting at their RESET position on the image boundary (frame at full extent,
	// no crop) get clipped at the edge and are hard to grab — enlarge them so the visible part stays
	// usable. Only at reset: once the plate/crop is moved inward the handle sits in open space (e.g.
	// the black around a translated plate) where an oversize handle just looks wrong.
	if ((IsCornerHandle(InHandle) || IsEdgeHandle(InHandle)) && PassPtr)
	{
		const bool bUntransformed = PassPtr->Translation.IsNearlyZero() && FMath::IsNearlyZero(PassPtr->RotationAngle);
		const bool bNoCrop = PassPtr->CropInsets.Equals(FVector4f(0.0f, 0.0f, 0.0f, 0.0f));
		const bool bAtReset = bUntransformed && bNoCrop;
		if (bAtReset)
		{
			const FSlateRect ImageRect = GetImageRect();
			const FVector2f Center = GetHandleCenter(InHandle);
			const float Proximity = HandleSize;
			if (Center.X <= ImageRect.Left + Proximity || Center.Y <= ImageRect.Top + Proximity ||
				Center.X >= ImageRect.Right - Proximity || Center.Y >= ImageRect.Bottom - Proximity)
			{
				HandleSize *= 2.0f;
			}
		}
	}

	return FVector2D(HandleSize, HandleSize);
}

FVector2f SCompositeTransform2DGizmo::GetHandleCenter(EHandle InHandle) const
{
	if (InHandle == EHandle::Rotation)
	{
		// A fixed distance straight above the image center along the frame's up-axis, so it stays on-screen
		// and reachable regardless of zoom/scale; rotates with the frame.
		const FVector2f FrameCenter = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::Center)));
		const FVector2f TopMid = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::EdgeTop)));
		FVector2f Up = TopMid - FrameCenter;
		if (!Up.Normalize())
		{
			Up = FVector2f(0.0f, -1.0f);
		}
		// A small gap above the crosshair tip (no connecting stick), so the ball floats just clear of the crosshair.
		const float Distance = FMath::Max(RotationHandleDistanceFromCenter, GetCrosshairArmOuter().Y + 24.0f);
		return FrameCenter + Up * Distance;
	}

	// Edge handles ride the crop rect (which coincides with the frame at zero insets). In softness
	// mode they instead ride the outer feather limit, so the handle tracks the mouse during a
	// softness drag and visibly denotes the soft width.
	if (IsEdgeHandle(InHandle))
	{
		if (const UCompositePassTransform2D* PassPtr = Pass.Get())
		{
			const FVector2f EdgeUV = IsEdgeSoftnessMode() ? GetEdgeSoftnessLimitUV(InHandle) : GetCropEdgeMidpointUV(InHandle);
			return OutputUVToLocal(GetTransform().InputUVToOutputUV(EdgeUV));
		}
	}

	return OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(InHandle)));
}

FVector2f SCompositeTransform2DGizmo::GetFlipButtonCenter(bool bInHorizontal) const
{
	// Pinned just inside the top-right of the displayed image rect, so the buttons stay put regardless
	// of the frame's rotation / scale / flip. H above V. Inset by 1.5x a button-half + padding so the
	// chips don't crowd the frame's right/top edge.
	const FSlateRect ImageRect = GetImageRect();
	const float Margin = (FlipButtonSize * 0.5f + FlipButtonEdgePadding) * FlipButtonEdgeInset;
	const FVector2f Anchor(ImageRect.Right - Margin, ImageRect.Top + Margin);
	return bInHorizontal ? Anchor : Anchor + FVector2f(0.0f, FlipButtonSize + FlipButtonSpacing);
}

FVector2D SCompositeTransform2DGizmo::GetFlipButtonSlotPosition(bool bInHorizontal) const
{
	const FVector2f Center = GetFlipButtonCenter(bInHorizontal);
	return FVector2D(Center.X - FlipButtonSize * 0.5f, Center.Y - FlipButtonSize * 0.5f);
}

FVector2f SCompositeTransform2DGizmo::GetHelpButtonCenter() const
{
	// One slot below the vertical (lower) flip button, same corner-anchored column.
	return GetFlipButtonCenter(/*bInHorizontal*/ false) + FVector2f(0.0f, FlipButtonSize + FlipButtonSpacing);
}

FVector2D SCompositeTransform2DGizmo::GetHelpButtonSlotPosition() const
{
	const FVector2f Center = GetHelpButtonCenter();
	return FVector2D(Center.X - FlipButtonSize * 0.5f, Center.Y - FlipButtonSize * 0.5f);
}

void SCompositeTransform2DGizmo::ToggleFlip(bool bInHorizontal)
{
	ApplyEdit(bInHorizontal
		? LOCTEXT("FlipHorizontal2D", "Flip Transform 2D Horizontally")
		: LOCTEXT("FlipVertical2D", "Flip Transform 2D Vertically"),
		[bInHorizontal](UCompositePassTransform2D& Pass, FCompositeTransform2DEditSession& Edit)
		{
			const ECompositePassScaleMode PreviousMode = Pass.ScaleMode;
			const bool bPreviousUniform = Pass.bEnableUniformManualScale;
			if (bInHorizontal)
			{
				Pass.FlipHorizontal();
			}
			else
			{
				Pass.FlipVertical();
			}
			if (Pass.ScaleMode != PreviousMode)
			{
				Edit.Notify(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ScaleMode));
			}
			if (Pass.bEnableUniformManualScale != bPreviousUniform)
			{
				Edit.Notify(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, bEnableUniformManualScale));
			}
			Edit.Notify(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ManualScale));
		});
}

bool SCompositeTransform2DGizmo::IsAxisFlipped(bool bInHorizontal) const
{
	const UCompositePassTransform2D* PassPtr = Pass.Get();
	if (!PassPtr || PassPtr->ScaleMode != ECompositePassScaleMode::Manual)
	{
		return false;
	}
	return bInHorizontal ? (PassPtr->ManualScale.X < 0.0f) : (PassPtr->ManualScale.Y < 0.0f);
}

FVector2f SCompositeTransform2DGizmo::GetLocalSize() const
{
	const FVector2f LocalSize(GetTickSpaceGeometry().GetLocalSize());
	return FVector2f(FMath::Max(LocalSize.X, 1.0f), FMath::Max(LocalSize.Y, 1.0f));
}

bool SCompositeTransform2DGizmo::IsCompositeCameraPiloted() const
{
	if (!Pass.IsValid())
	{
		return false;
	}

	const ACompositeActor* CompositeActor = Pass->GetTypedOuter<ACompositeActor>();
	if (!CompositeActor)
	{
		return false;
	}

	TSharedPtr<IAssetViewport> Viewport = OwnerViewport.Pin();
	if (!Viewport.IsValid())
	{
		return false;
	}

	const FLevelEditorViewportClient* ViewportClient = static_cast<const FLevelEditorViewportClient*>(&Viewport->GetAssetViewportClient());

	// Hide in Game View (the 'G' toggle), matching how editor-only viewport primitives such as
	// selection wireframe/edges are suppressed, so 'G' gives a clean look at the composite.
	if (ViewportClient->IsInGameView())
	{
		return false;
	}

	// Accept both lock kinds: the manual viewport pilot AND the cinematic lock set by a Sequencer
	// Camera Cuts track. GetActiveActorLock() deliberately returns null whenever a cinematic lock is
	// active (cinematics take precedence), so fall back to GetCinematicActorLock() — otherwise the
	// gizmo vanishes the moment a Level Sequence cuts to the composite's camera.
	const AActor* LockedActor = ViewportClient->GetActiveActorLock().Get();
	if (!LockedActor)
	{
		LockedActor = ViewportClient->GetCinematicActorLock().LockedActor.Get();
	}
	if (!LockedActor)
	{
		return false;
	}

	// Piloting normally locks to the composite's referenced CineCamera *actor* (the one the composite
	// renders through), not the ACompositeActor itself. Accept either: the referenced camera actor, or
	// the CompositeActor (in case it is piloted directly).
	if (LockedActor == static_cast<const AActor*>(CompositeActor))
	{
		return true;
	}

	return LockedActor == CompositeActor->GetCameraActor().Get();
}

float SCompositeTransform2DGizmo::GetScreenRotationAngle(EHandle InHandle) const
{
	// The rotation handle is a circle (rotation-invariant); leave it unrotated.
	if (InHandle == EHandle::Rotation || !Pass.IsValid())
	{
		return 0.0f;
	}

	// Measure the frame's top edge as drawn on screen (top-left -> top-right). This already includes
	// the pass rotation, the aspect correction, and the letterbox mapping, so the handle boxes sit
	// square to the displayed frame rather than staying axis-aligned.
	const FVector2f TopLeft = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::TopLeft)));
	const FVector2f TopRight = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::TopRight)));
	const FVector2f Edge = TopRight - TopLeft;
	if (Edge.SizeSquared() < UE_SMALL_NUMBER)
	{
		return 0.0f;
	}
	return FMath::Atan2(Edge.Y, Edge.X);
}

FSlateRect SCompositeTransform2DGizmo::GetImageRect() const
{
	const FVector2f WidgetSize = GetLocalSize();

	// The composite is displayed through the composite camera. When that camera constrains its aspect
	// ratio, the viewport letterboxes/pillarboxes the image to the camera aspect (centered, with black
	// bars), so the image occupies only a sub-rect of the widget. Map output UV onto that sub-rect.
	float CameraAspect = 0.0f;
	if (Pass.IsValid())
	{
		if (const ACompositeActor* CompositeActor = Pass->GetTypedOuter<ACompositeActor>())
		{
			if (const UCameraComponent* CameraComponent = CompositeActor->GetCameraComponent())
			{
				if (CameraComponent->bConstrainAspectRatio && CameraComponent->AspectRatio > 0.0f)
				{
					CameraAspect = CameraComponent->AspectRatio;
				}
			}
		}
	}

	// No constrained camera: the image fills the whole widget.
	if (CameraAspect <= 0.0f)
	{
		return FSlateRect(0.0f, 0.0f, WidgetSize.X, WidgetSize.Y);
	}

	const float WidgetAspect = WidgetSize.X / WidgetSize.Y;
	FVector2f ImageSize = WidgetSize;
	if (WidgetAspect > CameraAspect)
	{
		// Widget is wider than the image: pillarbox (bars left/right).
		ImageSize.X = WidgetSize.Y * CameraAspect;
	}
	else
	{
		// Widget is taller than the image: letterbox (bars top/bottom).
		ImageSize.Y = WidgetSize.X / CameraAspect;
	}

	const FVector2f Offset = (WidgetSize - ImageSize) * 0.5f;
	return FSlateRect(Offset.X, Offset.Y, Offset.X + ImageSize.X, Offset.Y + ImageSize.Y);
}

FVector2f SCompositeTransform2DGizmo::OutputUVToLocal(const FVector2f& InOutputUV) const
{
	const FSlateRect Rect = GetImageRect();
	return FVector2f(
		Rect.Left + InOutputUV.X * (Rect.Right - Rect.Left),
		Rect.Top + InOutputUV.Y * (Rect.Bottom - Rect.Top));
}

FVector2f SCompositeTransform2DGizmo::LocalToOutputUV(const FVector2f& InLocalPos) const
{
	const FSlateRect Rect = GetImageRect();
	const float Width = FMath::Max(Rect.Right - Rect.Left, 1.0f);
	const float Height = FMath::Max(Rect.Bottom - Rect.Top, 1.0f);
	return FVector2f((InLocalPos.X - Rect.Left) / Width, (InLocalPos.Y - Rect.Top) / Height);
}

FReply SCompositeTransform2DGizmo::OnHandleDragStarted(EHandle InHandle, const FPointerEvent& InMouseEvent, const TSharedRef<SWidget>& InHandleWidget, bool bInForceCenterScale)
{
	UCompositePassTransform2D* PassPtr = Pass.Get();
	if (!PassPtr || ActiveHandle.IsSet())
	{
		return FReply::Unhandled();
	}

	bFalloffCycledThisDrag = false;
	DragEdit = MakeUnique<FCompositeTransform2DEditSession>(PassPtr, LOCTEXT("EditTransform2D", "Edit Transform 2D"), /*bInInteractive*/ true);

	ActiveHandle = InHandle;
	bCatcherPending = false;
	CaptureWidget = InHandleWidget;
	CaptureUserIndex = InMouseEvent.GetUserIndex();
	CapturePointerIndex = InMouseEvent.GetPointerIndex();
	DragStartLocalPos = FVector2f(GetTickSpaceGeometry().AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()));
	DragStartTranslation = PassPtr->Translation;

	// The center-scale square is a uniform, center-anchored scale — the same gesture as the empty-space
	// Ctrl+Shift catcher, so it reuses the force-center path (ignores held modifiers, anchors at center).
	const bool bForceCenter = bInForceCenterScale || (InHandle == EHandle::CenterScale);
	bCatcherCenterScale = bForceCenter;

	// Seed the live-modifier tracking so OnHandleDragged can detect a Shift/Ctrl/Alt change mid-drag.
	bDragShiftActive = InMouseEvent.IsShiftDown();
	bDragCtrlActive = InMouseEvent.IsControlDown();
	bDragAltActive = InMouseEvent.IsAltDown();

	if (IsEdgeHandle(InHandle))
	{
		// Edge handles drive the crop, which is invisible unless the crop is on.
		if (!PassPtr->bCropToFrame)
		{
			PassPtr->bCropToFrame = true;
			NotifyPropertyChanged(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, bCropToFrame));
		}

		// Latch the mode from modifiers: Ctrl = softness all sides, Alt = crop all sides,
		// Shift = per-side softness, plain = per-side crop. Re-evaluated live in OnHandleDragged.
		const bool bCtrl = InMouseEvent.IsControlDown();
		const bool bShift = InMouseEvent.IsShiftDown();
		const bool bAlt = InMouseEvent.IsAltDown();
		EdgeDragMode = EdgeModeFromModifiers(bShift, bCtrl, bAlt);
		DragStartCropInsets = PassPtr->CropInsets;
		DragStartCropSoftness = PassPtr->CropSoftnessPerSide;
		DragStartEdgeMouseInset = EdgeMouseInset(InHandle, DragStartLocalPos);
	}
	else if (InHandle == EHandle::Rotation)
	{
		// Rotation pivots around the pass's pivot point (invariant under the transform).
		DragPivotLocalPos = GetPivotLocalPos();

		DragStartRotation = PassPtr->RotationAngle;
		const FVector2f ToMouse = DragStartLocalPos - DragPivotLocalPos;

		// Grabbing at the pivot makes the angle unstable; refuse the drag.
		if (ToMouse.SizeSquared() < 16.0f)
		{
			OnHandleDragEnded();
			return FReply::Unhandled();
		}
		DragLastScreenAngle = FMath::Atan2(ToMouse.Y, ToMouse.X);
		DragStartScreenAngle = DragLastScreenAngle;
		DragAccumulatedAngle = 0.0f;
	}
	else if (InHandle == EHandle::Center)
	{
		// Shift locks the translate to a single axis, chosen by the dominant initial motion.
		bTranslateAxisLock = InMouseEvent.IsShiftDown();
		TranslateLockedAxis = INDEX_NONE;
	}
	else if (IsCrosshairHandle(InHandle))
	{
		// Axis-constrained translate along the frame's local X (CrosshairX) or Y (CrosshairY). The arm fixes
		// the axis, so there is no Shift axis-lock; DragStartLocalPos / DragStartTranslation are already set.
	}
	else if (IsBoxScaleHandle(InHandle))
	{
		// Single-axis scale from the image center: the left/right edge scales X, the top/bottom edge scales Y.
		if (PassPtr->ScaleMode != ECompositePassScaleMode::Manual)
		{
			PassPtr->EnsureManualScaleMode();
			NotifyPropertyChanged(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ScaleMode));
			NotifyPropertyChanged(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ManualScale));
		}
		if (PassPtr->bEnableUniformManualScale)
		{
			PassPtr->SetEnableUniformManualScale(false);
			NotifyPropertyChanged(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, bEnableUniformManualScale));
		}
		DragStartManualScale = PassPtr->ManualScale;
		DragAnchorFrameSpacePos = GetTransform().OutputUVToFrameSpace(GetTransform().InputUVToOutputUV(FVector2f(0.5f, 0.5f)));

		// Capture the scale axis and center ONCE — recomputing them live would flip when the frame mirrors
		// through zero scale (the top edge that GetScreenRotationAngle measures reverses on an X-flip).
		const bool bAxisX = (InHandle == EHandle::BoxScaleX);
		const float Angle = GetScreenRotationAngle(EHandle::Center);
		DragStartAxisScaleDir = bAxisX ? FVector2f(FMath::Cos(Angle), FMath::Sin(Angle)) : FVector2f(-FMath::Sin(Angle), FMath::Cos(Angle));
		DragStartAxisScaleCenter = OutputUVToLocal(GetTransform().InputUVToOutputUV(GetCornerInputUV(EHandle::Center)));
		DragStartAxisScaleProj = FVector2f::DotProduct(DragStartLocalPos - DragStartAxisScaleCenter, DragStartAxisScaleDir);

		// A grab too close to the center makes the scale ratio unstable; refuse.
		if (FMath::Abs(DragStartAxisScaleProj) < 8.0f)
		{
			OnHandleDragEnded();
			return FReply::Unhandled();
		}
	}
	else
	{
		// Ctrl on a corner rotates the frame around the pass pivot (same math as the Rotation handle)
		// instead of scaling. Latched here; v1 does not switch scale<->rotate live mid-drag. The empty-space
		// Ctrl+Shift gesture forces a plain scale (bInForceCenterScale), since Ctrl is mandatory there.
		bCornerRotate = !bForceCenter && InMouseEvent.IsControlDown();
		if (bCornerRotate)
		{
			DragPivotLocalPos = GetPivotLocalPos();
			DragStartRotation = PassPtr->RotationAngle;
			const FVector2f ToMouse = DragStartLocalPos - DragPivotLocalPos;
			if (ToMouse.SizeSquared() < 16.0f)
			{
				// Grabbing at the pivot makes the angle unstable; refuse the drag.
				OnHandleDragEnded();
				return FReply::Unhandled();
			}
			DragLastScreenAngle = FMath::Atan2(ToMouse.Y, ToMouse.X);
			DragStartScreenAngle = DragLastScreenAngle;
			DragAccumulatedAngle = 0.0f;
			return FReply::Handled().CaptureMouse(InHandleWidget);
		}

		// Corner scale maps onto Manual mode. A plain drag scales uniformly (preserving the uniform
		// toggle); holding Shift scales the two axes independently (non-uniform). The empty-space gesture
		// (bInForceCenterScale) is always uniform, since its Shift is what selected scale in the first place.
		const bool bNonUniformDrag = !bForceCenter && InMouseEvent.IsShiftDown();
		if (PassPtr->ScaleMode != ECompositePassScaleMode::Manual)
		{
			// Convert to Manual preserving the current on-screen scale (shared with the pass's flip path).
			PassPtr->EnsureManualScaleMode();
			NotifyPropertyChanged(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ScaleMode));
			NotifyPropertyChanged(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ManualScale));
		}

		// ManualScale (per-axis) is the source of truth. A plain drag scales both axes by the same
		// factor (preserving aspect); Shift scales axes independently. The uniform toggle only tracks
		// the gesture so the details panel reflects it; it never collapses the stored aspect.
		if (PassPtr->bEnableUniformManualScale != !bNonUniformDrag)
		{
			PassPtr->SetEnableUniformManualScale(!bNonUniformDrag);
			NotifyPropertyChanged(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, bEnableUniformManualScale));
		}
		DragStartManualScale = PassPtr->ManualScale;
		DragStartFrameSpacePos = GetTransform().OutputUVToFrameSpace(LocalToOutputUV(DragStartLocalPos));

		// Scale anchor: the opposite corner by default (drag a corner out, the far corner stays
		// put), or the image center when Alt is held. Captured at drag start.
		const FVector2f AnchorInputUV = (bForceCenter || InMouseEvent.IsAltDown())
			? FVector2f(0.5f, 0.5f)
			: FVector2f(1.0f, 1.0f) - GetCornerInputUV(InHandle);
		DragAnchorFrameSpacePos = GetTransform().OutputUVToFrameSpace(GetTransform().InputUVToOutputUV(AnchorInputUV));

		// A degenerate grab-to-anchor span makes the scale ratio unstable; refuse the drag.
		if ((DragStartFrameSpacePos - DragAnchorFrameSpacePos).SizeSquared() < 1e-8f)
		{
			OnHandleDragEnded();
			return FReply::Unhandled();
		}
	}

	return FReply::Handled().CaptureMouse(InHandleWidget);
}

float SCompositeTransform2DGizmo::EdgeMouseInset(EHandle InEdge, const FVector2f& InLocalPos) const
{
	const FVector2f InputUV = GetTransform().OutputUVToInputUV(LocalToOutputUV(InLocalPos));
	switch (InEdge)
	{
	case EHandle::EdgeLeft:   return InputUV.X;
	case EHandle::EdgeTop:    return InputUV.Y;
	case EHandle::EdgeRight:  return 1.0f - InputUV.X;
	case EHandle::EdgeBottom: return 1.0f - InputUV.Y;
	default:                  return 0.0f;
	}
}

void SCompositeTransform2DGizmo::RebaselineActiveDrag(const FVector2f& InLocalPos, bool bShiftDown, bool bCtrlDown, bool bAltDown)
{
	UCompositePassTransform2D* PassPtr = Pass.Get();
	if (!PassPtr || !ActiveHandle.IsSet())
	{
		return;
	}

	const EHandle Handle = ActiveHandle.GetValue();

	// Re-anchor the gesture at the current mouse position and current pass values, so a mid-drag mode
	// change continues smoothly from here instead of snapping relative to the original grab.
	DragStartLocalPos = InLocalPos;
	DragStartTranslation = PassPtr->Translation;

	if (IsEdgeHandle(Handle))
	{
		EdgeDragMode = EdgeModeFromModifiers(bShiftDown, bCtrlDown, bAltDown);
		DragStartCropInsets = PassPtr->CropInsets;
		DragStartCropSoftness = PassPtr->CropSoftnessPerSide;
		DragStartEdgeMouseInset = EdgeMouseInset(Handle, InLocalPos);
	}
	else if (IsCornerHandle(Handle))
	{
		// The empty-space gesture stays uniform + center-anchored regardless of modifiers toggled mid-drag.
		const bool bUniform = bCatcherCenterScale || !bShiftDown;
		if (PassPtr->bEnableUniformManualScale != bUniform)
		{
			PassPtr->SetEnableUniformManualScale(bUniform);
			NotifyPropertyChanged(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, bEnableUniformManualScale));
		}
		DragStartManualScale = PassPtr->ManualScale;
		DragStartFrameSpacePos = GetTransform().OutputUVToFrameSpace(LocalToOutputUV(InLocalPos));
		const FVector2f AnchorInputUV = (bCatcherCenterScale || bAltDown)
			? FVector2f(0.5f, 0.5f)
			: FVector2f(1.0f, 1.0f) - GetCornerInputUV(Handle);
		DragAnchorFrameSpacePos = GetTransform().OutputUVToFrameSpace(GetTransform().InputUVToOutputUV(AnchorInputUV));
	}
}

void SCompositeTransform2DGizmo::OnHandleDragged(const FPointerEvent& InMouseEvent)
{
	UCompositePassTransform2D* PassPtr = Pass.Get();
	if (!PassPtr || !ActiveHandle.IsSet())
	{
		return;
	}

	// A prior move this frame may have changed the scale/translation; recompute geometry from current values.
	InvalidateTransformCache();

	FName ChangedPropertyName = NAME_None;
	const FVector2f LocalPos(GetTickSpaceGeometry().AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()));

	// Live modifiers: if Shift/Ctrl/Alt changed since the last move, switch the drag mode and rebaseline
	// from the current mouse so the change takes effect immediately (no need to release and re-grab).
	// Corner: Shift toggles uniform<->non-uniform, Alt toggles opposite-corner<->center anchor.
	// Edge: Shift toggles per-side crop<->softness, Alt = crop all sides, Ctrl = softness all sides.
	// (The Center/Rotation handles read their modifiers live already.)
	{
		const bool bShift = InMouseEvent.IsShiftDown();
		const bool bCtrl = InMouseEvent.IsControlDown();
		const bool bAlt = InMouseEvent.IsAltDown();
		const bool bModifierChanged = (bShift != bDragShiftActive) || (bCtrl != bDragCtrlActive) || (bAlt != bDragAltActive);
		const bool bModalHandle = (IsCornerHandle(ActiveHandle.GetValue()) && !bCornerRotate) || IsEdgeHandle(ActiveHandle.GetValue());
		if (bModifierChanged && bModalHandle)
		{
			bDragShiftActive = bShift;
			bDragCtrlActive = bCtrl;
			bDragAltActive = bAlt;
			RebaselineActiveDrag(LocalPos, bShift, bCtrl, bAlt);
		}
	}

	if (ActiveHandle.GetValue() == EHandle::Center)
	{
		FVector2f DeltaLocal = LocalPos - DragStartLocalPos;

		// Ctrl+Shift: lock to one axis once the motion direction is clear.
		if (bTranslateAxisLock)
		{
			if (TranslateLockedAxis == INDEX_NONE && DeltaLocal.Size() > 4.0f)
			{
				TranslateLockedAxis = (FMath::Abs(DeltaLocal.X) >= FMath::Abs(DeltaLocal.Y)) ? 0 : 1;
			}

			if (TranslateLockedAxis == 0)
			{
				DeltaLocal.Y = 0.0f;
			}
			else if (TranslateLockedAxis == 1)
			{
				DeltaLocal.X = 0.0f;
			}
			else
			{
				DeltaLocal = FVector2f::ZeroVector;   // Undecided: hold still.
			}
		}

		// Translation is Y-up in the user-facing convention; screen local space is Y-down.
		// A translation of 1.0 spans the full image, so the pixel delta is relative to the
		// letterboxed image rect's size, not the whole viewport widget.
		const FSlateRect ImageRect = GetImageRect();
		const FVector2f ImageSize(
			FMath::Max(ImageRect.Right - ImageRect.Left, 1.0f),
			FMath::Max(ImageRect.Bottom - ImageRect.Top, 1.0f));
		const FVector2f DeltaUV = DeltaLocal / ImageSize;
		PassPtr->Translation = DragStartTranslation + FVector2f(DeltaUV.X, -DeltaUV.Y);

		ChangedPropertyName = GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, Translation);
	}
	else if (IsCrosshairHandle(ActiveHandle.GetValue()))
	{
		// Axis-constrained translate: project the mouse delta onto the grabbed arm's screen direction (the
		// frame's local X or Y axis), then apply it the same way as the free-translate center node.
		const float Angle = GetScreenRotationAngle(EHandle::Center);
		const FVector2f AxisX(FMath::Cos(Angle), FMath::Sin(Angle));
		const FVector2f ArmDir = (ActiveHandle.GetValue() == EHandle::CrosshairX) ? AxisX : FVector2f(-AxisX.Y, AxisX.X);

		const FSlateRect ImageRect = GetImageRect();
		const FVector2f ImageSize(
			FMath::Max(ImageRect.Right - ImageRect.Left, 1.0f),
			FMath::Max(ImageRect.Bottom - ImageRect.Top, 1.0f));

		float Proj = FVector2f::DotProduct(LocalPos - DragStartLocalPos, ArmDir);

		// Shift snaps the displacement to increments of TranslateSnapIncrement of the image extent along the axis.
		DragLastSnapIncrements = 0;
		if (InMouseEvent.IsShiftDown())
		{
			const float ExtentAlongArm = FMath::Abs(ArmDir.X) * ImageSize.X + FMath::Abs(ArmDir.Y) * ImageSize.Y;
			const float IncrementPx = FMath::Max(TranslateSnapIncrement * ExtentAlongArm, 1.0f);
			DragLastSnapIncrements = FMath::RoundToInt(Proj / IncrementPx);
			Proj = DragLastSnapIncrements * IncrementPx;
		}

		const FVector2f DeltaUV = (ArmDir * Proj) / ImageSize;
		PassPtr->Translation = DragStartTranslation + FVector2f(DeltaUV.X, -DeltaUV.Y);

		ChangedPropertyName = GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, Translation);
	}
	else if (IsBoxScaleHandle(ActiveHandle.GetValue()))
	{
		// Single-axis scale from the image center: the grabbed edge follows the mouse along its axis, and the
		// scale ratio is the mouse's signed distance-from-center now over at drag start (projected onto the axis).
		const int32 AxisIdx = (ActiveHandle.GetValue() == EHandle::BoxScaleX) ? 0 : 1;
		// Use the axis/center captured at drag start (see DragStartAxisScaleDir) so the projection stays
		// continuous through zero scale instead of flipping when the mirrored frame reverses the measured axis.
		const float CurProj = FVector2f::DotProduct(LocalPos - DragStartAxisScaleCenter, DragStartAxisScaleDir);

		if (FMath::Abs(DragStartAxisScaleProj) > UE_SMALL_NUMBER)
		{
			const float Ratio = CurProj / DragStartAxisScaleProj;
			float NewAxisScale = DragStartManualScale[AxisIdx] * Ratio;
			// Shift snaps the axis scale to fixed increments.
			if (InMouseEvent.IsShiftDown())
			{
				NewAxisScale = FMath::GridSnap(NewAxisScale, ScaleSnapIncrement);
			}
			FVector2f NewManualScale = DragStartManualScale;
			NewManualScale[AxisIdx] = ClampSignedScale(NewAxisScale);
			PassPtr->SetManualScale(NewManualScale);
			ChangedPropertyName = GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ManualScale);

			// Compensate translation so the image center (the scale anchor) stays fixed on screen.
			FVector2f ScaleFactor(1.0f, 1.0f);
			ScaleFactor[AxisIdx] = SafeRatio(NewManualScale[AxisIdx], DragStartManualScale[AxisIdx], 1.0f);
			const FVector2f AnchorDriftFrame(
				(1.0f - ScaleFactor.X) * DragAnchorFrameSpacePos.X,
				(1.0f - ScaleFactor.Y) * DragAnchorFrameSpacePos.Y);
			const FVector2f AnchorDriftOut = GetTransform().FrameDeltaToOutputDelta(AnchorDriftFrame);
			const FVector2f StartShaderTranslation(DragStartTranslation.X, -DragStartTranslation.Y);
			const FVector2f NewShaderTranslation = StartShaderTranslation + AnchorDriftOut;
			PassPtr->Translation = FVector2f(NewShaderTranslation.X, -NewShaderTranslation.Y);
			NotifyPropertyChanged(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, Translation));
		}
	}
	else if (ActiveHandle.GetValue() == EHandle::Rotation || (IsCornerHandle(ActiveHandle.GetValue()) && bCornerRotate))
	{
		const FVector2f ToMouse = LocalPos - DragPivotLocalPos;
		if (ToMouse.SizeSquared() >= 16.0f)
		{
			// Screen atan2 grows clockwise (Y down); RotationAngle is counter-clockwise positive.
			// Accumulate per-move deltas so drags past +-180 degrees don't snap backward.
			const float ScreenAngle = FMath::Atan2(ToMouse.Y, ToMouse.X);
			DragAccumulatedAngle += FMath::FindDeltaAngleRadians(DragLastScreenAngle, ScreenAngle);
			DragLastScreenAngle = ScreenAngle;

			float NewRotation = DragStartRotation + FMath::RadiansToDegrees(DragAccumulatedAngle);
			if (InMouseEvent.IsShiftDown())
			{
				NewRotation = FMath::GridSnap(NewRotation, RotationSnapDegrees);
			}
			// Accumulate freely (no unwind to +/-180) so spinning the handle round multiple times keeps
			// increasing the angle, which a Level Sequence can key as a multi-turn spin. A wide bound only
			// guards against runaway.
			PassPtr->RotationAngle = FMath::Clamp(NewRotation, -36000.0f, 36000.0f);

			ChangedPropertyName = GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, RotationAngle);
		}
	}
	else if (IsEdgeHandle(ActiveHandle.GetValue()))
	{
		const EHandle Edge = ActiveHandle.GetValue();
		const FVector2f InputUV = GetTransform().OutputUVToInputUV(LocalToOutputUV(LocalPos));
		const float AspectRatio = GetTransform().AspectRatio;

		// LTRB component index for the grabbed edge, matching the CropInsets/CropSoftnessPerSide layout.
		const int32 Component = EdgeToLTRBComponent(Edge);
		const int32 OppositeComponent = (Component + 2) % 4;

		// Inward inset implied by the mouse for the grabbed side, in frame UV fraction,
		// and the conversion factor to iso (frame-height) units.
		float MouseInset = 0.0f;
		float IsoScale = 1.0f;
		switch (Edge)
		{
		case EHandle::EdgeLeft:   MouseInset = InputUV.X;        IsoScale = AspectRatio; break;
		case EHandle::EdgeTop:    MouseInset = InputUV.Y;        break;
		case EHandle::EdgeRight:  MouseInset = 1.0f - InputUV.X; IsoScale = AspectRatio; break;
		case EHandle::EdgeBottom: MouseInset = 1.0f - InputUV.Y; break;
		default: break;
		}

		switch (EdgeDragMode)
		{
		case EEdgeDragMode::SoftnessSide:
		{
			// Apply motion relative to the captured mouse/softness baseline, including after a mode switch.
			const float Softness = FMath::Clamp(
				DragStartCropSoftness[Component] + (MouseInset - DragStartEdgeMouseInset) * IsoScale, 0.0f, 1.0f);
			FVector4f NewSoftness = PassPtr->CropSoftnessPerSide;
			NewSoftness[Component] = Softness;
			PassPtr->CropSoftnessPerSide = NewSoftness;

			ChangedPropertyName = GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, CropSoftnessPerSide);
		}
		break;

		case EEdgeDragMode::SoftnessAllSides:
		{
			// Adjust all sides by the same frame-height delta without jumping on a modifier change.
			const float DeltaSoftness = (MouseInset - DragStartEdgeMouseInset) * IsoScale;
			for (int32 Index = 0; Index < 4; ++Index)
			{
				PassPtr->CropSoftnessPerSide[Index] = FMath::Clamp(DragStartCropSoftness[Index] + DeltaSoftness, 0.0f, 1.0f);
			}

			ChangedPropertyName = GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, CropSoftnessPerSide);
		}
		break;

		case EEdgeDragMode::CropAllSides:
		{
			// Apply the grabbed side's iso-space delta uniformly to all four sides. The delta is measured
			// from the cursor's drag-start inset (not the crop edge), so switching out of a softness drag
			// doesn't snap the crop to the cursor.
			const float DeltaIso = (MouseInset - DragStartEdgeMouseInset) * IsoScale;
			FVector4f NewInsets(
				DragStartCropInsets.X + DeltaIso / AspectRatio,
				DragStartCropInsets.Y + DeltaIso,
				DragStartCropInsets.Z + DeltaIso / AspectRatio,
				DragStartCropInsets.W + DeltaIso);

			// Clamp each side and keep opposing pairs from crossing.
			for (int32 Index = 0; Index < 4; ++Index)
			{
				NewInsets[Index] = FMath::Clamp(NewInsets[Index], 0.0f, 0.95f);
			}
			for (int32 Index = 0; Index < 2; ++Index)
			{
				const float Overflow = NewInsets[Index] + NewInsets[Index + 2] - 0.95f;
				if (Overflow > 0.0f)
				{
					NewInsets[Index] = FMath::Max(NewInsets[Index] - Overflow * 0.5f, 0.0f);
					NewInsets[Index + 2] = FMath::Max(NewInsets[Index + 2] - Overflow * 0.5f, 0.0f);
				}
			}
			PassPtr->CropInsets = NewInsets;

			ChangedPropertyName = GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, CropInsets);
		}
		break;

		case EEdgeDragMode::CropSide:
		default:
		{
			// Delta from the cursor's drag-start inset (not absolute), so leaving a softness drag keeps
			// the crop where it was instead of jumping to the cursor.
			const float NewInset = DragStartCropInsets[Component] + (MouseInset - DragStartEdgeMouseInset);
			FVector4f NewInsets = PassPtr->CropInsets;
			NewInsets[Component] = FMath::Clamp(NewInset, 0.0f, 0.95f - NewInsets[OppositeComponent]);
			PassPtr->CropInsets = NewInsets;

			ChangedPropertyName = GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, CropInsets);
		}
		break;
		}
	}
	else
	{
		// In frame space, points are proportional to the manual scale per axis, so the new scale is
		// the start scale times the ratio of (mouse - anchor) to (grab start - anchor). Evaluate the
		// mouse with the drag-start translation, since the live translation is rewritten below.
		const FVector2f CurrentFrameSpacePos = GetTransform().OutputUVToFrameSpace(LocalToOutputUV(LocalPos), DragStartTranslation);
		const FVector2f StartVec = DragStartFrameSpacePos - DragAnchorFrameSpacePos;
		const FVector2f CurrentVec = CurrentFrameSpacePos - DragAnchorFrameSpacePos;

		// Effective per-axis scale factor after clamping, used for the anchor compensation.
		FVector2f ScaleFactor(1.0f, 1.0f);

		// Clamp the magnitude, not the value, so a negative axis scale (a mirror/flip) survives: the
		// non-uniform drag can pull the grabbed corner through the opposite anchor, cross zero, and flip
		// that axis. The uniform path can't create a flip (its ratio is a positive magnitude) but this
		// keeps any existing flip from being clamped away by a later uniform drag.
		if (PassPtr->bEnableUniformManualScale)
		{
			// One factor applied to both axes — preserves the (possibly non-uniform, possibly flipped) aspect.
			// Signed projection of the current grab vector onto the start vector: equals |Current|/|Start|
			// when aligned, passes smoothly through 0 at perpendicular, and goes negative past the opposite
			// anchor to flip (a 180° invert). Smoother than a hard dot-sign, which jitters near perpendicular.
			const float StartLenSq = StartVec.SizeSquared();
			float Ratio = (StartLenSq > UE_SMALL_NUMBER) ? (FVector2f::DotProduct(CurrentVec, StartVec) / StartLenSq) : 1.0f;

			// Shift snaps the uniform scale box to fixed increments (snap the average scale, preserving aspect).
			if (ActiveHandle.GetValue() == EHandle::CenterScale && InMouseEvent.IsShiftDown())
			{
				const float StartAvg = (FMath::Abs(DragStartManualScale.X) + FMath::Abs(DragStartManualScale.Y)) * 0.5f;
				const float SnappedAvg = FMath::GridSnap(StartAvg * Ratio, ScaleSnapIncrement);
				Ratio = SafeRatio(SnappedAvg, StartAvg, Ratio);
			}

			const FVector2f NewManualScale(
				ClampSignedScale(DragStartManualScale.X * Ratio),
				ClampSignedScale(DragStartManualScale.Y * Ratio));
			PassPtr->SetManualScale(NewManualScale);
			ScaleFactor = FVector2f(
				SafeRatio(NewManualScale.X, DragStartManualScale.X, 1.0f),
				SafeRatio(NewManualScale.Y, DragStartManualScale.Y, 1.0f));
		}
		else
		{
			// Signed per-axis ratio: crossing the anchor flips RatioX/RatioY negative, mirroring that axis.
			const float RatioX = SafeRatio(CurrentVec.X, StartVec.X, 1.0f);
			const float RatioY = SafeRatio(CurrentVec.Y, StartVec.Y, 1.0f);
			const FVector2f NewManualScale(
				ClampSignedScale(DragStartManualScale.X * RatioX),
				ClampSignedScale(DragStartManualScale.Y * RatioY));
			PassPtr->SetManualScale(NewManualScale);
			ScaleFactor = FVector2f(
				SafeRatio(NewManualScale.X, DragStartManualScale.X, 1.0f),
				SafeRatio(NewManualScale.Y, DragStartManualScale.Y, 1.0f));
		}
		ChangedPropertyName = GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ManualScale);

		// The shader scales around the pivot, which would drag the anchor along; compensate with
		// translation so the anchor point stays fixed on screen.
		const FVector2f AnchorDriftFrame(
			(1.0f - ScaleFactor.X) * DragAnchorFrameSpacePos.X,
			(1.0f - ScaleFactor.Y) * DragAnchorFrameSpacePos.Y);
		const FVector2f AnchorDriftOut = GetTransform().FrameDeltaToOutputDelta(AnchorDriftFrame);
		const FVector2f StartShaderTranslation(DragStartTranslation.X, -DragStartTranslation.Y);
		const FVector2f NewShaderTranslation = StartShaderTranslation + AnchorDriftOut;
		PassPtr->Translation = FVector2f(NewShaderTranslation.X, -NewShaderTranslation.Y);

		NotifyPropertyChanged(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, Translation));
	}

	NotifyPropertyChanged(ChangedPropertyName);
}

void SCompositeTransform2DGizmo::OnHandleDragEnded()
{
	// Clear interaction state before releasing capture or notifying listeners: both can re-enter cleanup.
	// Keep the transaction alive locally until every touched property has been finalized/keyed.
	TUniquePtr<FCompositeTransform2DEditSession> Edit = MoveTemp(DragEdit);
	TSharedPtr<SWidget> CapturedWidget = CaptureWidget.Pin();
	CaptureWidget.Reset();
	ActiveHandle.Reset();
	bCatcherPending = false;
	bCatcherCenterScale = false;
	bCornerRotate = false;

	if (CapturedWidget && FSlateApplication::IsInitialized())
	{
		if (TSharedPtr<FSlateUser> User = FSlateApplication::Get().GetUser(CaptureUserIndex))
		{
			if (User->DoesWidgetHaveCapture(CapturedWidget, CapturePointerIndex))
			{
				User->ReleaseCapture(CapturePointerIndex);
			}
		}
	}

	if (Edit)
	{
		Edit->Finish();
		InvalidateTransformCache();
	}
}

void SCompositeTransform2DGizmo::ResetTransform()
{
	ApplyEdit(LOCTEXT("ResetTransform2D", "Reset Transform 2D"),
		[](UCompositePassTransform2D& Pass, FCompositeTransform2DEditSession& Edit)
		{
			Pass.Translation = FVector2f::ZeroVector;
			Pass.Pivot = FVector2f(0.5f, 0.5f);
			// Restore Automatic's aspect correction, rather than leaving non-16:9 plates in Manual.
			Pass.ScaleMode = ECompositePassScaleMode::Automatic;
			Pass.SetManualScale(FVector2f::One());
			Pass.RotationAngle = 0.0f;
			Pass.CropInsets = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
			Pass.CropSoftnessPerSide = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
			Pass.CropFalloff = ECompositeCropFalloff::Gaussian;
			Edit.Notify({
				GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, Translation),
				GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, Pivot),
				GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ScaleMode),
				GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ManualScale),
				GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, RotationAngle),
				GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, CropInsets),
				GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, CropSoftnessPerSide),
				GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, CropFalloff) });
		});
}

void SCompositeTransform2DGizmo::ResetRotation()
{
	ApplyEdit(LOCTEXT("ResetRotation2D", "Reset Transform 2D Rotation"),
		[](UCompositePassTransform2D& Pass, FCompositeTransform2DEditSession& Edit)
		{
			Pass.RotationAngle = 0.0f;
			Edit.Notify(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, RotationAngle));
		});
}

void SCompositeTransform2DGizmo::ResetScale()
{
	ApplyEdit(LOCTEXT("ResetScale2D", "Reset Transform 2D Scale"),
		[](UCompositePassTransform2D& Pass, FCompositeTransform2DEditSession& Edit)
		{
			// Force identity in Manual mode, regardless of the prior mode.
			Pass.ScaleMode = ECompositePassScaleMode::Manual;
			Pass.SetManualScale(FVector2f::One());
			Edit.Notify({ GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ScaleMode),
				GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, ManualScale) });
		});
}

void SCompositeTransform2DGizmo::ResetEdge(EHandle InHandle, bool bInSoftness)
{
	if (!IsEdgeHandle(InHandle))
	{
		return;
	}
	ApplyEdit(bInSoftness
		? LOCTEXT("ResetEdgeSoftness2D", "Reset Transform 2D Edge Softness")
		: LOCTEXT("ResetEdgeCrop2D", "Reset Transform 2D Edge Crop"),
		[InHandle, bInSoftness](UCompositePassTransform2D& Pass, FCompositeTransform2DEditSession& Edit)
		{
			FVector4f& Values = bInSoftness ? Pass.CropSoftnessPerSide : Pass.CropInsets;
			Values[EdgeToLTRBComponent(InHandle)] = 0.0f;
			Edit.Notify(bInSoftness
				? GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, CropSoftnessPerSide)
				: GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, CropInsets));
		});
}

void SCompositeTransform2DGizmo::ResetAllEdgeSoftness()
{
	ApplyEdit(LOCTEXT("ResetAllEdgeSoftness2D", "Reset Transform 2D Edge Softness (All Sides)"),
		[](UCompositePassTransform2D& Pass, FCompositeTransform2DEditSession& Edit)
		{
			Pass.CropSoftnessPerSide = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
			Edit.Notify(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, CropSoftnessPerSide));
		});
}

bool SCompositeTransform2DGizmo::IsActiveEdgeDragSoftness() const
{
	return ActiveHandle.IsSet()
		&& IsEdgeHandle(ActiveHandle.GetValue())
		&& (EdgeDragMode == EEdgeDragMode::SoftnessSide || EdgeDragMode == EEdgeDragMode::SoftnessAllSides);
}

void SCompositeTransform2DGizmo::CycleCropFalloff()
{
	UCompositePassTransform2D* PassPtr = Pass.Get();
	if (!PassPtr || !DragEdit || !IsActiveEdgeDragSoftness())
	{
		return;
	}

	// Advance to the next falloff shape, wrapping, within the active edit session.
	// The flag enables the falloff name in the readout for the rest of this drag.
	constexpr uint8 FalloffCount = static_cast<uint8>(ECompositeCropFalloff::Exponential) + 1;
	PassPtr->CropFalloff = static_cast<ECompositeCropFalloff>((static_cast<uint8>(PassPtr->CropFalloff) + 1) % FalloffCount);
	NotifyPropertyChanged(GET_MEMBER_NAME_CHECKED(UCompositePassTransform2D, CropFalloff));
	bFalloffCycledThisDrag = true;
}

bool SCompositeTransform2DGizmo::IsEdgeSoftnessMode() const
{
	// Mid-drag: latch to the drag mode so the look stays stable even if Shift is released.
	// Otherwise: live off the Shift modifier.
	if (ActiveHandle.IsSet())
	{
		return IsActiveEdgeDragSoftness();
	}
	return FSlateApplication::Get().GetModifierKeys().IsShiftDown();
}

FVector2f SCompositeTransform2DGizmo::GetEdgeSoftnessLimitUV(EHandle InHandle) const
{
	const UCompositePassTransform2D* PassPtr = Pass.Get();
	if (!PassPtr)
	{
		return FVector2f(0.5f, 0.5f);
	}

	const FVector4f& Insets = PassPtr->CropInsets;
	const FVector4f& Soft = PassPtr->CropSoftnessPerSide;
	const float AspectRatio = GetTransform().AspectRatio;
	const float UMid = (Insets.X + 1.0f - Insets.Z) * 0.5f;
	const float VMid = (Insets.Y + 1.0f - Insets.W) * 0.5f;

	// Softness is stored in frame-height (iso) units; convert to U fractions on the left/right edges.
	const float SoftU = AspectRatio > UE_SMALL_NUMBER ? 1.0f / AspectRatio : 1.0f;

	switch (InHandle)
	{
	case EHandle::EdgeTop:    return FVector2f(UMid, Insets.Y + Soft.Y);
	case EHandle::EdgeRight:  return FVector2f(1.0f - Insets.Z - Soft.Z * SoftU, VMid);
	case EHandle::EdgeBottom: return FVector2f(UMid, 1.0f - Insets.W - Soft.W);
	case EHandle::EdgeLeft:
	default:                  return FVector2f(Insets.X + Soft.X * SoftU, VMid);
	}
}

int32 SCompositeTransform2DGizmo::EdgeToLTRBComponent(EHandle InEdge)
{
	return (InEdge == EHandle::EdgeLeft) ? 0 : (InEdge == EHandle::EdgeTop) ? 1 : (InEdge == EHandle::EdgeRight) ? 2 : 3;
}

FVector2f SCompositeTransform2DGizmo::GetCropEdgeMidpointUV(EHandle InEdge) const
{
	const UCompositePassTransform2D* PassPtr = Pass.Get();
	if (!PassPtr)
	{
		return GetCornerInputUV(InEdge);
	}

	const FVector4f& Insets = PassPtr->CropInsets;
	const float UMid = (Insets.X + 1.0f - Insets.Z) * 0.5f;
	const float VMid = (Insets.Y + 1.0f - Insets.W) * 0.5f;
	switch (InEdge)
	{
	case EHandle::EdgeTop:    return FVector2f(UMid, Insets.Y);
	case EHandle::EdgeRight:  return FVector2f(1.0f - Insets.Z, VMid);
	case EHandle::EdgeBottom: return FVector2f(UMid, 1.0f - Insets.W);
	case EHandle::EdgeLeft:
	default:                  return FVector2f(Insets.X, VMid);
	}
}

void SCompositeTransform2DGizmo::NotifyPropertyChanged(const FName& InPropertyName)
{
	if (DragEdit)
	{
		DragEdit->Notify(InPropertyName);
	}
	InvalidateTransformCache();
}

void SCompositeTransform2DGizmo::ApplyEdit(const FText& Description,
	TFunctionRef<void(UCompositePassTransform2D&, FCompositeTransform2DEditSession&)> Edit)
{
	OnHandleDragEnded();
	if (UCompositePassTransform2D* PassPtr = Pass.Get())
	{
		FCompositeTransform2DEditSession Session(PassPtr, Description);
		Edit(*PassPtr, Session);
		InvalidateTransformCache();
		Session.Finish();
		InvalidateTransformCache();
	}
}

void SCompositeTransform2DGizmo::ForwardCtrlClickToViewport()
{
	TSharedPtr<IAssetViewport> ViewportWidget = OwnerViewport.Pin();
	if (!ViewportWidget.IsValid())
	{
		return;
	}

	FLevelEditorViewportClient* ViewportClient = static_cast<FLevelEditorViewportClient*>(&ViewportWidget->GetAssetViewportClient());
	FViewport* Viewport = ViewportClient ? ViewportClient->Viewport : nullptr;
	if (!Viewport)
	{
		return;
	}

	FSceneViewFamilyContext ViewFamily(FSceneViewFamily::ConstructionValues(
		Viewport, ViewportClient->GetScene(), ViewportClient->EngineShowFlags)
		.SetRealtimeUpdate(ViewportClient->IsRealtime()));
	FSceneView* View = ViewportClient->CalcSceneView(&ViewFamily);
	if (!View)
	{
		return;
	}

	// Replay the editor's normal click handling at the cursor: hit-proxy query + ProcessClick, which applies
	// the usual Ctrl toggle-select / remove-from-selection (and components, BSP, etc.) using the live modifiers.
	int32 HitX = Viewport->GetMouseX();
	int32 HitY = Viewport->GetMouseY();

	// When this gizmo drives a Transform2D on the Main Render layer, the displayed image is warped but the
	// hit-proxy buffer is still the untransformed scene render. Remap the cursor through the pass's
	// output->input UV mapping (the shader's sampling chain) before the lookup, so a click lands on the mesh
	// where it now *appears* rather than where it was drawn pre-warp. Plate/sub-layer transforms don't warp
	// the viewport image, so they must not remap.
	if (const UCompositePassTransform2D* TransformPass = Pass.Get())
	{
		// Match the constrained render image, not the surrounding letterbox/pillarbox pixels.
		const FIntRect& ImageRect = View->UnscaledViewRect;
		const FIntPoint ImageSize = ImageRect.Size();
		if (TransformPass->GetTypedOuter<UCompositeLayerMainRender>() && ImageSize.X > 0 && ImageSize.Y > 0
			&& ImageRect.Contains(FIntPoint(HitX, HitY)))
		{
			const FVector2f OutputUV(
				static_cast<float>(HitX - ImageRect.Min.X) / ImageSize.X,
				static_cast<float>(HitY - ImageRect.Min.Y) / ImageSize.Y);
			const FVector2f InputUV = TransformPass->GetTransform().OutputUVToInputUV(OutputUV);
			HitX = FMath::Clamp(ImageRect.Min.X + FMath::RoundToInt(InputUV.X * ImageSize.X), ImageRect.Min.X, ImageRect.Max.X - 1);
			HitY = FMath::Clamp(ImageRect.Min.Y + FMath::RoundToInt(InputUV.Y * ImageSize.Y), ImageRect.Min.Y, ImageRect.Max.Y - 1);
		}
	}

	HHitProxy* HitProxy = Viewport->GetHitProxy(HitX, HitY);

	ViewportClient->ProcessClick(*View, HitProxy, EKeys::LeftMouseButton, IE_Released, HitX, HitY);
}

#undef LOCTEXT_NAMESPACE
