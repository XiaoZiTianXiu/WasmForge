// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimePosing/Viewport/TimePosingViewportInteractor.h"

#include "Channels/MovieSceneChannelData.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "ControlRig.h"
#include "ISequencer.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "MovieSceneSignedObject.h"
#include "MovieSceneTrack.h"
#include "Rigs/RigHierarchy.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "TimePosing/Sequencer/TimePosingSequencerExtension.h"
#include "TimePosing/TimePosingAlgorithm.h"
#include "TimePosing/TimePosingData.h"
#include "TimePosing/TimePosingSettings.h"
#include "TimePosing/TimePosingTool.h"
#include "Tracks/MovieScene3DTransformTrack.h"

namespace UE::AIE::TimePosing::Private
{
	/** @return number of float channels the supplied control type uses, or 0 for non-float controls. */
	static int32 GetFloatChannelCount(ERigControlType InType)
	{
		switch (InType)
		{
		case ERigControlType::Float:
		case ERigControlType::ScaleFloat:
			return 1;
		case ERigControlType::Vector2D:
			return 2;
		case ERigControlType::Position:
		case ERigControlType::Rotator:
		case ERigControlType::Scale:
			return 3;
		case ERigControlType::TransformNoScale:
			return 6;
		case ERigControlType::Transform:
		case ERigControlType::EulerTransform:
			return 9;
		default:
			return 0;
		}
	}

	/**
	 * Read the current channel values directly from the live control transform on the rig. This is
	 * what the channels would store if we keyed right now when the section is the sole absolute section -
	 * used by OnControlModified to detect which channels moved.
	 *
	 * Returns false (and leaves OutValues untouched) for unsupported control types.
	 */
	static bool ReadControlValuesAsChannelValues(UControlRig* InRig, FRigControlElement* InControl, TArray<float>& OutValues)
	{
		if (!InRig || !InControl)
		{
			return false;
		}

		const ERigControlType ControlType = InRig->GetHierarchy()->GetControlType(InControl);
		OutValues.Reset();

		switch (ControlType)
		{
		case ERigControlType::Float:
		case ERigControlType::ScaleFloat:
		{
			OutValues.Add(InRig->GetControlValue(InControl, ERigControlValueType::Current).Get<float>());
			return true;
		}
		case ERigControlType::Vector2D:
		{
			const FVector3f Value = InRig->GetControlValue(InControl, ERigControlValueType::Current).Get<FVector3f>();
			OutValues.Add(Value.X);
			OutValues.Add(Value.Y);
			return true;
		}
		case ERigControlType::Position:
		case ERigControlType::Scale:
		{
			const FVector3f Value = InRig->GetControlValue(InControl, ERigControlValueType::Current).Get<FVector3f>();
			OutValues.Add(Value.X);
			OutValues.Add(Value.Y);
			OutValues.Add(Value.Z);
			return true;
		}
		case ERigControlType::Rotator:
		{
			const FVector EulerAngle = InRig->GetHierarchy()->GetControlSpecifiedEulerAngle(InControl);
			OutValues.Add(static_cast<float>(EulerAngle.X));
			OutValues.Add(static_cast<float>(EulerAngle.Y));
			OutValues.Add(static_cast<float>(EulerAngle.Z));
			return true;
		}
		case ERigControlType::Transform:
		case ERigControlType::EulerTransform:
		case ERigControlType::TransformNoScale:
		{
			FTransform Transform = FTransform::Identity;
			if (ControlType == ERigControlType::TransformNoScale)
			{
				Transform = InRig->GetControlValue(InControl, ERigControlValueType::Current)
					.Get<FRigControlValue::FTransformNoScale_Float>().ToTransform();
			}
			else if (ControlType == ERigControlType::EulerTransform)
			{
				const FEulerTransform Euler = InRig->GetControlValue(InControl, ERigControlValueType::Current)
					.Get<FRigControlValue::FEulerTransform_Float>().ToTransform();
				Transform = Euler.ToFTransform();
			}
			else
			{
				Transform = InRig->GetControlValue(InControl, ERigControlValueType::Current)
					.Get<FRigControlValue::FTransform_Float>().ToTransform();
			}

			const FVector Translation = Transform.GetTranslation();
			OutValues.Add(static_cast<float>(Translation.X));
			OutValues.Add(static_cast<float>(Translation.Y));
			OutValues.Add(static_cast<float>(Translation.Z));

			const FVector Rotation = InRig->GetHierarchy()->GetControlSpecifiedEulerAngle(InControl);
			OutValues.Add(static_cast<float>(Rotation.X));
			OutValues.Add(static_cast<float>(Rotation.Y));
			OutValues.Add(static_cast<float>(Rotation.Z));

			if (ControlType != ERigControlType::TransformNoScale)
			{
				const FVector Scale = Transform.GetScale3D();
				OutValues.Add(static_cast<float>(Scale.X));
				OutValues.Add(static_cast<float>(Scale.Y));
				OutValues.Add(static_cast<float>(Scale.Z));
			}
			return true;
		}
		default:
			return false;
		}
	}

	/** @return true if InSection is absolute and no other active section on its track overlaps InFrame. */
	static bool IsSoleAbsoluteSection(const UMovieSceneSection* InSection, FFrameNumber InFrame)
	{
		if (!InSection || !(InSection->GetBlendType() == EMovieSceneBlendType::Absolute))
		{
			return false;
		}
		const UMovieSceneTrack* Track = InSection->GetTypedOuter<UMovieSceneTrack>();
		if (!Track)
		{
			return false;
		}
		for (const UMovieSceneSection* Other : Track->GetAllSections())
		{
			if (Other && Other != InSection && Other->IsActive() && Other->GetRange().Contains(InFrame))
			{
				return false;
			}
		}
		return true;
	}

