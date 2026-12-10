// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ICurveEditorToolExtension.h"
#include "Templates/SharedPointer.h"
#include "TimePosing/TimePosingInteractionAdapter.h"
#include "TimePosing/TimePosingTypes.h"

class FCurveEditor;
class ISequencer;

namespace UE::AIE::TimePosing
{
	class FTimePosingTool;
	class FTimePosingSequencerExtension;

	/**
	 * ICurveEditorToolExtension adapter for the Time Posing tool.
	 *
	 * The view-agnostic FTimePosingTool now lives on FTimePosingSequencerExtension (one per
	 * Sequencer), so this adapter is a thin shim: it resolves the extension lazily via the
	 * owning curve editor's Sequencer, then forwards paint and input to the shared tool +
	 * TimePosingRendering. It also keeps the curve editor's "active tool" state in sync with
	 * the extension by calling Extension->SetActive() from OnToolActivated/Deactivated.
	 */
	class FCurveEditorTimePosingToolExtension : public ICurveEditorToolExtension
	{
	public:
		explicit FCurveEditorTimePosingToolExtension(TWeakPtr<FCurveEditor> InCurveEditor);
		virtual ~FCurveEditorTimePosingToolExtension() override;

		// ICurveEditorToolExtension
		virtual void OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 PaintOnLayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
		virtual void OnPaintUnderlay(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 PaintOnLayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
		virtual FReply OnKeyDown(TSharedRef<SWidget> OwningWidget, const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
		virtual FReply OnKeyUp(TSharedRef<SWidget> OwningWidget, const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
		virtual FReply OnMouseButtonDown(TSharedRef<SWidget> OwningWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
		virtual FReply OnMouseButtonUp(TSharedRef<SWidget> OwningWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
		virtual FReply OnMouseMove(TSharedRef<SWidget> OwningWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
		virtual void OnFocusLost(const FFocusEvent& InFocusEvent) override;
		virtual void OnToolActivated() override;
		virtual void OnToolDeactivated() override;
		virtual void BindCommands(TSharedRef<FUICommandList> CommandBindings) override;
		virtual FText GetLabel() const override;
		virtual FText GetDescription() const override;
		virtual FSlateIcon GetIcon() const override;
		// ~ICurveEditorToolExtension

		/** Expose the tool ID so the ControlRig toolkit button can activate this extension on the active Sequencer's curve editor. */
		FCurveEditorToolID GetToolID() const { return ToolID; }

		/**
		 * @return the Time Posing tool extension instance for the supplied curve editor, or nullptr if
		 * the curve editor doesn't have one (e.g. SequencerAnimTools is not loaded).
		 *
		 * The lookup uses a private per-extension registry instead of RTTI, so it works in editor
		 * modules that build with RTTI disabled.
		 */
		static FCurveEditorTimePosingToolExtension* FindForCurveEditor(const FCurveEditor& InCurveEditor);

		/**
		 * @return the min and max time of the curve editor's selected keys as ticks, or unset when
		 * nothing is selected (or every selected curve has been pruned).
		 *
		 * Key times come from FKeyPosition::InputValue, which is seconds, so they are converted using
		 * the curve editor's tick resolution to be comparable with anchor frames. Called by
		 * FTimePosingSequencerExtension when it seeds the posing range on activation.
		 */
		static TOptional<TPair<FFrameNumber, FFrameNumber>> GetSelectedKeyFrameRange(const FCurveEditor& InCurveEditor);

	private:
		/** Convert a frame to a local pixel X within the curve editor panel. Null if curve editor is gone. */
		TFunction<double(FFrameNumber)> MakeFrameToLocalPixelX(const FGeometry& InGeometry) const;

		/** Convert a local pixel X within the curve editor panel back to a frame. Null if curve editor is gone. */
		FFrameNumber LocalPixelXToFrame(double InLocalX) const;

		bool IsScrubTimeKeyEvent(const FKeyEvent& InKeyEvent) const;

		/** Resolve the per-Sequencer extension that owns the shared FTimePosingTool. May return null. */
		FTimePosingSequencerExtension* ResolveExtension() const;

		/** Resolve the FTimePosingTool from the extension. May return null if no extension found. */
		FTimePosingTool* ResolveTool() const;

	private:
		TWeakPtr<FCurveEditor> WeakCurveEditor;

		/** Lazily resolved on first use and cached. */
		mutable TWeakPtr<ISequencer> CachedWeakSequencer;

		/** Shared paint + mouse + drag-threshold dispatcher; same one the Sequencer overlay uses. */
		FTimePosingInteractionAdapter InteractionAdapter;
	};
}
