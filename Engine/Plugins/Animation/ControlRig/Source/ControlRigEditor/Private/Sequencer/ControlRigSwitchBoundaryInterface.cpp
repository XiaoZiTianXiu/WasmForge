// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sequencer/ControlRigSwitchBoundaryInterface.h"

#include "CoreGlobals.h"
#include "Templates/UnrealTemplate.h"
#include "ControlRig.h"
#include "ControlRigSpaceChannelEditors.h"
#include "ISequencer.h"
#include "Channels/MovieSceneChannelData.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Evaluation/MovieSceneEvaluationTemplateInstance.h"
#include "Rigs/RigHierarchyDefines.h"
#include "Sequencer/ControlRigSequencerHelpers.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigSpaceChannel.h"
#include "Tools/EvaluateSequencerTools.h"

namespace
{
	FMovieSceneControlRigSpaceChannel* AsSpaceChannel(const FSwitchBoundaryChannel& InBoundary)
	{
		return static_cast<FMovieSceneControlRigSpaceChannel*>(InBoundary.SwitchChannel);
	}

	// Evaluate the section at Frame and return the control's world transform there (in whatever space is active at Frame).
	FTransform CaptureControlWorldAtFrame(UControlRig* InControlRig, ISequencer* InSequencer, FName InControlName, FFrameNumber InFrame)
	{
		URigHierarchy* Hierarchy = InControlRig->GetHierarchy();
		const FRigElementKey ControlKey(InControlName, ERigElementType::Control);
		const FFrameRate TickResolution = InSequencer->GetFocusedTickResolution();
		// Warped transform, matching the space subsystem (the constraint path uses unwarped).
		const FMovieSceneInverseSequenceTransform LocalToRoot = InSequencer->GetFocusedMovieSceneSequenceTransform().Inverse();

		FFrameTime GlobalTime(InFrame);
		GlobalTime = LocalToRoot.TryTransformTime(GlobalTime).Get(GlobalTime);
		FMovieSceneContext SceneContext = FMovieSceneContext(FMovieSceneEvaluationRange(GlobalTime, TickResolution), InSequencer->GetPlaybackStatus()).SetHasJumped(true);
		// Evaluating the sequence can Modify() objects; keep those writes out of the active drag transaction (matches the constraint path).
		{
			TGuardValue<ITransaction*> TransactionGuard(GUndo, nullptr);
			InSequencer->GetEvaluationTemplate().EvaluateSynchronousBlocking(SceneContext);
			InControlRig->Evaluate_AnyThread();
		}
		return Hierarchy->GetGlobalTransform(ControlKey);
	}

	// Key a supplied world transform at Frame in whatever space is currently active there (keeps world; keys full transform).
	void KeyControlWorldInCurrentSpaceAtFrame(UControlRig* InControlRig, ISequencer* InSequencer, FName InControlName, FFrameNumber InFrame, const FTransform& InWorldTransform)
	{
		const FRigElementKey ControlKey(InControlName, ERigElementType::Control);
		const FFrameRate TickResolution = InSequencer->GetFocusedTickResolution();
		// Warped transform (matches the space subsystem; see CaptureControlWorldAtFrame).
		const FMovieSceneInverseSequenceTransform LocalToRoot = InSequencer->GetFocusedMovieSceneSequenceTransform().Inverse();

		FFrameTime GlobalTime(InFrame);
		GlobalTime = LocalToRoot.TryTransformTime(GlobalTime).Get(GlobalTime);
		FMovieSceneContext SceneContext = FMovieSceneContext(FMovieSceneEvaluationRange(GlobalTime, TickResolution), InSequencer->GetPlaybackStatus()).SetHasJumped(true);
		// Evaluating the sequence can Modify() objects; keep those writes out of the active drag transaction. The keying below stays in it.
		{
			TGuardValue<ITransaction*> TransactionGuard(GUndo, nullptr);
			InSequencer->GetEvaluationTemplate().EvaluateSynchronousBlocking(SceneContext);
			InControlRig->Evaluate_AnyThread();
		}

		FRigControlModifiedContext Context;
		Context.SetKey = EControlRigSetKey::Always;
		Context.LocalTime = TickResolution.AsSeconds(FFrameTime(InFrame));
		Context.KeyMask = (uint32)EControlRigContextChannelToKey::AllTransform;
		if (FRigControlElement* ControlElement = InControlRig->FindControl(InControlName))
		{
			UE::AIE::FSetTransformHelpers::SetControlGlobalTransform(InWorldTransform, InControlRig, ControlElement, Context);
		}
	}
}