	static UMovieScene* GetFocusedMovieScene(const TSharedRef<ISequencer>& InSequencer)
	{
		UMovieSceneSequence* Sequence = InSequencer->GetFocusedMovieSceneSequence();
		return Sequence ? Sequence->GetMovieScene() : nullptr;
	}

	/**
	 * Restore the key at InFrame (if the channel has one) to InOriginalValue, the pre-edit value
	 * sampled from the baseline.
	 *
	 * ApplyTimePosingDelta adds its weighted delta on top of whatever each key currently holds. By the
	 * time Time Posing runs, the normal keying has usually already written the edit result into the
	 * playhead key, so that key carries the full observed change and the add would double it. Rewinding
	 * the key to its pre-edit value first makes the delta land on the original baseline; when the key
	 * was never touched this is a harmless no-op.
	 *
	 * Tangents are re-solved after the rewind: with bSetKeyOnBoundaries on, EnsureBoundaryKeys samples
	 * this channel via Evaluate before ApplyTimePosingDelta runs its own AutoSetTangents, so an auto
	 * tangent left over from the (larger) edit value would otherwise skew those samples.
	 */
	template<typename ChannelType>
	static void RestoreKeyToOriginalValue(ChannelType* InChannel, FFrameNumber InFrame, typename ChannelType::CurveValueType InOriginalValue)
	{
		if (!InChannel)
		{
			return;
		}

		using ChannelValueType = typename ChannelType::ChannelValueType;
		TMovieSceneChannelData<ChannelValueType> ChannelData = InChannel->GetData();
		const int32 KeyIndex = ChannelData.FindKey(InFrame);
		if (KeyIndex == INDEX_NONE)
		{
			return;
		}

		ChannelData.GetValues()[KeyIndex].Value = InOriginalValue;
		InChannel->AutoSetTangents();
	}
}

// ---------------------------------------------------------------------------
// FTimePosingViewportInteractor
// ---------------------------------------------------------------------------

namespace UE::AIE::TimePosing
{

	FTimePosingViewportInteractor::~FTimePosingViewportInteractor()
	{
		Stop();
	}

	void FTimePosingViewportInteractor::Start(FTimePosingSequencerExtension* InOwningExtension)
	{
		if (bBound)
		{
			return;
		}
		if (!InOwningExtension)
		{
			return;
		}

		OwningExtension = InOwningExtension;

		if (const TSharedPtr<ISequencer> Sequencer = OwningExtension->GetSequencer())
		{
			// Watch for the pose key being committed (deferred apply) and drop pending poses when the
			// playhead moves. Both are cheap no-ops until a pose is actually pending.
			DataChangedHandle = Sequencer->OnMovieSceneDataChanged().AddRaw(this, &FTimePosingViewportInteractor::OnMovieSceneDataChanged);
			TimeChangedHandle = Sequencer->OnGlobalTimeChanged().AddRaw(this, &FTimePosingViewportInteractor::OnSequencerTimeChanged);
		}

		// React to any user value change, whatever tool made it: Control Rig edits via ControlModified
		// (gizmo, AnimDetails, pose-paste, pivot tool, manual key), and transform edits via a section-
		// signature diff in OnMovieSceneDataChanged. Bind the focused movie scene's Control Rigs and seed
		// the pre-edit baselines both handlers diff against.
		RebindControlRigs();
		RefreshBaselines();

		bBound = true;
	}

	void FTimePosingViewportInteractor::Stop()
	{
		OffFrameEditDepth = 0;
		++OffFrameEditGeneration;
		OffFrameControlSnapshots.Reset();
		OffFrameActorSnapshots.Reset();

		if (!bBound)
		{
			OwningExtension = nullptr;
			PendingControlPoses.Reset();
			SectionBaselines.Reset();
			TransformSectionBaselines.Reset();
			BoundControlRigs.Reset();
			return;
		}

		if (OwningExtension)
		{
			if (const TSharedPtr<ISequencer> Sequencer = OwningExtension->GetSequencer())
			{
				if (DataChangedHandle.IsValid())
				{
					Sequencer->OnMovieSceneDataChanged().Remove(DataChangedHandle);
				}
				if (TimeChangedHandle.IsValid())
				{
					Sequencer->OnGlobalTimeChanged().Remove(TimeChangedHandle);
				}
			}
		}

		// Unbind ControlModified from every tracked rig and drop the pre-edit baselines.
		UnbindControlRigs();
		SectionBaselines.Reset();
		TransformSectionBaselines.Reset();

		DataChangedHandle.Reset();
		TimeChangedHandle.Reset();

		PendingControlPoses.Reset();
		OwningExtension = nullptr;
		bBound = false;
	}

	UMovieSceneControlRigParameterSection* FTimePosingViewportInteractor::FindSectionToKey(const TSharedRef<ISequencer>& InSequencer, UControlRig* InRig, const FName& InControlName) const
	{
		const UMovieScene* MovieScene = Private::GetFocusedMovieScene(InSequencer);
		if (!MovieScene || !InRig)
		{
			return nullptr;
		}
		const TArray<FMovieSceneBinding>& Bindings = MovieScene->GetBindings();
		for (const FMovieSceneBinding& Binding : Bindings)
		{
			TArray<UMovieSceneTrack*> FoundTracks = MovieScene->FindTracks(UMovieSceneControlRigParameterTrack::StaticClass(), Binding.GetObjectGuid(), NAME_None);
			for (UMovieSceneTrack* Track : FoundTracks)
			{
				UMovieSceneControlRigParameterTrack* CRTrack = Cast<UMovieSceneControlRigParameterTrack>(Track);
				if (CRTrack && CRTrack->GetControlRig() == InRig)
				{
					return Cast<UMovieSceneControlRigParameterSection>(CRTrack->GetSectionToKey(InControlName));
				}
			}
		}
		return nullptr;
	}

