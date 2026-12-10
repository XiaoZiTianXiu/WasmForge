// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimePosing/CurveEditor/CurveEditorTimePosingToolExtension.h"

#include "CurveDataAbstraction.h"
#include "CurveEditor.h"
#include "CurveEditorCommands.h"
#include "CurveEditorScreenSpace.h"
#include "CurveEditorSelection.h"
#include "CurveModel.h"
#include "Framework/Commands/UICommandList.h"
#include "ICurveEditorBounds.h"
#include "ISequencer.h"
#include "ITimeSlider.h"
#include "LevelEditorSequencerIntegration.h"
#include "MVVM/CurveEditorExtension.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Misc/Optional.h"
#include "TimePosing/Sequencer/TimePosingSequencerExtension.h"
#include "TimePosing/TimePosingCommands.h"
#include "TimePosing/TimePosingTool.h"
#include "TimePosing/TimePosingToggle.h"

#define LOCTEXT_NAMESPACE "CurveEditorTimePosingToolExtension"

namespace UE::AIE::TimePosing
{
	namespace Private
	{
		/**
		 * @return the tick resolution to interpret FFrameNumber against for this curve editor,
		 * or a default 24000fps if no time slider controller is bound.
		 */
		static FFrameRate GetTickResolution(const FCurveEditor& InCurveEditor)
		{
			if (const TSharedPtr<ITimeSliderController> Controller = InCurveEditor.GetTimeSliderController())
			{
				return Controller->GetTickResolution();
			}
			return FFrameRate(24000, 1);
		}

		/** Walk the open Sequencers to find the one whose Curve Editor extension owns InCurveEditor. */
		static TSharedPtr<ISequencer> FindSequencerForCurveEditor(const TSharedPtr<FCurveEditor>& InCurveEditor)
		{
			if (!InCurveEditor)
			{
				return nullptr;
			}

			for (const TWeakPtr<ISequencer>& WeakSeq : FLevelEditorSequencerIntegration::Get().GetSequencers())
			{
				const TSharedPtr<ISequencer> Sequencer = WeakSeq.Pin();
				if (!Sequencer)
				{
					continue;
				}

				const TSharedPtr<::UE::Sequencer::FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
				if (!ViewModel)
				{
					continue;
				}

				const ::UE::Sequencer::FCurveEditorExtension* CurveExt =
					ViewModel->CastDynamic<::UE::Sequencer::FCurveEditorExtension>();
				if (CurveExt && CurveExt->GetCurveEditor() == InCurveEditor)
				{
					return Sequencer;
				}
			}

			return nullptr;
		}

		// Registry letting the canonical Toggle function find a curve editor's Time Posing adapter
		// without RTTI. Keyed by raw FCurveEditor* (only used as opaque identity).
		using FExtensionRegistry = TMap<const FCurveEditor*, FCurveEditorTimePosingToolExtension*>;
		static FExtensionRegistry& GetExtensionRegistry()
		{
			static FExtensionRegistry Registry;
			return Registry;
		}

	}

	/** Input value marking a FKeyPosition slot the curve model left unwritten (handle no longer resolves). */
	static constexpr double UnresolvedKeyInputSentinel = TNumericLimits<double>::Lowest();

