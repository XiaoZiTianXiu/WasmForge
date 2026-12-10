// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimePosing/Sequencer/TimePosingSequencerExtension.h"

#include "Channels/MovieSceneChannel.h"
#include "Curves/KeyHandle.h"
#include "CurveEditor.h"
#include "ISequencer.h"
#include "MVVM/CurveEditorExtension.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Misc/FrameRate.h"
#include "MovieSceneSection.h"
#include "MovieSceneTimeHelpers.h"
#include "ScopedTransaction.h"
#include "TimePosing/CurveEditor/CurveEditorTimePosingToolExtension.h"
#include "TimePosing/TimePosingData.h"
#include "TimePosing/TimePosingSettings.h"
#include "TimePosing/TimePosingTool.h"

namespace UE::AIE::TimePosing
{
	namespace Private
	{
		/** Marks an OutTimes slot that a channel left unwritten because the handle no longer resolves. */
		static constexpr int32 UnresolvedKeyTimeSentinel = TNumericLimits<int32>::Lowest();

		/**
		 * Round a tick span to a whole number of display frames, never below InMinFrames frames.
		 * Used when carrying widths across a re-seed so the anchors stay on the display-frame grid
		 * even if the span was measured against a different frame rate.
		 */
		static int32 RoundToDisplayFrames(int32 InTicks, int32 InTicksPerFrame, int32 InMinFrames)
		{
			const int32 Frames = FMath::DivideAndRoundNearest(FMath::Max(InTicks, 0), InTicksPerFrame);
			return FMath::Max(Frames, InMinFrames) * InTicksPerFrame;
		}

		/**
		 * Walk the Sequencer's key selection and return the min/max key time as ticks, or unset when
		 * nothing usable is selected.
		 *
		 * Times come from the raw FMovieSceneChannel rather than IKeyArea deliberately.
		 * IKeyArea::GetKeyTimes adds the channel's section offset to every time it hands back, but
		 * UTimePosingData::ComputeWeight compares the anchors against raw channel times (and so does
		 * the curve editor path), so an offset channel would seed the band a section-start away from
		 * the keys it is meant to cover.
		 *
		 * Handles are grouped per channel so each channel resolves once instead of once per key -
		 * a box-select can carry thousands of handles and this runs on activation, on the UI thread.
		 */
		static TOptional<TPair<FFrameNumber, FFrameNumber>> GetSelectedSequencerKeyRange(
			const TSharedPtr<::UE::Sequencer::FSequencerEditorViewModel>& InViewModel)
		{
			if (!InViewModel)
			{
				return TOptional<TPair<FFrameNumber, FFrameNumber>>();
			}

			const TSharedPtr<::UE::Sequencer::FSequencerSelection> Selection = InViewModel->GetSelection();
			if (!Selection)
			{
				return TOptional<TPair<FFrameNumber, FFrameNumber>>();
			}

			const ::UE::Sequencer::FKeySelection& KeySelection = Selection->KeySelection;

			TMap<::UE::Sequencer::FChannelModel*, TArray<FKeyHandle>> HandlesByChannel;
			for (const FKeyHandle KeyHandle : KeySelection.GetSelected())
			{
				const ::UE::Sequencer::TViewModelPtr<::UE::Sequencer::FChannelModel> Channel = KeySelection.GetModelForKey(KeyHandle);
				if (Channel)
				{
					HandlesByChannel.FindOrAdd(Channel.Get()).Add(KeyHandle);
				}
			}

			TOptional<FFrameNumber> Min;
			TOptional<FFrameNumber> Max;
			TArray<FFrameNumber> ScratchTimes;

			for (const TPair<::UE::Sequencer::FChannelModel*, TArray<FKeyHandle>>& Pair : HandlesByChannel)
			{
				FMovieSceneChannel* Channel = Pair.Key->GetChannel();
				if (!Channel)
				{
					continue;
				}

				// Skip locked and stale content, matching what FCurveEditorSelection prunes on the
				// curve editor side and what UE::Sequencer::GatherAllSelectedKeyframes checks. Framing
				// the band on keys the tool cannot write would look like the tool was broken.
				const UMovieSceneSection* Section = Pair.Key->GetSection();
				if (!IsValid(Section) || Section->IsReadOnly())
				{
					continue;
				}

				// Channels leave slots for unresolved handles untouched, so pre-seed a sentinel and
				// drop whatever still holds it. Keys deleted from the track area are not pruned from
				// the selection, so stale handles do reach us.
				ScratchTimes.Init(FFrameNumber(UnresolvedKeyTimeSentinel), Pair.Value.Num());
				Channel->GetKeyTimes(Pair.Value, ScratchTimes);

				for (const FFrameNumber Time : ScratchTimes)
				{
					if (Time.Value == UnresolvedKeyTimeSentinel)
					{
						continue;
					}

					Min = Min.IsSet() ? FFrameNumber(FMath::Min(Min->Value, Time.Value)) : Time;
					Max = Max.IsSet() ? FFrameNumber(FMath::Max(Max->Value, Time.Value)) : Time;
				}
			}

			if (!Min.IsSet() || !Max.IsSet())
			{
				return TOptional<TPair<FFrameNumber, FFrameNumber>>();
			}

			return TPair<FFrameNumber, FFrameNumber>(*Min, *Max);
		}
	}