	bool FTimePosingViewportInteractor::ComputeCommittedControlDeltas(FControlSnapshot& InOutSnapshot, const UTimePosingData& InData) const
	{
		UMovieSceneControlRigParameterSection* Section = InOutSnapshot.WeakSection.Get();
		if (!Section)
		{
			return false;
		}

		// Diff the committed section-space key against the pre-edit section value.
		const TArrayView<FMovieSceneFloatChannel* const> FloatChannels =
			Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		InOutSnapshot.FullDeltas.Init(0.0, InOutSnapshot.ChannelCount);

		// Looser tolerance only when no live moved-mask filters float noise (layered sections).
		const double Tolerance = InOutSnapshot.MovedChannels.IsEmpty() ? static_cast<double>(UE_KINDA_SMALL_NUMBER) : static_cast<double>(UE_SMALL_NUMBER);

		bool bAnyDelta = false;
		for (int32 LocalIdx = 0; LocalIdx < InOutSnapshot.ChannelCount; ++LocalIdx)
		{
			const int32 ChannelIndex = InOutSnapshot.FirstChannelIndex + LocalIdx;
			FMovieSceneFloatChannel* const Channel = FloatChannels.IsValidIndex(ChannelIndex) ? FloatChannels[ChannelIndex] : nullptr;
			if (!Channel || !InOutSnapshot.PreDragValues.IsValidIndex(LocalIdx))
			{
				continue;
			}
			if (InOutSnapshot.MovedChannels.IsValidIndex(LocalIdx) && !InOutSnapshot.MovedChannels[LocalIdx])
			{
				continue;
			}
			TMovieSceneChannelData<FMovieSceneFloatValue> ChannelData = Channel->GetData();
			const int32 KeyIndex = ChannelData.FindKey(InOutSnapshot.FrameAtStart);
			if (KeyIndex == INDEX_NONE)
			{
				continue;
			}
			const double ObservedDelta = static_cast<double>(ChannelData.GetValues()[KeyIndex].Value) - static_cast<double>(InOutSnapshot.PreDragValues[LocalIdx]);
			if (FMath::IsNearlyZero(ObservedDelta, Tolerance))
			{
				continue;
			}
			const TOptional<double> FullDelta = InData.ComputeFullDelta(InOutSnapshot.FrameAtStart, ObservedDelta);
			if (FullDelta.IsSet())
			{
				InOutSnapshot.FullDeltas[LocalIdx] = *FullDelta;
				bAnyDelta = true;
			}
		}
		return bAnyDelta;
	}

	void FTimePosingViewportInteractor::ApplyControlPose(FControlSnapshot& InSnapshot)
	{
		UMovieSceneControlRigParameterSection* Section = InSnapshot.WeakSection.Get();
		if (!Section || !OwningExtension || !OwningExtension->IsActive())
		{
			return;
		}

		const UTimePosingData* Data = OwningExtension->GetTool()->GetData();
		if (!Data)
		{
			return;
		}

		const UTimePosingSettings* Settings = GetDefault<UTimePosingSettings>();
		const bool bSetKeyOnBoundaries = Settings && Settings->bSetKeyOnBoundaries;
		const TSharedPtr<ISequencer> Sequencer = OwningExtension->GetSequencer();
		const EMovieSceneKeyInterpolation DefaultInterp = Sequencer.IsValid()
			? Sequencer->GetKeyInterpolation() : EMovieSceneKeyInterpolation::SmartAuto;

		const TArrayView<FMovieSceneFloatChannel* const> FloatChannels =
			Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();

		TGuardValue<bool> ApplyGuard(bApplyingPending, true);
		Section->Modify();

		for (int32 LocalIdx = 0; LocalIdx < InSnapshot.ChannelCount; ++LocalIdx)
		{
			if (!InSnapshot.FullDeltas.IsValidIndex(LocalIdx) || InSnapshot.FullDeltas[LocalIdx] == 0.0)
			{
				continue;
			}

			const int32 ChannelIndex = InSnapshot.FirstChannelIndex + LocalIdx;
			FMovieSceneFloatChannel* const Channel = FloatChannels.IsValidIndex(ChannelIndex)
				? FloatChannels[ChannelIndex] : nullptr;
			if (!Channel)
			{
				continue;
			}

			// The committed key at FrameAtStart holds the post-drag value; rewind it to the pre-drag
			// baseline so ApplyTimePosingDelta adds the weighted delta back to the original instead of
			// doubling it.
			Private::RestoreKeyToOriginalValue(Channel, InSnapshot.FrameAtStart, InSnapshot.PreDragValues[LocalIdx]);

			FMovieSceneFloatChannel* SingleChannel[1] = { Channel };
			ApplyTimePosingDelta<FMovieSceneFloatChannel>(
				TArrayView<FMovieSceneFloatChannel*>(SingleChannel, 1),
				/*InStartChannelIndex=*/ 0,
				/*InEndChannelIndex=*/ 0,
				InSnapshot.FullDeltas[LocalIdx],
				*Data,
				/*bInSetKeyOnBoundaries=*/ bSetKeyOnBoundaries,
				/*InDefaultInterpolation=*/ DefaultInterp);
		}

		// Re-snapshot the section from its just-applied state so a repeat edit at this frame diffs
		// incrementally (ApplyTimePosingDelta is not idempotent) - see RebaselineControlSection.
		RebaselineControlSection(Section);
	}