void FSpaceSwitchBoundaryInterface::OnSwitchDragEnded()
{
	KeepWorldScratch.Reset();
}

void FSpaceSwitchBoundaryInterface::GetSwitchChannels(UMovieSceneSection* InSection, TArray<FSwitchBoundaryChannel>& OutChannels)
{
	UMovieSceneControlRigParameterSection* CRSection = Cast<UMovieSceneControlRigParameterSection>(InSection);
	if (!CRSection)
	{
		return;
	}

	for (FSpaceControlNameAndChannel& SpaceAndChannel : CRSection->GetSpaceChannels())
	{
		FSwitchBoundaryChannel Boundary;
		Boundary.Section = InSection;
		Boundary.SwitchChannel = &SpaceAndChannel.SpaceCurve;
		Boundary.Owner = this;
		Boundary.ControlName = SpaceAndChannel.ControlName;
		Boundary.ChildHash = INDEX_NONE;
		OutChannels.Add(Boundary);
	}
}

void FSpaceSwitchBoundaryInterface::GetBoundaryFrames(const FSwitchBoundaryChannel& InBoundary, TArray<FFrameNumber>& OutFrames)
{
	FMovieSceneControlRigSpaceChannel* Space = AsSpaceChannel(InBoundary);
	if (!Space)
	{
		return;
	}

	const TArrayView<const FFrameNumber> Times = Space->GetData().GetTimes();
	for (const FFrameNumber& Time : Times)
	{
		FMovieSceneControlRigSpaceBaseKey CurrentValue, PreviousValue;
		Space->Evaluate(Time, CurrentValue);
		Space->Evaluate(Time - 1, PreviousValue);
		if (CurrentValue != PreviousValue)
		{
			OutFrames.Add(Time);
		}
	}
}

void FSpaceSwitchBoundaryInterface::GetSwitchKeys(const FSwitchBoundaryChannel& InBoundary, TArray<TPair<FKeyHandle, FFrameNumber>>& OutKeys)
{
	FMovieSceneControlRigSpaceChannel* Space = AsSpaceChannel(InBoundary);
	if (!Space)
	{
		return;
	}

	auto Data = Space->GetData();
	const TArrayView<const FFrameNumber> Times = Data.GetTimes();
	OutKeys.Reserve(OutKeys.Num() + Times.Num());
	for (int32 Index = 0; Index < Times.Num(); ++Index)
	{
		OutKeys.Add(TPair<FKeyHandle, FFrameNumber>(Data.GetHandle(Index), Times[Index]));
	}
}

void FSpaceSwitchBoundaryInterface::GetCompanionChannels(const FSwitchBoundaryChannel& InBoundary,
	TArray<FMovieSceneFloatChannel*>& OutFloatChannels, TArray<FMovieSceneDoubleChannel*>& OutDoubleChannels)
{
	UMovieSceneControlRigParameterSection* CRSection = Cast<UMovieSceneControlRigParameterSection>(InBoundary.Section.Get());
	if (!CRSection)
	{
		return;
	}

	UControlRig* ControlRig = CRSection->GetControlRig();
	if (!ControlRig)
	{
		return;
	}

	// Canonical resolver: the control's channel-map entry and how many float channels its transform block occupies.
	const TPair<const FChannelMapInfo*, int32> ControlChannels =
		FControlRigSequencerHelpers::GetInfoAndNumFloatChannels(ControlRig, InBoundary.ControlName, CRSection);
	const FChannelMapInfo* ChannelInfo = ControlChannels.Key;
	const int32 NumChannels = ControlChannels.Value;
	if (!ChannelInfo || NumChannels == 0)
	{
		return;
	}

	const int32 ChannelIndex = ChannelInfo->ChannelIndex;
	const TArrayView<FMovieSceneFloatChannel*> AllFloatChannels = CRSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
	for (int32 Offset = 0; Offset < NumChannels && (ChannelIndex + Offset) < AllFloatChannels.Num(); ++Offset)
	{
		OutFloatChannels.Add(AllFloatChannels[ChannelIndex + Offset]);
	}
}