	UE_SEQUENCER_DEFINE_VIEW_MODEL_TYPE_ID(FTimePosingSequencerExtension);

	FTimePosingSequencerExtension::FTimePosingSequencerExtension()
		: Tool(MakeShared<FTimePosingTool>())
	{
	}

	FTimePosingSequencerExtension::~FTimePosingSequencerExtension()
	{
		// Idempotent: harmless if Start was never called (still-active sessions get cleaned up here).
		ViewportInteractor.Stop();

		if (RangeLinkTickerHandle.IsValid())
		{
			FTSTicker::RemoveTicker(RangeLinkTickerHandle);
			RangeLinkTickerHandle.Reset();
		}

		// Remove any still-bound time-changed callback so the Sequencer doesn't fire into a
		// freed member function during shutdown.
		if (TimeChangedHandle.IsValid())
		{
			if (const TSharedPtr<ISequencer> Sequencer = GetSequencer())
			{
				Sequencer->OnGlobalTimeChanged().Remove(TimeChangedHandle);
			}
			TimeChangedHandle.Reset();
		}
	}

	void FTimePosingSequencerExtension::OnCreated(TSharedRef<::UE::Sequencer::FViewModel> InOwner)
	{
		WeakOwnerModel = InOwner->CastThisShared<::UE::Sequencer::FSequencerEditorViewModel>();
	}

	FTimePosingSequencerExtension* FTimePosingSequencerExtension::FindActive(const TSharedPtr<ISequencer>& InSequencer)
	{
		FTimePosingSequencerExtension* Extension = Find(InSequencer);
		return (Extension && Extension->IsActive()) ? Extension : nullptr;
	}

	FTimePosingSequencerExtension* FTimePosingSequencerExtension::Find(const TSharedPtr<ISequencer>& InSequencer)
	{
		const TSharedPtr<::UE::Sequencer::FSequencerEditorViewModel> ViewModel = InSequencer.IsValid() ? InSequencer->GetViewModel() : nullptr;
		return ViewModel ? ViewModel->CastDynamic<FTimePosingSequencerExtension>() : nullptr;
	}

	bool FTimePosingSequencerExtension::SetAnchors(FFrameNumber InFarLeft, FFrameNumber InMiddleLeft, FFrameNumber InMiddleRight, FFrameNumber InFarRight)
	{
		UTimePosingData* Data = Tool->GetData();
		if (!Data)
		{
			return false;
		}

		FScopedTransaction Transaction(NSLOCTEXT("TimePosingSequencerExtension", "SetTimePosingRange", "Set Time Posing Range"));
		Data->Modify();
		if (!Data->SetAnchors(InFarLeft, InMiddleLeft, InMiddleRight, InFarRight))
		{
			Transaction.Cancel();
			return false;
		}
		return true;
	}