	void FTimePosingViewportInteractor::RebaselineControlSection(UMovieSceneControlRigParameterSection* InSection)
	{
		if (!InSection)
		{
			return;
		}

		FSectionBaseline* Baseline = SectionBaselines.Find(InSection);
		if (!Baseline)
		{
			// No baseline for this section (never tracked); nothing to re-snapshot.
			return;
		}

		const TArrayView<FMovieSceneFloatChannel* const> FloatChannels =
			InSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();

		// Read the signature AFTER the apply so our own channel writes are not mistaken for a fresh user
		// edit by the deferred commit detection in OnMovieSceneDataChanged.
		Baseline->SectionSignature = InSection->GetSignature();
		Baseline->ChannelValues.SetNumZeroed(FloatChannels.Num());
		for (int32 ChannelIdx = 0; ChannelIdx < FloatChannels.Num(); ++ChannelIdx)
		{
			if (FloatChannels[ChannelIdx])
			{
				FloatChannels[ChannelIdx]->Evaluate(FFrameTime(Baseline->Frame), Baseline->ChannelValues[ChannelIdx]);
			}
		}
	}

	void FTimePosingViewportInteractor::ApplyActorPose(FActorSnapshot& InSnapshot)
	{
		UMovieScene3DTransformSection* Section = InSnapshot.WeakSection.Get();
		if (!Section || !OwningExtension || !OwningExtension->IsActive())
		{
			return;
		}

		const UTimePosingData* Data = OwningExtension->GetTool()->GetData();
		if (!Data)
		{
			return;
		}

		const UTimePosingSettings* Settings = GetDefault<UTimePosingSettings>();
		const bool bSetKeyOnBoundaries = Settings && Settings->bSetKeyOnBoundaries;
		const TSharedPtr<ISequencer> Sequencer = OwningExtension->GetSequencer();
		const EMovieSceneKeyInterpolation DefaultInterp = Sequencer.IsValid()
			? Sequencer->GetKeyInterpolation() : EMovieSceneKeyInterpolation::SmartAuto;

		const TArrayView<FMovieSceneDoubleChannel* const> DoubleChannels =
			Section->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
		if (DoubleChannels.Num() < 9)
		{
			return;
		}

		TGuardValue<bool> ApplyGuard(bApplyingPending, true);
		Section->Modify();

		for (int32 ChannelIdx = 0; ChannelIdx < 9; ++ChannelIdx)
		{
			if (InSnapshot.FullDeltas[ChannelIdx] == 0.0)
			{
				continue;
			}

			FMovieSceneDoubleChannel* Channel = DoubleChannels[ChannelIdx];
			if (!Channel)
			{
				continue;
			}

			Private::RestoreKeyToOriginalValue(Channel, InSnapshot.FrameAtStart, InSnapshot.PreDragValues[ChannelIdx]);

			FMovieSceneDoubleChannel* SingleChannel[1] = { Channel };
			ApplyTimePosingDelta<FMovieSceneDoubleChannel>(
				TArrayView<FMovieSceneDoubleChannel*>(SingleChannel, 1),
				/*InStartChannelIndex=*/ 0,
				/*InEndChannelIndex=*/ 0,
				InSnapshot.FullDeltas[ChannelIdx],
				*Data,
				/*bInSetKeyOnBoundaries=*/ bSetKeyOnBoundaries,
				/*InDefaultInterpolation=*/ DefaultInterp);
		}
	}

	void FTimePosingViewportInteractor::OnMovieSceneDataChanged(EMovieSceneDataChangeType InChangeType)
	{
		if (bApplyingPending)
		{
			return;
		}

		// A track/rig may have been added or removed - keep the ControlModified bindings in sync.
		RebindControlRigs();

		// Off-frame edit in progress: EndOffFrameEdit spreads it.
		if (OffFrameEditDepth > 0)
		{
			return;
		}

		// Transforms have no ControlModified-equivalent live callback, so this is where a committed
		// transform key is caught, whatever tool wrote it (gizmo, pivot, motion trail, details panel).
		// Placed before the pending-pose early-return because a pose is only ever pending on the CR path.
		DetectTransformEdits();

		if (PendingControlPoses.IsEmpty())
		{
			return;
		}

		// Control poses.
		{
			const UTimePosingData* Data = OwningExtension ? OwningExtension->GetTool()->GetData() : nullptr;
			TArray<FRigControlKey> ToRemove;
			for (TPair<FRigControlKey, FControlSnapshot>& Pair : PendingControlPoses)
			{
				UMovieSceneControlRigParameterSection* Section = Pair.Value.WeakSection.Get();
				if (!Section)
				{
					ToRemove.Add(Pair.Key);
					continue;
				}
				if (Section->GetSignature() == Pair.Value.SectionSignature)
				{
					// Section untouched since the drag; keep waiting for the key commit.
					continue;
				}

				// The section changed. Apply only if a channel now carries a moved key at the pose frame;
				// any other change discards the pending pose.
				if (Data && ComputeCommittedControlDeltas(Pair.Value, *Data))
				{
					ApplyControlPose(Pair.Value);
				}
				ToRemove.Add(Pair.Key);
			}
			for (const FRigControlKey& RemoveKey : ToRemove)
			{
				PendingControlPoses.Remove(RemoveKey);
			}
		}
	}

	void FTimePosingViewportInteractor::OnSequencerTimeChanged()
	{
		// The playhead moved - any pending pose was scoped to the old frame, so drop it.
		InvalidatePending();

		// The pose frame follows the playhead, so re-snapshot the pre-edit baseline at the new frame.
		RefreshBaselines();
	}