FString FSpaceSwitchBoundaryInterface::DescribeBoundary(const FSwitchBoundaryChannel& InBoundary) const
{
	return FString::Printf(TEXT("Space(%s)"), *InBoundary.ControlName.ToString());
}

void FSpaceSwitchBoundaryInterface::OnSwitchKeyDeleted(const FSwitchBoundaryChannel& InBoundary,
	TArrayView<const FKeyAddOrDeleteEventItem> InDeletedItems, const TSharedPtr<ISequencer>& InSequencer)
{
	UMovieSceneControlRigParameterSection* Section = Cast<UMovieSceneControlRigParameterSection>(InBoundary.Section.Get());
	FMovieSceneControlRigSpaceChannel* SpaceChannel = AsSpaceChannel(InBoundary);
	if (!Section || !Section->GetControlRig() || !SpaceChannel || !InSequencer)
	{
		return;
	}

	for (const FKeyAddOrDeleteEventItem& EventItem : InDeletedItems)
	{
		FControlRigSpaceChannelHelpers::SequencerSpaceChannelKeyDeleted(
			Section->GetControlRig(), InSequencer.Get(), InBoundary.ControlName, SpaceChannel, Section, EventItem.Frame);
	}
}

void FSpaceSwitchBoundaryInterface::CompensateAtBoundary(const FSwitchBoundaryChannel& InBoundary, FFrameNumber InBoundaryTime,
	bool bCompPreviousTick, const TSharedPtr<ISequencer>& InSequencer)
{
	UMovieSceneControlRigParameterSection* Section = Cast<UMovieSceneControlRigParameterSection>(InBoundary.Section.Get());
	if (!Section || !Section->GetControlRig() || !InSequencer)
	{
		return;
	}

	// Re-key one side of the boundary (chosen by bCompPreviousTick) from the other side's pose to keep world continuity.
	FControlRigSpaceChannelHelpers::CompensateIfNeeded(
		Section->GetControlRig(), InSequencer.Get(), Section, TOptional<FFrameNumber>(InBoundaryTime), bCompPreviousTick);
}