	bool FTimePosingSequencerExtension::FrameSelectedKeys()
	{
		UTimePosingData* Data = Tool->GetData();
		const TOptional<TPair<FFrameNumber, FFrameNumber>> Range = Data ? ResolveSelectionKeyRange() : TOptional<TPair<FFrameNumber, FFrameNumber>>();
		if (!Range.IsSet())
		{
			return false;
		}

		FScopedTransaction Transaction(NSLOCTEXT("TimePosingSequencerExtension", "FrameTimePosingRange", "Frame Time Posing Range On Selected Keys"));
		Data->Modify();
		ApplyKeyRange(Range->Key, Range->Value);
		return true;
	}

	TSharedPtr<ISequencer> FTimePosingSequencerExtension::GetSequencer() const
	{
		const TSharedPtr<::UE::Sequencer::FSequencerEditorViewModel> Owner = WeakOwnerModel.Pin();
		return Owner.IsValid() ? Owner->GetSequencer() : nullptr;
	}

	void FTimePosingSequencerExtension::SetActive(bool bNewActive, bool bDispatchToCurveEditor)
	{
		// Re-entrancy guard: idempotent when value doesn't change. This is what prevents
		// infinite loops between curve editor MakeToolActive and our OnToolActivated/Deactivated
		// (which also call back into SetActive).
		if (bIsActive == bNewActive)
		{
			return;
		}

		if (bNewActive)
		{
			ApplyActivationSeed();
		}

		bIsActive = bNewActive;

		// Drive the viewport-gizmo interactor directly from SetActive - no separate OnActiveChanged
		// subscription needed. Start binds the CR gizmo delegates; Stop unbinds and drops the proxy.
		if (bNewActive)
		{
			ViewportInteractor.Start(this);

			RangeLinkTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FTimePosingSequencerExtension::TickRangeLink));