	void FTimePosingViewportInteractor::InvalidatePending()
	{
		PendingControlPoses.Reset();
	}

	void FTimePosingViewportInteractor::RebindControlRigs()
	{
		if (!OwningExtension)
		{
			return;
		}

		// Gather the Control Rigs currently present in the focused movie scene's CR parameter tracks.
		TSet<UControlRig*> CurrentRigs;
		if (const TSharedPtr<ISequencer> Sequencer = OwningExtension->GetSequencer())
		{
			if (const UMovieScene* MovieScene = Private::GetFocusedMovieScene(Sequencer.ToSharedRef()))
			{
				for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
				{
					TArray<UMovieSceneTrack*> Tracks = MovieScene->FindTracks(UMovieSceneControlRigParameterTrack::StaticClass(), Binding.GetObjectGuid(), NAME_None);
					for (UMovieSceneTrack* Track : Tracks)
					{
						if (UMovieSceneControlRigParameterTrack* CRTrack = Cast<UMovieSceneControlRigParameterTrack>(Track))
						{
							if (UControlRig* Rig = CRTrack->GetControlRig())
							{
								CurrentRigs.Add(Rig);
							}
						}
					}
				}
			}
		}

		// Unbind rigs that have gone away since the last rebind.
		TSet<UControlRig*> PreviousRigs;
		for (const TWeakObjectPtr<UControlRig>& WeakRig : BoundControlRigs)
		{
			if (UControlRig* Rig = WeakRig.Get())
			{
				PreviousRigs.Add(Rig);
				if (!CurrentRigs.Contains(Rig))
				{
					Rig->ControlModified().RemoveAll(this);
				}
			}
		}

		// Bind rigs we aren't already bound to, then store the new set.
		BoundControlRigs.Reset();
		for (UControlRig* Rig : CurrentRigs)
		{
			if (!PreviousRigs.Contains(Rig))
			{
				Rig->ControlModified().AddRaw(this, &FTimePosingViewportInteractor::OnControlModified);
			}
			BoundControlRigs.Add(Rig);
		}
	}

	void FTimePosingViewportInteractor::UnbindControlRigs()
	{
		for (const TWeakObjectPtr<UControlRig>& WeakRig : BoundControlRigs)
		{
			if (UControlRig* Rig = WeakRig.Get())
			{
				Rig->ControlModified().RemoveAll(this);
			}
		}
		BoundControlRigs.Reset();
	}

	void FTimePosingViewportInteractor::RefreshBaselines()
	{
		SectionBaselines.Reset();
		TransformSectionBaselines.Reset();

		if (!OwningExtension || !OwningExtension->IsActive())
		{
			return;
		}
		const TSharedPtr<ISequencer> Sequencer = OwningExtension->GetSequencer();
		if (!Sequencer.IsValid())
		{
			return;
		}
		const UMovieScene* MovieScene = Private::GetFocusedMovieScene(Sequencer.ToSharedRef());
		if (!MovieScene)
		{
			return;
		}

		const FFrameNumber PlayheadFrame = Sequencer->GetLocalTime().Time.GetFrame();

		// Evaluate every tracked CR section's float channels and every transform section's 9 double channels
		// at the playhead, with the pre-edit section signatures. Transform channel order matches
		// UMovieScene3DTransformSection: 0..2 Location, 3..5 Rotation, 6..8 Scale.
		ForEachTrackedSection(
			[this, PlayheadFrame](UMovieSceneControlRigParameterSection* CRSection)
			{
				const TArrayView<FMovieSceneFloatChannel* const> FloatChannels =
					CRSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();

				FSectionBaseline Baseline;
				Baseline.Frame = PlayheadFrame;
				Baseline.SectionSignature = CRSection->GetSignature();
				Baseline.ChannelValues.SetNumZeroed(FloatChannels.Num());
				for (int32 ChannelIdx = 0; ChannelIdx < FloatChannels.Num(); ++ChannelIdx)
				{
					if (FloatChannels[ChannelIdx])
					{
						FloatChannels[ChannelIdx]->Evaluate(FFrameTime(PlayheadFrame), Baseline.ChannelValues[ChannelIdx]);
					}
				}
				SectionBaselines.Add(CRSection, MoveTemp(Baseline));
			},
			[this, PlayheadFrame](UMovieScene3DTransformSection* TransformSection)
			{
				const TArrayView<FMovieSceneDoubleChannel* const> DoubleChannels =
					TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
				if (DoubleChannels.Num() < 9)
				{
					return;
				}

				FTransformBaseline Baseline;
				Baseline.Frame = PlayheadFrame;
				Baseline.SectionSignature = TransformSection->GetSignature();
				for (int32 ChannelIdx = 0; ChannelIdx < 9; ++ChannelIdx)
				{
					if (DoubleChannels[ChannelIdx])
					{
						DoubleChannels[ChannelIdx]->Evaluate(FFrameTime(PlayheadFrame), Baseline.ChannelValues[ChannelIdx]);
					}
				}
				TransformSectionBaselines.Add(TransformSection, MoveTemp(Baseline));
			});
	}

