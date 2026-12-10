// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigMirrorTweenModel.h"

#include "Channels/MovieSceneChannelData.h"
#include "ControlRig.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditMode/ControlRigEditModeSettings.h"
#include "EditorModeManager.h"
#include "ISequencer.h"
#include "LevelEditorViewport.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FrameRate.h"
#include "MovieSceneSequence.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyDefines.h"
#include "Rigs/RigHierarchyElements.h"
#include "Sequencer/ControlRigSelectedKeys.h"
#include "Sequencer/ControlRigSequencerHelpers.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Tools/ControlRigPoseController.h"

namespace UE::ControlRigEditor
{
namespace MirrorTweenDetail
{

/** A float channel the mirror is expected to key, plus the state it was in before the mirror ran. */
struct FMirrorTarget
{
	TWeakObjectPtr<UMovieSceneControlRigParameterSection> WeakSection;
	FMovieSceneFloatChannel* Channel = nullptr;
	/** Where the mirror will write, i.e. the source key time put through the same seconds round trip the keying path uses. */
	FFrameNumber KeyFrame;
	/** The channel's value at KeyFrame before the mirror ran; the blend's origin when the mirror has to create the key. */
	float ValueBeforeMirror = 0.f;
	/** Set when the channel already had a key at KeyFrame; then PreExistingKey is the exact state to blend from and restore to. */
	bool bHadKey = false;
	FMovieSceneFloatValue PreExistingKey;
	/** Euler rotation channels blend on the shortest path, since mirroring routinely lands ~180 degrees away. */
	bool bIsRotation = false;
};

/**
 * @return InFrame put through the same seconds round trip the Control Rig keying path performs.
 * Keys are written via FRigControlModifiedContext::LocalTime, which stores seconds as a float, so the frame the key
 * lands on is not necessarily the frame it was requested at. Snapshotting where the key will actually land keeps the
 * before/after states describing one and the same key instead of leaving an orphan behind.
 */
static FFrameNumber ResolveKeyFrame(const FFrameRate& InTickResolution, FFrameNumber InFrame)
{
	const float Seconds = (float)InTickResolution.AsSeconds(FFrameTime(InFrame));
	return InTickResolution.AsFrameTime((double)Seconds).RoundToFrame();
}

/** @return The parameter sections of InControlRig's track in the focused sequence, empty when it has no track. */
static TArray<UMovieSceneControlRigParameterSection*> GetRigSections(const TSharedPtr<ISequencer>& InSequencer, UControlRig* InControlRig)
{
	TArray<UMovieSceneControlRigParameterSection*> Sections;

	UMovieSceneSequence* FocusedSequence = InSequencer->GetFocusedMovieSceneSequence();
	UMovieSceneControlRigParameterTrack* Track = FocusedSequence
		? FControlRigSequencerHelpers::FindControlRigTrack(FocusedSequence, InControlRig)
		: nullptr;
	if (!Track)
	{
		return Sections;
	}

	for (UMovieSceneSection* SectionObject : Track->GetAllSections())
	{
		if (UMovieSceneControlRigParameterSection* ParameterSection = Cast<UMovieSceneControlRigParameterSection>(SectionObject))
		{
			Sections.Add(ParameterSection);
		}
	}
	return Sections;
}

/**
 * Builds the "nothing keyed" fallback target set: every selected control of every rig, at the current time. Feeding
 * this to the same mirror-on-keys path as a real key selection is what gives the tween its "add a key if needed"
 * behavior - the keying pass creates the key, in whichever section it belongs to.
 */
static FControlRigSelectedKeysResult GatherSelectedControlsAtCurrentTime(
	const TSharedPtr<ISequencer>& InSequencer, const TArray<UControlRig*>& InControlRigs
	)
{
	FControlRigSelectedKeysResult Result;

	const FFrameNumber CurrentFrame = InSequencer->GetLocalTime().Time.FrameNumber;
	for (UControlRig* ControlRig : InControlRigs)
	{
		if (!ControlRig)
		{
			continue;
		}

		const TArray<FName> SelectedControls = ControlRig->CurrentControlSelection();
		if (SelectedControls.IsEmpty())
		{
			continue;
		}

		TMap<FName, EControlRigContextChannelToKey>& ControlMask = Result.RigToFrameToControlMask.FindOrAdd(ControlRig).FindOrAdd(CurrentFrame);
		for (const FName& ControlName : SelectedControls)
		{
			ControlMask.Add(ControlName, EControlRigContextChannelToKey::AllTransform);
		}
	}
	return Result;
}

/**
 * Where both halves of a mirror pair are targeted at the same frame, the mirror reads both from the same pre-paste
 * snapshot and so swaps them - that swap is what makes the slider cross-fade the pair. Union the two channel masks so
 * the swap covers the same channels on both sides; a channel selected on only one half would otherwise travel one way
 * and have nothing coming back, which reads as a half-finished cross-fade rather than a swap.
 */
static void SymmetrizeMirrorPairMasks(UControlRig* InControlRig, TMap<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>& InOutFrames)
{
	TSet<FName> AllControls;
	for (const TPair<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>& FramePair : InOutFrames)
	{
		for (const TPair<FName, EControlRigContextChannelToKey>& ControlPair : FramePair.Value)
		{
			AllControls.Add(ControlPair.Key);
		}
	}

	FControlRigPoseController Controller;
	TMap<FName, FName> MirrorNames;
	Controller.BuildMirrorNameMap(InControlRig, AllControls.Array(), MirrorNames);

	for (TPair<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>& FramePair : InOutFrames)
	{
		TMap<FName, EControlRigContextChannelToKey>& ControlMasks = FramePair.Value;

		// Collect first, then apply: unioning in place would let the result depend on iteration order.
		TArray<TPair<FName, EControlRigContextChannelToKey>> Unions;
		for (const TPair<FName, EControlRigContextChannelToKey>& ControlPair : ControlMasks)
		{
			const FName Counterpart = MirrorNames.FindRef(ControlPair.Key);
			if (Counterpart == NAME_None || Counterpart == ControlPair.Key)
			{
				continue;
			}
			if (const EControlRigContextChannelToKey* CounterpartMask = ControlMasks.Find(Counterpart))
			{
				Unions.Emplace(ControlPair.Key, ControlPair.Value | *CounterpartMask);
			}
		}

		for (const TPair<FName, EControlRigContextChannelToKey>& Union : Unions)
		{
			ControlMasks.Add(Union.Key, Union.Value);
		}
	}
}

/**
 * Resolves InOutKeys into the float channels the mirror is going to key, and snapshots the state each of them is in
 * right now. Controls that resolve to no float channel at all are removed from InOutKeys: mirroring is only defined
 * for transform channels, and dropping them here stops the mirror from writing bool / integer channels this tween
 * could neither blend nor restore.
 */
static void ResolveTargets(
	const TSharedPtr<ISequencer>& InSequencer, FControlRigSelectedKeysResult& InOutKeys, TArray<FMirrorTarget>& OutTargets
	)
{
	const FFrameRate TickResolution = InSequencer->GetFocusedTickResolution();

	using FFrameToControlMask = TMap<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>;
	for (TMap<UControlRig*, FFrameToControlMask>::TIterator RigIt(InOutKeys.RigToFrameToControlMask); RigIt; ++RigIt)
	{
		UControlRig* ControlRig = RigIt.Key();
		URigHierarchy* Hierarchy = ControlRig ? ControlRig->GetHierarchy() : nullptr;
		if (!Hierarchy)
		{
			RigIt.RemoveCurrent();
			continue;
		}

		const TArray<UMovieSceneControlRigParameterSection*> Sections = GetRigSections(InSequencer, ControlRig);
		if (Sections.IsEmpty())
		{
			RigIt.RemoveCurrent();
			continue;
		}

		SymmetrizeMirrorPairMasks(ControlRig, RigIt.Value());

		for (FFrameToControlMask::TIterator FrameIt(RigIt.Value()); FrameIt; ++FrameIt)
		{
			const FFrameNumber KeyFrame = ResolveKeyFrame(TickResolution, FrameIt.Key());

			for (TMap<FName, EControlRigContextChannelToKey>::TIterator ControlIt(FrameIt.Value()); ControlIt; ++ControlIt)
			{
				const FRigControlElement* ControlElement = ControlRig->FindControl(ControlIt.Key());
				if (!ControlElement)
				{
					ControlIt.RemoveCurrent();
					continue;
				}
				const ERigControlType ControlType = Hierarchy->GetControlType(ControlElement);
				const EControlRigContextChannelToKey Mask = ControlIt.Value();

				bool bAnyChannel = false;
				for (UMovieSceneControlRigParameterSection* Section : Sections)
				{
					const TArrayView<FMovieSceneFloatChannel*> FloatChannels =
						FControlRigSequencerHelpers::GetFloatChannels(ControlRig, ControlIt.Key(), Section);
					for (int32 ChannelIndex = 0; ChannelIndex < FloatChannels.Num(); ++ChannelIndex)
					{
						FMovieSceneFloatChannel* Channel = FloatChannels[ChannelIndex];
						const EControlRigContextChannelToKey ChannelBit = FControlRigSelectedKeys::ChannelBitForFloatIndex(ControlType, ChannelIndex);
						if (!Channel || !EnumHasAnyFlags(Mask, ChannelBit))
						{
							continue;
						}
						bAnyChannel = true;

						FMirrorTarget& Target = OutTargets.AddDefaulted_GetRef();
						Target.WeakSection = Section;
						Target.Channel = Channel;
						Target.KeyFrame = KeyFrame;
						Target.bIsRotation = EnumHasAnyFlags(ChannelBit, EControlRigContextChannelToKey::Rotation);

						TMovieSceneChannelData<FMovieSceneFloatValue> ChannelData = Channel->GetData();
						const int32 ExistingIndex = ChannelData.FindKey(KeyFrame);
						if (ExistingIndex != INDEX_NONE)
						{
							Target.bHadKey = true;
							Target.PreExistingKey = ChannelData.GetValues()[ExistingIndex];
							Target.ValueBeforeMirror = Target.PreExistingKey.Value;
						}
						else if (!Channel->Evaluate(FFrameTime(KeyFrame), Target.ValueBeforeMirror))
						{
							Target.ValueBeforeMirror = Channel->GetDefault().Get(0.f);
						}
					}
				}

				if (!bAnyChannel)
				{
					ControlIt.RemoveCurrent();
				}
			}

			// An entry whose controls all dropped out must go too: the mirror treats a frame with an empty channel
			// mask as "no mask supplied" and falls back to mirroring every selected control with a full mask.
			if (FrameIt.Value().IsEmpty())
			{
				FrameIt.RemoveCurrent();
			}
		}

		if (RigIt.Value().IsEmpty())
		{
			RigIt.RemoveCurrent();
		}
	}
}

/** @return InBase blended InWeight of the way toward InMirrored, in both value and tangents. */
static FMovieSceneFloatValue BlendKey(const FMovieSceneFloatValue& InBase, const FMovieSceneFloatValue& InMirrored, float InWeight)
{
	// At exactly zero the key has to come back bit-identical to how the drag found it, so a round trip is a no-op.
	if (InWeight == 0.f)
	{
		return InBase;
	}

	// The mirrored key's interpolation and tangent modes win as soon as the blend is non-zero: mirroring may have
	// copied a user / broken tangent onto what used to be an auto key, and only in those modes do the interpolated
	// tangents below survive AutoSetTangents.
	FMovieSceneFloatValue Result = InMirrored;
	Result.Value = FMath::Lerp(InBase.Value, InMirrored.Value, InWeight);
	Result.Tangent.ArriveTangent = FMath::Lerp(InBase.Tangent.ArriveTangent, InMirrored.Tangent.ArriveTangent, InWeight);
	Result.Tangent.LeaveTangent = FMath::Lerp(InBase.Tangent.LeaveTangent, InMirrored.Tangent.LeaveTangent, InWeight);
	Result.Tangent.ArriveTangentWeight = FMath::Lerp(InBase.Tangent.ArriveTangentWeight, InMirrored.Tangent.ArriveTangentWeight, InWeight);
	Result.Tangent.LeaveTangentWeight = FMath::Lerp(InBase.Tangent.LeaveTangentWeight, InMirrored.Tangent.LeaveTangentWeight, InWeight);
	return Result;
}

} // namespace MirrorTweenDetail

void FControlRigMirrorTweenModel::StartBlendOperation()
{
	using namespace MirrorTweenDetail;
	ResetBlendState();

	FControlRigEditMode* EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
	if (!EditMode)
	{
		return;
	}
	const TSharedPtr<ISequencer> Sequencer = EditMode->GetWeakSequencer().Pin();
	if (!Sequencer)
	{
		return;
	}

	const TArray<UControlRig*> ControlRigs = EditMode->GetControlRigsArray(/*bIsVisible*/false);
	if (ControlRigs.IsEmpty())
	{
		return;
	}

	// Selected keys win (Curve Editor first, Sequencer second); with nothing keyed we blend the selected controls at
	// the current time instead.
	FControlRigSelectedKeysResult Keys = FControlRigSelectedKeys::Gather(Sequencer, ControlRigs);
	if (!Keys.HasAnyKeys())
	{
		Keys = GatherSelectedControlsAtCurrentTime(Sequencer, ControlRigs);
	}

	TArray<FMirrorTarget> Targets;
	ResolveTargets(Sequencer, Keys, Targets);
	if (Targets.IsEmpty())
	{
		return;
	}

	// Record the pre-drag state of the sections before anything writes to them. TTransactionalTweenModelProxy only
	// diffs curves the Curve Editor is drawing, so without this the "no keys selected" case - where the Curve Editor
	// may not show these channels at all - would not be undoable.
	for (const FMirrorTarget& Target : Targets)
	{
		if (UMovieSceneControlRigParameterSection* Section = Target.WeakSection.Get())
		{
			AffectedSections.AddUnique(Target.WeakSection);
			Section->Modify();
		}
	}

	// Mirror once, through the shipped path, so that full slider is exactly what pressing Mirror Selected Controls
	// gives. bAtCurrentTime is forced off: it writes the mirrored keys at different times, which would leave nothing
	// at the source times to blend.
	const UControlRigEditModeSettings* Settings = GetDefault<UControlRigEditModeSettings>();
	FControlRigPoseController::MirrorControlsOnKeys(
		ControlRigs, Sequencer, Keys, /*bMirrorUnselected*/false, /*bAtCurrentTime*/false,
		Settings->bMirrorControlsCopyTangents, Settings->bMirrorControlsFlipTangents
		);

	// Capture what the mirror wrote, then put the original state back so the slider starts from an untouched curve.
	BlendedKeys.Reserve(Targets.Num());
	for (const FMirrorTarget& Target : Targets)
	{
		if (!Target.WeakSection.IsValid())
		{
			continue;
		}

		TMovieSceneChannelData<FMovieSceneFloatValue> ChannelData = Target.Channel->GetData();
		const int32 KeyIndex = ChannelData.FindKey(Target.KeyFrame);
		if (KeyIndex == INDEX_NONE)
		{
			// The mirror declined to key this channel (e.g. the control type is not spatially mirrored). Nothing to blend.
			continue;
		}

		FBlendedKey& BlendedKey = BlendedKeys.AddDefaulted_GetRef();
		BlendedKey.Channel = Target.Channel;
		BlendedKey.Handle = ChannelData.GetHandle(KeyIndex);
		BlendedKey.Mirrored = ChannelData.GetValues()[KeyIndex];

		// Where the mirror had to create the key, blend out of the value the curve already had at that time; the key's
		// own tangents are the closest stand-in for the shape that was there before.
		BlendedKey.Base = Target.bHadKey ? Target.PreExistingKey : BlendedKey.Mirrored;
		BlendedKey.Base.Value = Target.ValueBeforeMirror;

		// Euler rotations regularly mirror to roughly the opposite angle. Rewriting the target to the equivalent angle
		// nearest the source keeps the blend on the short arc; it is the same orientation, so full slider is unchanged.
		if (Target.bIsRotation)
		{
			BlendedKey.Mirrored.Value = BlendedKey.Base.Value + FMath::UnwindDegrees(BlendedKey.Mirrored.Value - BlendedKey.Base.Value);
		}

		ChannelData.GetValues()[KeyIndex] = BlendedKey.Base;
		AffectedChannels.AddUnique(Target.Channel);
	}

	if (BlendedKeys.IsEmpty())
	{
		ResetBlendState();
		return;
	}

	for (FMovieSceneFloatChannel* Channel : AffectedChannels)
	{
		Channel->AutoSetTangents();
	}

	// MirrorControlsOnKeys leaves the rig showing the mirrored pose; the restore above happened after that, so refresh
	// once here rather than letting the viewport sit on a pose the curves no longer describe.
	Sequencer->ForceEvaluate();
}

void FControlRigMirrorTweenModel::StopBlendOperation()
{
	ResetBlendState();
}

void FControlRigMirrorTweenModel::BlendValues(float InNormalizedValue)
{
	if (BlendedKeys.IsEmpty())
	{
		return;
	}

	// The cached channels live inside the sections, so a section going away mid-drag would leave them dangling.
	for (const TWeakObjectPtr<UMovieSceneControlRigParameterSection>& WeakSection : AffectedSections)
	{
		if (!WeakSection.IsValid())
		{
			ResetBlendState();
			return;
		}
	}

	const float Weight = ScaleBlendValue(InNormalizedValue);
	for (const FBlendedKey& BlendedKey : BlendedKeys)
	{
		TMovieSceneChannelData<FMovieSceneFloatValue> ChannelData = BlendedKey.Channel->GetData();
		const int32 KeyIndex = ChannelData.GetIndex(BlendedKey.Handle);
		if (KeyIndex != INDEX_NONE)
		{
			ChannelData.GetValues()[KeyIndex] = MirrorTweenDetail::BlendKey(BlendedKey.Base, BlendedKey.Mirrored, Weight);
		}
	}

	// Auto and smart-auto keys derive their tangents from the values we just moved; keys the mirror left on user or
	// broken tangents keep the blended tangents above.
	for (FMovieSceneFloatChannel* Channel : AffectedChannels)
	{
		Channel->AutoSetTangents();
	}

	// Bump the section signatures so Sequencer re-evaluates and the viewport follows the slider. Modify() was already
	// called once in StartBlendOperation, so this deliberately does not add another undo record per slider update.
	for (const TWeakObjectPtr<UMovieSceneControlRigParameterSection>& WeakSection : AffectedSections)
	{
		if (UMovieSceneControlRigParameterSection* Section = WeakSection.Get())
		{
			Section->MarkAsChanged();
		}
	}
}

bool FControlRigMirrorTweenModel::HasBlendTarget() const
{
	return !BlendedKeys.IsEmpty();
}

void FControlRigMirrorTweenModel::ResetBlendState()
{
	AffectedSections.Reset();
	AffectedChannels.Reset();
	BlendedKeys.Reset();
}

} // namespace UE::ControlRigEditor