void FSpaceSwitchBoundaryInterface::RecompensateTraversedFrames(const FSwitchBoundaryChannel& InBoundary,
	FFrameNumber InOldFrame, FFrameNumber InNewFrame, bool bOldFrameAuthored, FFrameNumber InDragStartFrame,
	const FSwitchBoundaryPairValues& InCarriedPair, const TSharedPtr<ISequencer>& InSequencer)
{
	if (InOldFrame == InNewFrame || !InSequencer)
	{
		return;
	}
	UMovieSceneControlRigParameterSection* Section = Cast<UMovieSceneControlRigParameterSection>(InBoundary.Section.Get());
	FMovieSceneControlRigSpaceChannel* SpaceChannel = AsSpaceChannel(InBoundary);
	if (!Section || !Section->GetControlRig() || !SpaceChannel)
	{
		return;
	}

	// Read the boundary's two spaces at InOldFrame (the switch key hasn't committed to InNewFrame yet).
	FMovieSceneControlRigSpaceBaseKey SpaceAfter, SpaceBefore;
	SpaceChannel->Evaluate(InOldFrame, SpaceAfter);
	SpaceChannel->Evaluate(InOldFrame - 1, SpaceBefore);
	if (SpaceAfter == SpaceBefore)
	{
		return; // no boundary at the current position -> nothing to recompensate
	}

	const bool bForward = InNewFrame > InOldFrame;
	// Shared CVAR, same as constraints: 0 = impose offset, 1 = keep swept world, 2 = keep world + hold key, 3 = 2 + boundary keeps existing world.
	const int32 Mode = GetSwitchBoundaryOccupiedLandingMode();

	// Mode 2/3 keep-world scratch (hold key), keyed by (control, drag-start) so two keys on one control keep separate state.
	FKeepWorldScratch* Scratch = (Mode == 2 || Mode == 3) ? &KeepWorldScratch.FindOrAdd(MakeTuple(InBoundary.ControlName, InDragStartFrame)) : nullptr;
	if (Scratch && !Scratch->DragStartWorld.IsSet())
	{
		// First event of this key's drag (InDragStartFrame == InOldFrame here): capture the hold-key world and authored flag.
		Scratch->bDragStartAuthored = bOldFrameAuthored;
		Scratch->DragStartWorld = CaptureControlWorldAtFrame(Section->GetControlRig(), InSequencer.Get(), InBoundary.ControlName, InDragStartFrame);
	}

	TArray<FMovieSceneFloatChannel*> FloatChannels;
	TArray<FMovieSceneDoubleChannel*> DoubleChannels;
	GetCompanionChannels(InBoundary, FloatChannels, DoubleChannels);

	// Whether the drag landed the boundary on a pre-existing companion key (checked before relocate writes the pair there).
	bool bLandedOnKey = false;
	for (const FMovieSceneFloatChannel* Channel : FloatChannels) { if (Channel && Channel->GetData().GetTimes().Contains(InNewFrame)) { bLandedOnKey = true; break; } }
	for (const FMovieSceneDoubleChannel* Channel : DoubleChannels) { if (Channel && Channel->GetData().GetTimes().Contains(InNewFrame)) { bLandedOnKey = true; break; } }

	// Mode 3: sample the child's existing world at the boundary's own frames now (pre-commit), re-keyed after compensation below.
	TOptional<FTransform> BoundaryWorldNew, BoundaryWorldPrev;
	if (Mode == 3)
	{
		BoundaryWorldNew = CaptureControlWorldAtFrame(Section->GetControlRig(), InSequencer.Get(), InBoundary.ControlName, InNewFrame);
		BoundaryWorldPrev = CaptureControlWorldAtFrame(Section->GetControlRig(), InSequencer.Get(), InBoundary.ControlName, InNewFrame - 1);
	}

	// Recompensate the swept keys: mode 0 imposes here; modes 1/2/3 capture each swept world here for the deferred re-key below.
	TArray<FFrameNumber> DeferredSweptFrames;
	TArray<FTransform> DeferredSweptWorlds; // parallel to DeferredSweptFrames
	RelocateSweptSwitchBoundaryPair(FloatChannels, DoubleChannels, InOldFrame, InNewFrame, bOldFrameAuthored, InCarriedPair,
		[Mode, bForward, Section, &InSequencer, &InBoundary, &InCarriedPair, &FloatChannels, &DoubleChannels, &DeferredSweptFrames, &DeferredSweptWorlds](const TArray<FFrameNumber>& FlipFrames)
		{
			if (Mode == 0)
			{
				// Impose: snap each swept key to the boundary's inside value (T-1 forward, T backward). Both directions,
				// unlike constraints - a space always has an offset, there is no off/free side.
				TArray<FFrameNumber> Sorted = FlipFrames;
				Sorted.Sort();
				auto Impose = [&Sorted](auto* Channel, const auto& OrigOpt)
				{
					if (!Channel || !OrigOpt.IsSet()) { return; }
					auto Data = Channel->GetData();
					const auto Value = OrigOpt.GetValue();
					for (const FFrameNumber& Frame : Sorted)
					{
						const TArrayView<const FFrameNumber> Times = Data.GetTimes();
						for (int32 K = 0; K < Times.Num(); ++K) { if (Times[K] == Frame) { Data.GetValues()[K] = Value; break; } }
					}
				};
				for (int32 Index = 0; Index < FloatChannels.Num(); ++Index)
				{
					Impose(FloatChannels[Index], bForward
						? (InCarriedPair.FloatT1.IsValidIndex(Index) ? InCarriedPair.FloatT1[Index] : TOptional<FMovieSceneFloatValue>())
						: (InCarriedPair.FloatT.IsValidIndex(Index)  ? InCarriedPair.FloatT[Index]  : TOptional<FMovieSceneFloatValue>()));
				}
				for (int32 Index = 0; Index < DoubleChannels.Num(); ++Index)
				{
					Impose(DoubleChannels[Index], bForward
						? (InCarriedPair.DoubleT1.IsValidIndex(Index) ? InCarriedPair.DoubleT1[Index] : TOptional<FMovieSceneDoubleValue>())
						: (InCarriedPair.DoubleT.IsValidIndex(Index)  ? InCarriedPair.DoubleT[Index]  : TOptional<FMovieSceneDoubleValue>()));
				}
			}
			else
			{
				// Modes 1/2/3: capture each swept key's world (pre-relocate), re-keyed after compensation below.
				for (const FFrameNumber& Frame : FlipFrames)
				{
					DeferredSweptFrames.Add(Frame);
					DeferredSweptWorlds.Add(CaptureControlWorldAtFrame(Section->GetControlRig(), InSequencer.Get(), InBoundary.ControlName, Frame));
				}
			}
		});

	// Commit the switch key to InNewFrame (idempotent).
	{
		auto Data = SpaceChannel->GetData();
		const TArrayView<const FFrameNumber> Times = Data.GetTimes();
		bool bAlreadyAtNew = false;
		int32 OldIndex = INDEX_NONE;
		for (int32 Index = 0; Index < Times.Num(); ++Index)
		{
			if (Times[Index] == InNewFrame) { bAlreadyAtNew = true; break; }
			if (Times[Index] == InOldFrame) { OldIndex = Index; }
		}
		if (!bAlreadyAtNew && OldIndex != INDEX_NONE)
		{
			Data.MoveKey(OldIndex, InNewFrame);
		}
	}

	// Compensate the boundary to keep world; keep the non-Parent (entered) side - T when it's non-Parent, else T-1.
	const bool bCompPreviousTick = (SpaceAfter.SpaceType != EMovieSceneControlRigSpaceType::Parent);
	CompensateAtBoundary(InBoundary, InNewFrame, bCompPreviousTick, InSequencer);

	// Re-key each swept key's captured world into its now-active space, keying the full transform.
	for (int32 Index = 0; Index < DeferredSweptFrames.Num(); ++Index)
	{
		KeyControlWorldInCurrentSpaceAtFrame(Section->GetControlRig(), InSequencer.Get(), InBoundary.ControlName, DeferredSweptFrames[Index], DeferredSweptWorlds[Index]);
	}

	// Mode 3: re-key the boundary's own pair to the child's existing world on each sub-tick side (keeps world, offset changes).
	if (Mode == 3)
	{
		auto RekeyBoundaryWorld = [Section, &InSequencer, &InBoundary, &DeferredSweptFrames](FFrameNumber Frame, const TOptional<FTransform>& World)
		{
			// Skip a frame the deferred swept loop already re-keyed to the same world (backward drag lands the boundary on a swept key).
			if (!World.IsSet() || DeferredSweptFrames.Contains(Frame)) { return; }
			KeyControlWorldInCurrentSpaceAtFrame(Section->GetControlRig(), InSequencer.Get(), InBoundary.ControlName, Frame, World.GetValue());
		};
		RekeyBoundaryWorld(InNewFrame, BoundaryWorldNew);
		RekeyBoundaryWorld(InNewFrame - 1, BoundaryWorldPrev);
	}

	// Mode 2/3: also restore a hold key at the drag-start frame with the control's original world, if the drag net-swept a key.
	if (Scratch)
	{
		const FFrameNumber StartFrame = InDragStartFrame;
		const FFrameNumber Lo = FMath::Min(StartFrame, InNewFrame);
		const FFrameNumber Hi = FMath::Max(StartFrame, InNewFrame);
		// Net-swept = a companion key strictly between the drag-start and current boundary (excluding the sub-tick pair).
		auto IsSweptUserKey = [Lo, Hi, InNewFrame, StartFrame](FFrameNumber F) -> bool
		{
			return F > Lo && F < Hi && F != (InNewFrame - 1) && F != (StartFrame - 1);
		};
		bool bNetSwept = false;
		for (const FMovieSceneFloatChannel* Channel : FloatChannels)
		{
			if (!Channel) { continue; }
			for (const FFrameNumber& T : Channel->GetData().GetTimes()) { if (IsSweptUserKey(T)) { bNetSwept = true; break; } }
			if (bNetSwept) { break; }
		}
		if (!bNetSwept)
		{
			for (const FMovieSceneDoubleChannel* Channel : DoubleChannels)
			{
				if (!Channel) { continue; }
				for (const FFrameNumber& T : Channel->GetData().GetTimes()) { if (IsSweptUserKey(T)) { bNetSwept = true; break; } }
				if (bNetSwept) { break; }
			}
		}

		// Add the hold key when the drag swept past a key, landed on one, or in mode 3 always (never at the boundary's own pair).
		const bool bAtBoundaryPair = (StartFrame == InNewFrame || StartFrame == InNewFrame - 1);
		const bool bShouldHold = !bAtBoundaryPair && (Mode == 3 || bNetSwept || bLandedOnKey);
		if (bShouldHold && Scratch->DragStartWorld.IsSet())
		{
			// Restore the hold key at the drag-start frame from its captured world.
			KeyControlWorldInCurrentSpaceAtFrame(Section->GetControlRig(), InSequencer.Get(), InBoundary.ControlName, StartFrame, Scratch->DragStartWorld.GetValue());

			// Carry the drag-start key's original interp/tangents.
			for (int32 Index = 0; Index < FloatChannels.Num(); ++Index)
			{
				FMovieSceneFloatChannel* Channel = FloatChannels[Index];
				if (!Channel || !InCarriedPair.FloatT.IsValidIndex(Index) || !InCarriedPair.FloatT[Index].IsSet()) { continue; }
				auto Data = Channel->GetData();
				const TArrayView<const FFrameNumber> Times = Data.GetTimes();
				for (int32 K = 0; K < Times.Num(); ++K)
				{
					if (Times[K] == StartFrame)
					{
						FMovieSceneFloatValue& V = Data.GetValues()[K];
						const FMovieSceneFloatValue& Orig = InCarriedPair.FloatT[Index].GetValue();
						V.InterpMode = Orig.InterpMode; V.TangentMode = Orig.TangentMode; V.Tangent = Orig.Tangent;
						break;
					}
				}
			}
		}
		// Otherwise drop a hold key we added (mode 2 only - mode 3 always holds). Skip on the drag's authored start frame,
		// or when the drag-start frame is the boundary's own relocated pair.
		else if (Mode != 3 && !Scratch->bDragStartAuthored && !bAtBoundaryPair)
		{
			auto RemoveAt = [](auto* Channel, FFrameNumber Frame)
			{
				if (!Channel) { return; }
				auto Data = Channel->GetData();
				const TArrayView<const FFrameNumber> Times = Data.GetTimes();
				for (int32 K = 0; K < Times.Num(); ++K) { if (Times[K] == Frame) { Data.RemoveKey(K); return; } }
			};
			for (FMovieSceneFloatChannel* Channel : FloatChannels) { RemoveAt(Channel, StartFrame); }
			for (FMovieSceneDoubleChannel* Channel : DoubleChannels) { RemoveAt(Channel, StartFrame); }
		}
	}

	// Wind the control's rotation channels over the touched range.
	bool bWound = false;
	if (FRigControlElement* ControlElement = Section->GetControlRig()->FindControl(InBoundary.ControlName))
	{
		const int32 RotationOffset = FControlRigSpaceChannelHelpers::GetRotationChannelOffset(Section->GetControlRig()->GetHierarchy()->GetControlType(ControlElement));
		if (RotationOffset != INDEX_NONE && FloatChannels.Num() >= RotationOffset + 3)
		{
			const TArray<FMovieSceneFloatChannel*> FloatRotation = { FloatChannels[RotationOffset], FloatChannels[RotationOffset + 1], FloatChannels[RotationOffset + 2] };
			const FFrameNumber Lo = FMath::Min3(InDragStartFrame, InOldFrame, InNewFrame) - 1;
			const FFrameNumber Hi = FMath::Max3(InDragStartFrame, InOldFrame, InNewFrame);
			bWound = WindSwitchBoundaryRotation(Section, FloatRotation, TArray<FMovieSceneDoubleChannel*>(), Lo, Hi);
		}
	}

	// Re-solve tangents on every channel we rewrote (deferred/boundary re-keys in modes 1/2/3, and the mode 2/3 hold key).
	if (DeferredSweptFrames.Num() > 0 || Scratch || bWound)
	{
		for (FMovieSceneFloatChannel* Channel : FloatChannels) { if (Channel) { Channel->AutoSetTangents(); } }
		for (FMovieSceneDoubleChannel* Channel : DoubleChannels) { if (Channel) { Channel->AutoSetTangents(); } }
	}
}