	void FTimePosingViewportInteractor::ForEachTrackedSection(
		TFunctionRef<void(UMovieSceneControlRigParameterSection*)> InControlRigSectionFunc,
		TFunctionRef<void(UMovieScene3DTransformSection*)> InTransformSectionFunc) const
	{
		const TSharedPtr<ISequencer> Sequencer = OwningExtension ? OwningExtension->GetSequencer() : nullptr;
		const UMovieScene* MovieScene = Sequencer.IsValid() ? Private::GetFocusedMovieScene(Sequencer.ToSharedRef()) : nullptr;
		if (!MovieScene)
		{
			return;
		}

		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			for (UMovieSceneTrack* Track : MovieScene->FindTracks(UMovieSceneControlRigParameterTrack::StaticClass(), Binding.GetObjectGuid(), NAME_None))
			{
				if (const UMovieSceneControlRigParameterTrack* CRTrack = Cast<UMovieSceneControlRigParameterTrack>(Track))
				{
					for (UMovieSceneSection* Section : CRTrack->GetAllSections())
					{
						if (UMovieSceneControlRigParameterSection* CRSection = Cast<UMovieSceneControlRigParameterSection>(Section))
						{
							InControlRigSectionFunc(CRSection);
						}
					}
				}
			}

			for (UMovieSceneTrack* Track : MovieScene->FindTracks(UMovieScene3DTransformTrack::StaticClass(), Binding.GetObjectGuid(), NAME_None))
			{
				if (const UMovieScene3DTransformTrack* TransformTrack = Cast<UMovieScene3DTransformTrack>(Track))
				{
					for (UMovieSceneSection* Section : TransformTrack->GetAllSections())
					{
						if (UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(Section))
						{
							InTransformSectionFunc(TransformSection);
						}
					}
				}
			}
		}
	}

	bool FTimePosingViewportInteractor::ComputeCommittedActorDeltas(FActorSnapshot& InOutSnapshot, const UTimePosingData& InData) const
	{
		UMovieScene3DTransformSection* Section = InOutSnapshot.WeakSection.Get();
		if (!Section)
		{
			return false;
		}
		const TArrayView<FMovieSceneDoubleChannel* const> DoubleChannels =
			Section->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
		if (DoubleChannels.Num() < 9)
		{
			return false;
		}

		// Diff the committed key at FrameAtStart against the pre-edit value; ComputeFullDelta is unset outside the window.
		bool bAnyDelta = false;
		for (int32 ChannelIdx = 0; ChannelIdx < 9; ++ChannelIdx)
		{
			InOutSnapshot.FullDeltas[ChannelIdx] = 0.0;

			FMovieSceneDoubleChannel* Channel = DoubleChannels[ChannelIdx];
			if (!Channel)
			{
				continue;
			}
			TMovieSceneChannelData<FMovieSceneDoubleValue> ChannelData = Channel->GetData();
			const int32 KeyIndex = ChannelData.FindKey(InOutSnapshot.FrameAtStart);
			if (KeyIndex == INDEX_NONE)
			{
				continue;
			}
			const double ObservedDelta = ChannelData.GetValues()[KeyIndex].Value - InOutSnapshot.PreDragValues[ChannelIdx];
			if (FMath::IsNearlyZero(ObservedDelta))
			{
				continue;
			}
			const TOptional<double> FullDelta = InData.ComputeFullDelta(InOutSnapshot.FrameAtStart, ObservedDelta);
			if (FullDelta.IsSet())
			{
				InOutSnapshot.FullDeltas[ChannelIdx] = *FullDelta;
				bAnyDelta = true;
			}
		}
		return bAnyDelta;
	}

	bool FTimePosingViewportInteractor::BeginOffFrameEdit(TConstArrayView<FFrameNumber> InEditFrames)
	{
		if (++OffFrameEditDepth > 1)
		{
			return false;
		}

		OffFrameControlSnapshots.Reset();
		OffFrameActorSnapshots.Reset();

		// Single distinct frame only; multi-frame edits just key.
		if (InEditFrames.IsEmpty() || !OwningExtension || !OwningExtension->IsActive())
		{
			return false;
		}
		const FFrameNumber EditFrame = InEditFrames[0];
		for (const FFrameNumber Frame : InEditFrames)
		{
			if (Frame != EditFrame)
			{
				return false;
			}
		}

		ForEachTrackedSection(
			[this, EditFrame](UMovieSceneControlRigParameterSection* CRSection)
			{
				const TArrayView<FMovieSceneFloatChannel* const> FloatChannels =
					CRSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();

				FControlSnapshot& Snapshot = OffFrameControlSnapshots.AddDefaulted_GetRef();
				Snapshot.WeakSection = CRSection;
				Snapshot.FirstChannelIndex = 0;
				Snapshot.ChannelCount = FloatChannels.Num();
				Snapshot.FrameAtStart = EditFrame;
				Snapshot.SectionSignature = CRSection->GetSignature();
				Snapshot.PreDragValues.SetNumZeroed(FloatChannels.Num());
				Snapshot.FullDeltas.Init(0.0, FloatChannels.Num());
				for (int32 ChannelIdx = 0; ChannelIdx < FloatChannels.Num(); ++ChannelIdx)
				{
					if (FloatChannels[ChannelIdx])
					{
						FloatChannels[ChannelIdx]->Evaluate(FFrameTime(EditFrame), Snapshot.PreDragValues[ChannelIdx]);
					}
				}
			},
			[this, EditFrame](UMovieScene3DTransformSection* TransformSection)
			{
				const TArrayView<FMovieSceneDoubleChannel* const> DoubleChannels =
					TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
				if (DoubleChannels.Num() < 9)
				{
					return;
				}

				FActorSnapshot& Snapshot = OffFrameActorSnapshots.AddDefaulted_GetRef();
				Snapshot.WeakSection = TransformSection;
				Snapshot.FrameAtStart = EditFrame;
				Snapshot.SectionSignature = TransformSection->GetSignature();
				for (int32 ChannelIdx = 0; ChannelIdx < 9; ++ChannelIdx)
				{
					if (DoubleChannels[ChannelIdx])
					{
						DoubleChannels[ChannelIdx]->Evaluate(FFrameTime(EditFrame), Snapshot.PreDragValues[ChannelIdx]);
					}
				}
			});
		return true;
	}

	void FTimePosingViewportInteractor::EndOffFrameEdit(uint32 InGeneration, bool bInSpread)
	{
		if (InGeneration != OffFrameEditGeneration || OffFrameEditDepth <= 0 || --OffFrameEditDepth > 0)
		{
			return;
		}

		const UTimePosingData* Data = (bInSpread && OwningExtension && OwningExtension->IsActive()) ? OwningExtension->GetTool()->GetData() : nullptr;
		bool bAnyApplied = false;
		if (Data)
		{
			// Spread only sections whose key at the edit frame moved; untouched sections diff to zero.
			for (FControlSnapshot& Snapshot : OffFrameControlSnapshots)
			{
				if (ComputeCommittedControlDeltas(Snapshot, *Data))
				{
					ApplyControlPose(Snapshot);
					bAnyApplied = true;
				}
			}
			for (FActorSnapshot& Snapshot : OffFrameActorSnapshots)
			{
				if (ComputeCommittedActorDeltas(Snapshot, *Data))
				{
					ApplyActorPose(Snapshot);
					bAnyApplied = true;
				}
			}
		}

		OffFrameControlSnapshots.Reset();
		OffFrameActorSnapshots.Reset();

		// Re-snapshot the playhead baselines so the live paths do not see this edit as a new one.
		InvalidatePending();
		RefreshBaselines();

		// Refresh views (trails, ghosts) on the spread keys.
		if (bAnyApplied)
		{
			if (const TSharedPtr<ISequencer> Sequencer = OwningExtension->GetSequencer())
			{
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
			}
		}
	}

	void FTimePosingViewportInteractor::DetectTransformEdits()
	{
		if (TransformSectionBaselines.IsEmpty())
		{
			return;
		}
		if (!OwningExtension || !OwningExtension->IsActive())
		{
			return;
		}
		const UTimePosingData* Data = OwningExtension->GetTool()->GetData();
		if (!Data)
		{
			return;
		}

		// Weak keys can go stale; collect them and drop after the scan (don't mutate the map mid-iteration).
		TArray<TWeakObjectPtr<UMovieScene3DTransformSection>> DeadSections;

		for (TPair<TWeakObjectPtr<UMovieScene3DTransformSection>, FTransformBaseline>& Pair : TransformSectionBaselines)
		{
			UMovieScene3DTransformSection* Section = Pair.Key.Get();
			if (!Section)
			{
				DeadSections.Add(Pair.Key);
				continue;
			}

			FTransformBaseline& Baseline = Pair.Value;
			if (Section->GetSignature() == Baseline.SectionSignature)
			{
				// Nothing committed on this section since its baseline was taken - leave it alone.
				continue;
			}

			const TArrayView<FMovieSceneDoubleChannel* const> DoubleChannels =
				Section->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
			if (DoubleChannels.Num() < 9)
			{
				continue;
			}

			// Signature advanced -> some tool committed a key. Diff the committed key at the pose frame
			// against the pre-edit baseline to recover the user's delta. Any tool that keys the transform
			// (gizmo, pivot, motion trail, details panel) lands here identically. ComputeFullDelta returns
			// unset when the pose frame is outside [FarLeft, FarRight], so the range check is implicit.
			FActorSnapshot Snapshot;
			Snapshot.WeakSection = Section;
			Snapshot.FrameAtStart = Baseline.Frame;
			Snapshot.SectionSignature = Baseline.SectionSignature;
			for (int32 ChannelIdx = 0; ChannelIdx < 9; ++ChannelIdx)
			{
				Snapshot.PreDragValues[ChannelIdx] = Baseline.ChannelValues[ChannelIdx];
			}

			if (ComputeCommittedActorDeltas(Snapshot, *Data))
			{
				// ApplyActorPose rewinds the committed key at the pose frame to the pre-edit value, then
				// spreads the weighted delta. It sets bApplyingPending for its duration; our channel writes
				// don't re-broadcast OnMovieSceneDataChanged (and it early-returns if they did), so there's
				// no re-entrancy.
				ApplyActorPose(Snapshot);
			}

			// Re-baseline this section in place (whether or not we applied) so the next commit diffs against
			// the just-applied state. A multi-fire edit (details-panel spinner drag, continuous autokey)
			// broadcasts OnMovieSceneDataChanged repeatedly; because ApplyActorPose only rewinds the
			// pose-frame key, each incremental diff-and-spread accumulates weight x total exactly once on the
			// neighbours instead of doubling. It also makes iterative same-frame re-posing correct. The new
			// signature is read after ApplyActorPose, so its own writes don't re-trigger us next broadcast.
			Baseline.SectionSignature = Section->GetSignature();
			for (int32 ChannelIdx = 0; ChannelIdx < 9; ++ChannelIdx)
			{
				double Value = 0.0;
				if (DoubleChannels[ChannelIdx])
				{
					DoubleChannels[ChannelIdx]->Evaluate(FFrameTime(Baseline.Frame), Value);
				}
				Baseline.ChannelValues[ChannelIdx] = Value;
			}
		}

		for (const TWeakObjectPtr<UMovieScene3DTransformSection>& DeadKey : DeadSections)
		{
			TransformSectionBaselines.Remove(DeadKey);
		}
	}

	void FTimePosingViewportInteractor::OnControlModified(UControlRig* InControlRig, FRigControlElement* InControlElement, const FRigControlModifiedContext& InContext)
	{
		// Mirror FControlRigParameterTrackEditor::HandleControlModified's gate: react only to genuine user
		// keying edits (SetKey != Never - excludes evaluation and curve-editor re-sync), skip proxy /
		// visual-cue controls, game thread only. Also ignore undo (GIsTransacting) and our own spread
		// writes (bApplyingPending).
		if (InContext.SetKey == EControlRigSetKey::Never)
		{
			return;
		}
		if (!InControlRig || !InControlElement)
		{
			return;
		}
		if (!IsInGameThread() || GIsTransacting || bApplyingPending || OffFrameEditDepth > 0)
		{
			return;
		}
		if (!OwningExtension || !OwningExtension->IsActive())
		{
			return;
		}

		const FControlSettingsTopology& ControlSettings = InControlRig->GetHierarchy()->GetControlSettingsTopology(InControlElement);
		if (ControlSettings.AnimationType == ERigControlAnimationType::ProxyControl ||
			ControlSettings.AnimationType == ERigControlAnimationType::VisualCue)
		{
			return;
		}

		const UTimePosingData* Data = OwningExtension->GetTool()->GetData();
		if (!Data)
		{
			return;
		}
		const TSharedPtr<ISequencer> Sequencer = OwningExtension->GetSequencer();
		if (!Sequencer.IsValid())
		{
			return;
		}
		const TSharedRef<ISequencer> SequencerRef = Sequencer.ToSharedRef();

		const FName ControlName = InControlElement->GetFName();
		UMovieSceneControlRigParameterSection* Section = FindSectionToKey(SequencerRef, InControlRig, ControlName);
		if (!Section)
		{
			// Rig isn't in this Sequencer's focused movie scene (multi-Sequencer safety).
			return;
		}

		const FChannelMapInfo* ChannelInfo = Section->ControlChannelMap.Find(ControlName);
		if (!ChannelInfo)
		{
			return;
		}
		const int32 ChannelCount = Private::GetFloatChannelCount(InControlRig->GetHierarchy()->GetControlType(InControlElement));
		if (ChannelCount <= 0)
		{
			return;
		}

		// Resolve the edit frame. FLT_MAX means "current time" (the playhead); otherwise the context
		// carries the time in seconds (e.g. a curve-editor-driven re-key) - convert via tick resolution.
		FFrameNumber Frame;
		if (InContext.LocalTime == FLT_MAX)
		{
			Frame = SequencerRef->GetLocalTime().Time.GetFrame();
		}
		else
		{
			// Rounds to the nearest tick, as AddControlKeys does.
			Frame = SequencerRef->GetFocusedTickResolution().AsFrameTime(InContext.LocalTime).RoundToFrame();
		}

		// Outside the falloff window Time Posing stays out of the way - the plain key stands.
		if (Frame < Data->FarLeft || Frame > Data->FarRight)
		{
			return;
		}

		// Pre-edit baseline for this section (captured at the playhead). If it isn't the frame being
		// edited, we have no reliable pre-edit value to diff against, so leave the key alone.
		const FSectionBaseline* Baseline = SectionBaselines.Find(Section);
		if (!Baseline || Baseline->Frame != Frame)
		{
			return;
		}

		FControlSnapshot Snapshot;
		Snapshot.WeakSection = Section;
		Snapshot.FirstChannelIndex = ChannelInfo->ChannelIndex;
		Snapshot.ChannelCount = ChannelCount;
		Snapshot.FrameAtStart = Frame;
		Snapshot.SectionSignature = Baseline->SectionSignature;   // pre-edit signature (see FSectionBaseline)
		Snapshot.PreDragValues.SetNumZeroed(ChannelCount);
		Snapshot.FullDeltas.Init(0.0, ChannelCount);

		for (int32 LocalIdx = 0; LocalIdx < ChannelCount; ++LocalIdx)
		{
			const int32 ChannelIndex = Snapshot.FirstChannelIndex + LocalIdx;
			Snapshot.PreDragValues[LocalIdx] = Baseline->ChannelValues.IsValidIndex(ChannelIndex) ? Baseline->ChannelValues[ChannelIndex] : 0.0f;
		}

		// Sole absolute section: live value equals the section value, so skip edits that moved no channel.
		TArray<float> PostValues;
		if (Private::IsSoleAbsoluteSection(Section, Frame)
			&& Private::ReadControlValuesAsChannelValues(InControlRig, InControlElement, PostValues)
			&& PostValues.Num() == ChannelCount)
		{
			Snapshot.MovedChannels.Init(false, ChannelCount);
			bool bAnyMoved = false;
			for (int32 LocalIdx = 0; LocalIdx < ChannelCount; ++LocalIdx)
			{
				if (!FMath::IsNearlyZero(static_cast<double>(PostValues[LocalIdx]) - static_cast<double>(Snapshot.PreDragValues[LocalIdx])))
				{
					Snapshot.MovedChannels[LocalIdx] = true;
					bAnyMoved = true;
				}
			}
			if (!bAnyMoved)
			{
				return;
			}
		}

		// Time Posing never keys on its own; it spreads once the normal keying commits the pose key. Our
		// handler usually runs after the track editor (bound earlier), so the key is already present -
		// apply now, in the same transaction (one undo). Otherwise defer: OnMovieSceneDataChanged applies
		// it once the key is observed committed (autokey off + no manual key -> nothing spreads, the live
		// change stands).
		if (ComputeCommittedControlDeltas(Snapshot, *Data))
		{
			ApplyControlPose(Snapshot);
		}
		else
		{
			PendingControlPoses.Add(FRigControlKey{ InControlRig, ControlName }, MoveTemp(Snapshot));
		}
	}
}