	TOptional<TPair<FFrameNumber, FFrameNumber>> FCurveEditorTimePosingToolExtension::GetSelectedKeyFrameRange(const FCurveEditor& InCurveEditor)
	{
		const FCurveEditorSelection& Selection = InCurveEditor.GetSelection();
		if (Selection.IsEmpty())
		{
			return TOptional<TPair<FFrameNumber, FFrameNumber>>();
		}

		TOptional<double> MinSeconds;
		TOptional<double> MaxSeconds;
		TArray<FKeyPosition> ScratchPositions;

		for (const TPair<FCurveModelID, FKeyHandleSet>& Pair : Selection.GetAll())
		{
			FCurveModel* Curve = InCurveEditor.FindCurve(Pair.Key);
			if (!Curve)
			{
				continue;
			}

			const TArrayView<const FKeyHandle> Keys = Pair.Value.AsArray();
			if (Keys.Num() == 0)
			{
				continue;
			}

			// Pre-seed a sentinel: curve models only write entries whose handle still resolves, and
			// FCurveEditorSelection is not pruned when keys are deleted from the Sequencer track area,
			// so a stale handle would otherwise contribute a default-constructed key at 0 seconds and
			// drag the band to the start of the sequence.
			ScratchPositions.Init(FKeyPosition(UnresolvedKeyInputSentinel, 0.0), Keys.Num());
			Curve->GetKeyPositions(Keys, ScratchPositions);

			for (const FKeyPosition& Position : ScratchPositions)
			{
				if (Position.InputValue == UnresolvedKeyInputSentinel)
				{
					continue;
				}

				MinSeconds = MinSeconds.IsSet() ? FMath::Min(*MinSeconds, Position.InputValue) : Position.InputValue;
				MaxSeconds = MaxSeconds.IsSet() ? FMath::Max(*MaxSeconds, Position.InputValue) : Position.InputValue;
			}
		}

		if (!MinSeconds.IsSet() || !MaxSeconds.IsSet())
		{
			return TOptional<TPair<FFrameNumber, FFrameNumber>>();
		}

		const FFrameRate TickResolution = Private::GetTickResolution(InCurveEditor);
		return TPair<FFrameNumber, FFrameNumber>(
			TickResolution.AsFrameNumber(*MinSeconds),
			TickResolution.AsFrameNumber(*MaxSeconds));
	}

	FCurveEditorTimePosingToolExtension* FCurveEditorTimePosingToolExtension::FindForCurveEditor(const FCurveEditor& InCurveEditor)
	{
		if (FCurveEditorTimePosingToolExtension** Found = Private::GetExtensionRegistry().Find(&InCurveEditor))
		{
			return *Found;
		}
		return nullptr;
	}

	FCurveEditorTimePosingToolExtension::FCurveEditorTimePosingToolExtension(TWeakPtr<FCurveEditor> InCurveEditor)
		: WeakCurveEditor(InCurveEditor)
	{
		if (const TSharedPtr<FCurveEditor> CurveEditor = InCurveEditor.Pin())
		{
			Private::GetExtensionRegistry().Add(CurveEditor.Get(), this);
		}
	}

	FCurveEditorTimePosingToolExtension::~FCurveEditorTimePosingToolExtension()
	{
		// The owning FCurveEditor may already be destroyed by the time TUniquePtr deletes us, so
		// WeakCurveEditor.Pin() can return null. Locate ourselves by value to be safe.
		Private::FExtensionRegistry& Registry = Private::GetExtensionRegistry();
		for (auto It = Registry.CreateIterator(); It; ++It)
		{
			if (It.Value() == this)
			{
				It.RemoveCurrent();
				break;
			}
		}
	}

	FTimePosingSequencerExtension* FCurveEditorTimePosingToolExtension::ResolveExtension() const
	{
		TSharedPtr<ISequencer> Sequencer = CachedWeakSequencer.Pin();
		if (!Sequencer)
		{
			Sequencer = Private::FindSequencerForCurveEditor(WeakCurveEditor.Pin());
			if (!Sequencer)
			{
				return nullptr;
			}
			CachedWeakSequencer = Sequencer;
		}

		const TSharedPtr<::UE::Sequencer::FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
		if (!ViewModel)
		{
			return nullptr;
		}

		return ViewModel->CastDynamic<FTimePosingSequencerExtension>();
	}

	FTimePosingTool* FCurveEditorTimePosingToolExtension::ResolveTool() const
	{
		if (FTimePosingSequencerExtension* Ext = ResolveExtension())
		{
			return &Ext->GetTool().Get();
		}
		return nullptr;
	}

	TFunction<double(FFrameNumber)> FCurveEditorTimePosingToolExtension::MakeFrameToLocalPixelX(const FGeometry& InGeometry) const
	{
		const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Pin();
		if (!CurveEditor)
		{
			return TFunction<double(FFrameNumber)>();
		}

		const FCurveEditorScreenSpaceH HorizontalTransform = CurveEditor->GetPanelInputSpace();
		const FFrameRate TickResolution = Private::GetTickResolution(*CurveEditor);

		return [HorizontalTransform, TickResolution](FFrameNumber InFrame) -> double
		{
			const double Seconds = TickResolution.AsSeconds(FFrameTime(InFrame));
			return HorizontalTransform.SecondsToScreen(Seconds);
		};
	}