			// Listen for Sequencer time changes so the anchors follow the link mode.
			if (const TSharedPtr<ISequencer> Sequencer = GetSequencer())
			{
				TimeChangedHandle = Sequencer->OnGlobalTimeChanged().AddRaw(this, &FTimePosingSequencerExtension::OnSequencerTimeChanged);

				// No catch-up call here. ApplyActivationSeed has just placed the anchors against the
				// current playhead and rebased LastSequencerTime to it, so the handler would compute a
				// zero delta and do nothing. Catching up is what the seed itself now does.
			}
		}
		else
		{
			ViewportInteractor.Stop();

			if (RangeLinkTickerHandle.IsValid())
			{
				FTSTicker::RemoveTicker(RangeLinkTickerHandle);
				RangeLinkTickerHandle.Reset();
			}

			if (TimeChangedHandle.IsValid())
			{
				if (const TSharedPtr<ISequencer> Sequencer = GetSequencer())
				{
					Sequencer->OnGlobalTimeChanged().Remove(TimeChangedHandle);
				}
				TimeChangedHandle.Reset();
			}
		}

		if (bDispatchToCurveEditor)
		{
			DispatchToCurveEditor(bNewActive);
		}

		ActiveChangedDelegate.Broadcast(bIsActive);
	}

	TSharedPtr<FCurveEditor> FTimePosingSequencerExtension::GetCurveEditor() const
	{
		const TSharedPtr<::UE::Sequencer::FSequencerEditorViewModel> Owner = WeakOwnerModel.Pin();
		if (!Owner)
		{
			return nullptr;
		}

		const ::UE::Sequencer::FCurveEditorExtension* CurveExt =
			Owner->CastDynamic<::UE::Sequencer::FCurveEditorExtension>();
		return CurveExt ? CurveExt->GetCurveEditor() : nullptr;
	}

	bool FTimePosingSequencerExtension::IsCurveEditorOpen() const
	{
		const TSharedPtr<::UE::Sequencer::FSequencerEditorViewModel> Owner = WeakOwnerModel.Pin();
		if (!Owner)
		{
			return false;
		}

		const ::UE::Sequencer::FCurveEditorExtension* CurveExt =
			Owner->CastDynamic<::UE::Sequencer::FCurveEditorExtension>();
		return CurveExt != nullptr && CurveExt->IsCurveEditorOpen();
	}

	void FTimePosingSequencerExtension::DispatchToCurveEditor(bool bShouldBeActive)
	{
		const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditor();
		if (!CurveEditor)
		{
			return;
		}

		FCurveEditorTimePosingToolExtension* Adapter = FCurveEditorTimePosingToolExtension::FindForCurveEditor(*CurveEditor);
		if (!Adapter)
		{
			return;
		}

		const FCurveEditorToolID AdapterID = Adapter->GetToolID();
		const bool bIsCurrentlyActive = CurveEditor->IsToolActive(AdapterID);

		if (bShouldBeActive && !bIsCurrentlyActive)
		{
			CurveEditor->MakeToolActive(AdapterID);
		}
		else if (!bShouldBeActive && bIsCurrentlyActive)
		{
			CurveEditor->MakeToolActive(FCurveEditorToolID::Unset());
		}
	}

	void FTimePosingSequencerExtension::ApplyActivationSeed()
	{
		const TSharedPtr<ISequencer> Sequencer = GetSequencer();
		if (!Sequencer.IsValid())
		{
			return;
		}

		const FFrameNumber CurrentTime = Sequencer->GetLocalTime().Time.GetFrame();
		const bool bIsFirstSeed = !bHasBeenSeeded;

		// Lazy-creates the data UObject and refreshes the display rate. On the very first call it
		// also lays the four anchors out around CurrentTime from the settings widths - the "opened
		// for the first time" case for both modes. Later calls leave the existing layout alone.
		Tool->Initialize(CurrentTime, Sequencer->GetFocusedTickResolution(), Sequencer->GetFocusedDisplayRate());

		// Rebase the follow-mode reference before placing anything, so the explicit
		// OnSequencerTimeChanged at the end of SetActive sees Delta == 0 and leaves this layout put.
		LastSequencerTime = CurrentTime;
		bHasBeenSeeded = true;

		const UTimePosingSettings* Settings = GetDefault<UTimePosingSettings>();
		if (Settings && Settings->LinkMode == ETimePosingLinkMode::AroundRange)
		{
			// Fars follow the Sequencer range and middles the playhead; key selection is ignored.
			UpdateRangeLink();
			return;
		}

		if (Settings && Settings->LinkMode == ETimePosingLinkMode::CurrentFrame)
		{
			// The playhead defines the centre in this mode, so the key selection and the band's
			// previous position are both ignored - only its widths carry over. A first seed is
			// already centred by Initialize.
			if (!bIsFirstSeed)
			{
				RecenterOnCurrentFrame(CurrentTime);
			}
			return;
		}

		// Fixed: frame the middle band on the selected keys. With nothing selected the
		// anchors keep the centre and widths they had, or the defaults just laid down on a first seed.
		if (const TOptional<TPair<FFrameNumber, FFrameNumber>> Range = ResolveSelectionKeyRange())
		{
			ApplyKeyRange(Range->Key, Range->Value);
		}
	}

	TOptional<TPair<FFrameNumber, FFrameNumber>> FTimePosingSequencerExtension::ResolveSelectionKeyRange() const
	{
		// Curve editor selection wins, but only while its tab is actually open: the FCurveEditor is
		// built with the Sequencer widget and outlives the tab, holding its last selection, so keying
		// off GetCurveEditor() alone would let a stale curve selection beat the user's live track-area
		// selection long after they closed the panel.
		if (IsCurveEditorOpen())
		{
			if (const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditor())
			{
				if (TOptional<TPair<FFrameNumber, FFrameNumber>> Range = FCurveEditorTimePosingToolExtension::GetSelectedKeyFrameRange(*CurveEditor))
				{
					return Range;
				}
			}
		}

		return Private::GetSelectedSequencerKeyRange(WeakOwnerModel.Pin());
	}

	void FTimePosingSequencerExtension::ApplyKeyRange(FFrameNumber InMin, FFrameNumber InMax)
	{
		UTimePosingData* Data = Tool->GetData();
		if (!Data)
		{
			return;
		}

		const int32 TicksPerFrame = FMath::Max(Data->GetTicksPerDisplayFrame(), 1);

		// Snap the selection bounds to display frames. The middles are allowed to collapse onto
		// the same frame, so a single-key selection (or coincident min/max after snapping) just
		// gives MiddleLeft == MiddleRight at that frame; only the ordering invariant is enforced.
		const int32 SnappedMin = Data->SnapToDisplayFrame(InMin).Value;
		const int32 SnappedMax = FMath::Max(Data->SnapToDisplayFrame(InMax).Value, SnappedMin);

		// Offsets come from the live anchor positions, so a first seed reads back the settings
		// defaults and a later one reads back whatever the user has dragged to. Rounded to whole
		// display frames (minimum one) so the fars land on the grid and never collapse onto the
		// middles, including after a display-rate change.
		const int32 LeftOffset  = Private::RoundToDisplayFrames(Data->MiddleLeft.Value - Data->FarLeft.Value,   TicksPerFrame, /*InMinFrames=*/1);
		const int32 RightOffset = Private::RoundToDisplayFrames(Data->FarRight.Value - Data->MiddleRight.Value, TicksPerFrame, /*InMinFrames=*/1);

		Data->MiddleLeft  = FFrameNumber(SnappedMin);
		Data->MiddleRight = FFrameNumber(SnappedMax);
		Data->FarLeft     = FFrameNumber(SnappedMin - LeftOffset);
		Data->FarRight    = FFrameNumber(SnappedMax + RightOffset);
	}

	void FTimePosingSequencerExtension::RecenterOnCurrentFrame(FFrameNumber InCenter)
	{
		UTimePosingData* Data = Tool->GetData();
		if (!Data)
		{
			return;
		}

		const int32 TicksPerFrame = FMath::Max(Data->GetTicksPerDisplayFrame(), 1);

		// Widths, not positions. Each falloff keeps its own offset so a layout the user made
		// asymmetric comes back asymmetric, just moved onto the playhead.
		//
		// Round every span to whole display frames rather than carrying raw tick counts across. The
		// spans were measured against whatever grid was live when the user last dragged, so after a
		// display-rate change raw counts would place the anchors between frames - the one invariant
		// SeedAroundCenter and MoveAnchor both keep.
		const int32 CenterWidth = Private::RoundToDisplayFrames(Data->MiddleRight.Value - Data->MiddleLeft.Value, TicksPerFrame, /*InMinFrames=*/0);
		const int32 LeftOffset  = Private::RoundToDisplayFrames(Data->MiddleLeft.Value - Data->FarLeft.Value,     TicksPerFrame, /*InMinFrames=*/1);
		const int32 RightOffset = Private::RoundToDisplayFrames(Data->FarRight.Value - Data->MiddleRight.Value,   TicksPerFrame, /*InMinFrames=*/1);

		// An odd number of frames cannot straddle the playhead symmetrically on the grid, so the
		// remainder deliberately goes to the right: the band always starts at or before the playhead
		// and a single-frame band covers the current frame. Floor, not round, so this is a stated
		// choice rather than a rounding accident that flips direction with the frame rate.
		const int32 HalfCenterFrames = (CenterWidth / TicksPerFrame) / 2;
		const int32 NewMiddleLeft = Data->SnapToDisplayFrame(InCenter).Value - HalfCenterFrames * TicksPerFrame;

		Data->MiddleLeft  = FFrameNumber(NewMiddleLeft);
		Data->MiddleRight = FFrameNumber(NewMiddleLeft + CenterWidth);
		Data->FarLeft     = FFrameNumber(NewMiddleLeft - LeftOffset);
		Data->FarRight    = FFrameNumber(NewMiddleLeft + CenterWidth + RightOffset);
	}

	void FTimePosingSequencerExtension::OnSequencerTimeChanged()
	{
		UTimePosingData* Data = Tool->GetData();
		const TSharedPtr<ISequencer> Sequencer = GetSequencer();
		if (!Data || !Sequencer.IsValid())
		{
			return;
		}

		const FFrameNumber NewTime = Sequencer->GetLocalTime().Time.GetFrame();

		// Snap both endpoints to display frames before computing the shift. The playhead can land
		// on an arbitrary tick (sub-frame scrub, drag-while-paused, etc.), so subtracting snapped
		// values keeps the shift on a display-frame boundary even when neither raw endpoint is.
		// LastSequencerTime stores the raw playhead - update it unsnapped so a future snapped
		// comparison still measures absolute distance from the original sample.
		const FFrameNumber SnappedNew = Data->SnapToDisplayFrame(NewTime);
		const FFrameNumber SnappedOld = Data->SnapToDisplayFrame(LastSequencerTime);
		LastSequencerTime = NewTime;

		UpdateRangeLink();

		const int32 Delta = SnappedNew.Value - SnappedOld.Value;
		if (Delta == 0)
		{
			return;
		}

		const UTimePosingSettings* Settings = GetDefault<UTimePosingSettings>();
		if (!Settings || Settings->LinkMode != ETimePosingLinkMode::CurrentFrame)
		{
			return;
		}

		// Shift all four anchors by the playhead delta. This preserves each anchor's offset from
		// the local time exactly (including user-adjusted asymmetric layouts). Direct field
		// assignment - no MoveAnchor (which would clamp to neighbors and compress the layout
		// near timeline edges), no Modify() (auto-follow is not a user edit, not undoable).
		Data->FarLeft     = FFrameNumber(Data->FarLeft.Value     + Delta);
		Data->MiddleLeft  = FFrameNumber(Data->MiddleLeft.Value  + Delta);
		Data->MiddleRight = FFrameNumber(Data->MiddleRight.Value + Delta);
		Data->FarRight    = FFrameNumber(Data->FarRight.Value    + Delta);
	}

	void FTimePosingSequencerExtension::UpdateRangeLink()
	{
		const UTimePosingSettings* Settings = GetDefault<UTimePosingSettings>();
		if (!Settings || Settings->LinkMode != ETimePosingLinkMode::AroundRange)
		{
			bWasRangeLinked = false;
			return;
		}

		UTimePosingData* Data = Tool->GetData();
		const TSharedPtr<ISequencer> Sequencer = GetSequencer();
		if (!Data || !Sequencer.IsValid())
		{
			return;
		}

		// No bounded range: keep the current fars so the middles still follow the current time.
		TRange<FFrameNumber> Range = ResolveLinkRange(*Sequencer);
		if (Range.IsEmpty())
		{
			Range = TRange<FFrameNumber>(FFrameNumber(Data->FarLeft.Value + Data->GetTicksPerDisplayFrame()), Data->FarRight);
		}

		// Entering the mode: split the existing centre width around the current time.
		if (!bWasRangeLinked)
		{
			Data->ResetRangeHalfWidths();
			bWasRangeLinked = true;
		}

		// Lay out the anchors on the range around the current time (no Modify()).
		const FFrameNumber CurrentTime = Sequencer->GetLocalTime().Time.GetFrame();
		Data->ApplyRangeLink(UE::MovieScene::DiscreteInclusiveLower(Range), UE::MovieScene::DiscreteExclusiveUpper(Range), CurrentTime);
	}

	TRange<FFrameNumber> FTimePosingSequencerExtension::ResolveLinkRange(const ISequencer& InSequencer) const
	{
		const TRange<FFrameNumber> SelectionRange = InSequencer.GetSelectionRange();
		if (!SelectionRange.IsEmpty() && SelectionRange.HasLowerBound() && SelectionRange.HasUpperBound())
		{
			return SelectionRange;
		}

		const TRange<FFrameNumber> PlaybackRange = InSequencer.GetPlaybackRange();
		if (!PlaybackRange.IsEmpty() && PlaybackRange.HasLowerBound() && PlaybackRange.HasUpperBound())
		{
			return PlaybackRange;
		}

		return TRange<FFrameNumber>::Empty();
	}

	bool FTimePosingSequencerExtension::TickRangeLink(float InDeltaTime)
	{
		UpdateRangeLink();
		return true;
	}
}