	FFrameNumber FCurveEditorTimePosingToolExtension::LocalPixelXToFrame(double InLocalX) const
	{
		const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Pin();
		if (!CurveEditor)
		{
			return FFrameNumber(0);
		}

		const FCurveEditorScreenSpaceH HorizontalTransform = CurveEditor->GetPanelInputSpace();
		const FFrameRate TickResolution = Private::GetTickResolution(*CurveEditor);

		const double Seconds = HorizontalTransform.ScreenToSeconds(InLocalX);
		return TickResolution.AsFrameNumber(Seconds);
	}

	void FCurveEditorTimePosingToolExtension::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 PaintOnLayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
	{
		const FTimePosingTool* Tool = ResolveTool();
		if (!Tool)
		{
			return;
		}

		TFunction<double(FFrameNumber)> FrameToPixel = MakeFrameToLocalPixelX(AllottedGeometry);
		if (!FrameToPixel)
		{
			return;
		}

		// Anchor bars on top; the band is painted under the curves in OnPaintUnderlay.
		InteractionAdapter.PaintAnchors(
			AllottedGeometry,
			OutDrawElements,
			PaintOnLayerId,
			bParentEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect,
			FrameToPixel,
			Tool);
	}

	void FCurveEditorTimePosingToolExtension::OnPaintUnderlay(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 PaintOnLayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
	{
		const FTimePosingTool* Tool = ResolveTool();
		if (!Tool)
		{
			return;
		}

		TFunction<double(FFrameNumber)> FrameToPixel = MakeFrameToLocalPixelX(AllottedGeometry);
		if (!FrameToPixel)
		{
			return;
		}

		InteractionAdapter.PaintBand(
			AllottedGeometry,
			OutDrawElements,
			PaintOnLayerId,
			bParentEnabled ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect,
			FrameToPixel,
			Tool);
	}

	FReply FCurveEditorTimePosingToolExtension::OnKeyDown(TSharedRef<SWidget> OwningWidget, const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
	{
		InteractionAdapter.SetScrubbing(IsScrubTimeKeyEvent(InKeyEvent));
		return FReply::Unhandled();
	}

	FReply FCurveEditorTimePosingToolExtension::OnKeyUp(TSharedRef<SWidget> OwningWidget, const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
	{
		InteractionAdapter.SetScrubbing(false);
		return FReply::Unhandled();
	}

	FReply FCurveEditorTimePosingToolExtension::OnMouseButtonDown(TSharedRef<SWidget> OwningWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
	{
		TFunction<double(FFrameNumber)> FrameToPixel = MakeFrameToLocalPixelX(MyGeometry);
		return InteractionAdapter.OnMouseButtonDown(OwningWidget.Get(), MyGeometry, MouseEvent, FrameToPixel, ResolveTool());
	}

	FReply FCurveEditorTimePosingToolExtension::OnMouseMove(TSharedRef<SWidget> OwningWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
	{
		TFunction<FFrameNumber(double)> PixelToFrame = [this](double InLocalX) { return LocalPixelXToFrame(InLocalX); };
		return InteractionAdapter.OnMouseMove(OwningWidget.Get(), MyGeometry, MouseEvent, PixelToFrame, ResolveTool());
	}

	FReply FCurveEditorTimePosingToolExtension::OnMouseButtonUp(TSharedRef<SWidget> OwningWidget, const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
	{
		return InteractionAdapter.OnMouseButtonUp(OwningWidget.Get(), MyGeometry, MouseEvent, ResolveTool());
	}

	void FCurveEditorTimePosingToolExtension::OnFocusLost(const FFocusEvent& InFocusEvent)
	{
		InteractionAdapter.OnFocusLost(InFocusEvent, ResolveTool());
	}

	void FCurveEditorTimePosingToolExtension::OnToolActivated()
	{
		FTimePosingSequencerExtension* Ext = ResolveExtension();
		if (!Ext)
		{
			return;
		}

		// No seeding here: SetActive resolves the whole seed itself, including asking us back for the
		// key selection via GetSelectedKeyFrameRange. Doing it in both places raced, because this
		// runs after the SetActive that dispatched to us.

		// Keep the per-Sequencer extension in sync. SetActive() is idempotent (if the canonical
		// Toggle drove us here, SetActive(true) was already what made the curve editor activate
		// us, so this is a no-op via the early-out). Pass bDispatchToCurveEditor=false to avoid
		// recursing back into MakeToolActive when this update DOES flip the state (e.g., user
		// switched from Retime to TimePosing via some other path that bypassed Toggle).
		Ext->SetActive(true, /*bDispatchToCurveEditor=*/false);
	}

	void FCurveEditorTimePosingToolExtension::OnToolDeactivated()
	{
		InteractionAdapter.Reset();

		// Same idempotent, non-recursing sync. When the user picks Retime/Transform/Lattice the
		// curve editor deactivates us first; we propagate the off-state to Sequencer overlay +
		// SimpleView via the broadcast.
		if (FTimePosingSequencerExtension* Ext = ResolveExtension())
		{
			Ext->SetActive(false, /*bDispatchToCurveEditor=*/false);
		}
	}

	void FCurveEditorTimePosingToolExtension::BindCommands(TSharedRef<FUICommandList> CommandBindings)
	{
		// Bind ActivateTimePosingTool to the canonical Toggle path - the curve editor tool menu
		// entry, the ControlRig toolkit button, and (later) a keyboard hotkey all route through
		// the same three free functions.
		CommandBindings->MapAction(
			FTimePosingCommands::Get().ActivateTimePosingTool,
			FExecuteAction::CreateStatic(&ToggleActiveSequencerTimePosing),
			FCanExecuteAction::CreateStatic(&CanToggleActiveSequencerTimePosing),
			FIsActionChecked::CreateStatic(&IsActiveSequencerTimePosingActive));

		// Phase 2d - proactive sync. If the user toggled Time Posing ON while this curve editor
		// was closed, the per-Sequencer extension is already active but our curve editor isn't
		// showing us as the current tool yet. BindCommands runs once during curve editor panel
		// construction (after AddTool has assigned our ToolID) - it's the earliest reliable hook
		// to catch up. SetActive's re-entrancy guard handles the case where we're already in
		// sync (no infinite recursion).
		if (FTimePosingSequencerExtension* Ext = ResolveExtension())
		{
			if (Ext->IsActive())
			{
				if (const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Pin())
				{
					if (!CurveEditor->IsToolActive(ToolID))
					{
						CurveEditor->MakeToolActive(ToolID);
					}
				}
			}
		}
	}

	FText FCurveEditorTimePosingToolExtension::GetLabel() const
	{
		return FTimePosingCommands::Get().ActivateTimePosingTool->GetLabel();
	}

	FText FCurveEditorTimePosingToolExtension::GetDescription() const
	{
		return FTimePosingCommands::Get().ActivateTimePosingTool->GetDescription();
	}

	FSlateIcon FCurveEditorTimePosingToolExtension::GetIcon() const
	{
		return FTimePosingCommands::Get().ActivateTimePosingTool->GetIcon();
	}

	bool FCurveEditorTimePosingToolExtension::IsScrubTimeKeyEvent(const FKeyEvent& InKeyEvent) const
	{
		const FCurveEditorCommands& Commands = FCurveEditorCommands::Get();
		for (uint32 i = 0; i < static_cast<uint8>(EMultipleKeyBindingIndex::NumChords); ++i)
		{
			const EMultipleKeyBindingIndex ChordIndex = static_cast<EMultipleKeyBindingIndex>(i);
			const FInputChord& Chord = *Commands.ScrubTime->GetActiveChord(ChordIndex);
			if (Chord.IsValidChord() && InKeyEvent.GetKey() == Chord.Key)
			{
				return true;
			}
		}
		return false;
	}
}

#undef LOCTEXT_NAMESPACE
