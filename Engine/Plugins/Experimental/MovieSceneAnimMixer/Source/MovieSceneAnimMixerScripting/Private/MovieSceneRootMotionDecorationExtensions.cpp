// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneRootMotionDecorationExtensions.h"

#include "AnimMixerBakeEvaluation.h"
#include "AnimMixerBoneMatching.h"
#include "AnimMixerRootTransformMode.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "GameFramework/Actor.h"
#include "BoneIndices.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"
#include "EntitySystem/MovieSceneSequenceInstanceHandle.h"
#include "Evaluation/MovieSceneEvaluationTemplateInstance.h"
#include "ISequencer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/QualifiedFrameTime.h"
#include "MovieScene.h"
#include "MovieSceneAnimMixerScriptingErrors.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneAnimMixerScriptingPermissions.h"
#include "MovieSceneRootMotionDecorationEvaluation.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "ScopedTransaction.h"
#include "Systems/MovieSceneRootMotionSystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneRootMotionDecorationExtensions)

#define LOCTEXT_NAMESPACE "MovieSceneRootMotionDecorationExtensions"

namespace UE::MovieScene::Private
{
	// Everything the bake/match operations need from the editor sequencer, resolved
	// together so the pieces cannot drift apart.
	//
	// The sequence comparison, the instance handle and the time must all refer to the
	// SAME sequence. Sequencer's playhead (GetLocalTime) is expressed in the FOCUSED
	// sequence's local space, so validating against the ROOT sequence and evaluating
	// the ROOT instance handle would bake at a time expressed in a different space
	// whenever the user has drilled into a subsequence - and would reject every
	// section living inside that subsequence outright. So focused is the correct
	// frame of reference throughout.
	struct FRootMotionEditorContext
	{
		TSharedPtr<ISequencer> Sequencer;
		AnimMixerBakeEvaluation::FBakeSequenceRef SequenceRef;
		UMovieSceneEntitySystemLinker* Linker = nullptr;
		FFrameTime Time;

		bool IsValid() const { return Sequencer.IsValid() && Linker && SequenceRef.IsValid(); }
	};

	// Resolve the active sequencer, verify the section (or any other object outered into a
	// sequence, such as its track) belongs to its focused sequence, and pair it with that
	// sequence's instance handle and playhead time.
	// Returns an invalid context, with the reason in OutError, if any condition fails.
	static FRootMotionEditorContext ResolveEditorContextForSection(UObject* Section, const TCHAR* CallerName, FString& OutError)
	{
		FRootMotionEditorContext Context;

		TSharedPtr<ISequencer> SequencerPtr = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		if (!SequencerPtr)
		{
			OutError = FString::Printf(TEXT("%s: no active sequencer; open the level sequence first"), CallerName);
			return Context;
		}

		// Both sequences must resolve before the match can be verified. Treating an
		// unresolvable sequence as "no mismatch" would let the bake below run against
		// whatever sequence the active sequencer happens to hold, writing a result
		// derived from unrelated evaluation state.
		UMovieSceneSequence* SectionSequence = Section ? Section->GetTypedOuter<UMovieSceneSequence>() : nullptr;
		if (!SectionSequence)
		{
			OutError = FString::Printf(TEXT("%s: section is not outered into a sequence; cannot verify it belongs to the active sequencer"), CallerName);
			return Context;
		}

		UMovieSceneSequence* FocusedSequence = SequencerPtr->GetFocusedMovieSceneSequence();
		if (SectionSequence != FocusedSequence)
		{
			OutError = FString::Printf(TEXT("%s: section's sequence is not the sequence currently focused in Sequencer; focus that sequence (drill into its shot/subsequence) first"), CallerName);
			return Context;
		}

		UMovieSceneEntitySystemLinker* Linker = SequencerPtr->GetEvaluationTemplate().GetEntitySystemLinker();
		if (!Linker)
		{
			OutError = FString::Printf(TEXT("%s: sequencer evaluation linker is null"), CallerName);
			return Context;
		}

		// Names the focused sequence rather than the root - see the note above on why the times
		// these entry points take are not root-space times.
		AnimMixerBakeEvaluation::FBakeSequenceRef FocusedSequenceRef;
		FocusedSequenceRef.RootInstanceHandle = SequencerPtr->GetEvaluationTemplate().GetRootInstanceHandle();
		FocusedSequenceRef.SequenceID = SequencerPtr->GetFocusedTemplateID();

		// Validated explicitly so every invalid context carries a reason.
		if (!FocusedSequenceRef.IsValid())
		{
			OutError = FString::Printf(TEXT("%s: could not resolve an evaluation instance for the focused sequence"), CallerName);
			return Context;
		}

		Context.Sequencer = SequencerPtr;
		Context.Linker = Linker;
		Context.SequenceRef = FocusedSequenceRef;
		Context.Time = SequencerPtr->GetLocalTime().Time;
		return Context;
	}

	// Settings must be the decoration hosted by Section; a mismatched pair would write one
	// section's match data into another section's decoration.
	static bool CheckSettingsBelongToSection(const UMovieSceneRootMotionSettingsDecoration* Settings, const UMovieSceneSection* Section, const TCHAR* CallerName)
	{
		if (Settings->GetTypedOuter<UMovieSceneSection>() != Section)
		{
			UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(
				FString::Printf(TEXT("%s: Settings must be the root motion settings decoration of the given section"), CallerName));
			return false;
		}
		return true;
	}

	// Scripting takes and reports frames in the sequence's display rate; the bake and the bone match
	// data work in tick resolution.
	static FFrameTime DisplayFrameToTickTime(const UMovieScene* MovieScene, double DisplayFrame)
	{
		return FFrameRate::TransformTime(FFrameTime::FromDecimal(DisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution());
	}

	static double TickTimeToDisplayFrame(const UMovieScene* MovieScene, FFrameTime TickTime)
	{
		return FFrameRate::TransformTime(TickTime, MovieScene->GetTickResolution(), MovieScene->GetDisplayRate()).AsDecimal();
	}
}

bool UE::MovieSceneAnimMixerScripting::Private::TrySetBoneMatch(
	UMovieSceneRootMotionSettingsDecoration* Settings,
	UMovieSceneSection* TargetSection,
	FName BoneName,
	UMovieSceneSection* ReferenceSection,
	EBoneMatchTimeMode TimeMode,
	bool bMatchLocationX,
	bool bMatchLocationY,
	bool bMatchLocationZ,
	bool bMatchRotationX,
	bool bMatchRotationY,
	bool bMatchRotationZ,
	EBoneMatchRotationReference RotationReference,
	FString& OutError)
{
	UMovieSceneAnimationMixerTrack* MixerTrack = Cast<UMovieSceneAnimationMixerTrack>(TargetSection->GetTypedOuter<UMovieSceneTrack>());
	if (!MixerTrack)
	{
		OutError = TEXT("SetBoneMatch: TargetSection is not on a UMovieSceneAnimationMixerTrack");
		return false;
	}

	const UE::MovieScene::Private::FRootMotionEditorContext EditorContext =
		UE::MovieScene::Private::ResolveEditorContextForSection(TargetSection, TEXT("SetBoneMatch"), OutError);
	if (!EditorContext.IsValid())
	{
		return false;
	}
	TSharedPtr<ISequencer> SequencerPtr = EditorContext.Sequencer;

	UE::MovieScene::AnimMixerBoneMatching::FBoneMatchingContext Context;
	Context.Linker = EditorContext.Linker;
	Context.SequenceRef = EditorContext.SequenceRef;
	Context.MixerTrack = MixerTrack;
	Context.CurrentTime = EditorContext.Time;

	FMovieSceneBoneMatchData MatchSettings;
	MatchSettings.BoneName = BoneName;
	MatchSettings.ReferenceSection = ReferenceSection;
	MatchSettings.MatchTimeMode = TimeMode;
	MatchSettings.bMatchLocationX = bMatchLocationX;
	MatchSettings.bMatchLocationY = bMatchLocationY;
	MatchSettings.bMatchLocationZ = bMatchLocationZ;
	MatchSettings.bMatchRotationX = bMatchRotationX;
	MatchSettings.bMatchRotationY = bMatchRotationY;
	MatchSettings.bMatchRotationZ = bMatchRotationZ;
	MatchSettings.RotationReference = RotationReference;
	MatchSettings.bIsValid = true;

	const EMovieSceneRootMotionTransformMode PreviousMode = Settings->GetRootTransformMode();

	FScopedTransaction Transaction(LOCTEXT("ScriptBoneMatch", "Bone Match"));

	// Modify() snapshots the decoration's pre-change state into the transaction, so it
	// must come before the mutations below for them to be undoable. The channel proxy is
	// transient derived state, not transacted data; dropping it here means nothing holds
	// a proxy built for the old mode while we mutate. It is dropped again after
	// TransformMode is assigned, so the next read rebuilds against the new mode.
	Settings->InvalidateDecorationChannelProxy();
	Settings->Modify();

	FMovieSceneBoneMatchData Result = UE::MovieScene::AnimMixerBoneMatching::ComputeBoneMatch(
		TargetSection, MatchSettings, Context);

	// Validity is checked BEFORE touching the channel. Transaction.Cancel() only
	// discards the undo record - UTransBuffer::Cancel performs no rollback - so
	// resetting first would erase the caller's existing bone match and then report
	// failure, losing data the call claims to have left alone.
	if (!Result.bIsValid)
	{
		OutError = TEXT("SetBoneMatch: ComputeBoneMatch returned an invalid result (check bone name and reference section)");
		Transaction.Cancel();
		return false;
	}

	Settings->BoneMatchChannel.Reset();
	Settings->BoneMatchChannel.GetData().AddKey(Result.MatchTime, Result);
	Settings->TransformMode.SetDefault((uint8)EMovieSceneRootMotionTransformMode::BoneMatch);

	// Drop the proxy again now the mode is BoneMatch, so the next read rebuilds it
	// against the BoneMatch channel set rather than the previous mode's.
	Settings->InvalidateDecorationChannelProxy();

	TSet<UMovieSceneSection*> Visited;
	Visited.Add(TargetSection);
	UE::MovieScene::AnimMixerBoneMatching::PropagateRematch(TargetSection, Context, Visited);

	TargetSection->InvalidateChannelProxy();

	const bool bModeChanged = PreviousMode != EMovieSceneRootMotionTransformMode::BoneMatch;
	SequencerPtr->NotifyMovieSceneDataChanged(bModeChanged
		? EMovieSceneDataChangeType::MovieSceneStructureItemsChanged
		: EMovieSceneDataChangeType::TrackValueChangedRefreshImmediately);

	return true;
}

bool UE::MovieSceneAnimMixerScripting::Private::TryClearBoneMatch(
	UMovieSceneRootMotionSettingsDecoration* Settings,
	UMovieSceneSection* Section,
	FString& OutError)
{
	const UE::MovieScene::Private::FRootMotionEditorContext EditorContext =
		UE::MovieScene::Private::ResolveEditorContextForSection(Section, TEXT("ClearBoneMatch"), OutError);
	if (!EditorContext.IsValid())
	{
		return false;
	}
	TSharedPtr<ISequencer> SequencerPtr = EditorContext.Sequencer;

	// Required because the rematch below walks this mixer track's hierarchy. Accepting a
	// non-mixer section would silently skip propagation while still reporting success.
	UMovieSceneAnimationMixerTrack* MixerTrack =
		Cast<UMovieSceneAnimationMixerTrack>(Section->GetTypedOuter<UMovieSceneTrack>());
	if (!MixerTrack)
	{
		OutError = TEXT("ClearBoneMatch: Section is not on a UMovieSceneAnimationMixerTrack");
		return false;
	}

	const EMovieSceneRootMotionTransformMode PreviousMode = Settings->GetRootTransformMode();

	FScopedTransaction Transaction(LOCTEXT("ScriptClearBoneMatch", "Clear Bone Match"));
	Settings->InvalidateDecorationChannelProxy();
	Settings->Modify();
	Settings->BoneMatchChannel.Reset();

	if (PreviousMode == EMovieSceneRootMotionTransformMode::BoneMatch)
	{
		Settings->TransformMode.SetDefault((uint8)EMovieSceneRootMotionTransformMode::Asset);
	}
	Settings->InvalidateDecorationChannelProxy();
	Section->InvalidateChannelProxy();

	// Sections whose own match was computed relative to this one are now derived from a
	// match that no longer exists, so they must be recomputed, the same propagation
	// SetBoneMatch performs.
	{
		UE::MovieScene::AnimMixerBoneMatching::FBoneMatchingContext Context;
		Context.Linker = EditorContext.Linker;
		Context.SequenceRef = EditorContext.SequenceRef;
		Context.MixerTrack = MixerTrack;
		Context.CurrentTime = EditorContext.Time;

		TSet<UMovieSceneSection*> Visited;
		Visited.Add(Section);
		UE::MovieScene::AnimMixerBoneMatching::PropagateRematch(Section, Context, Visited);
	}

	// A mode change alters the decoration's channel set, so the outliner needs a
	// structure refresh. Otherwise request an immediate re-evaluation, because the
	// channel reset above may have changed evaluated data and a deferred refresh
	// would leave the viewport showing the pre-clear pose. (Clearing a decoration
	// that had no prior match changes nothing, so the refresh is redundant there -
	// harmless, and not worth branching on.)
	const bool bModeChanged = PreviousMode == EMovieSceneRootMotionTransformMode::BoneMatch;
	SequencerPtr->NotifyMovieSceneDataChanged(bModeChanged
		? EMovieSceneDataChangeType::MovieSceneStructureItemsChanged
		: EMovieSceneDataChangeType::TrackValueChangedRefreshImmediately);
	return true;
}

bool UE::MovieSceneAnimMixerScripting::Private::TryRecenterRootTransform(
	UMovieSceneRootMotionSettingsDecoration* Settings,
	UMovieSceneSection* Section,
	FString& OutError)
{
	UMovieSceneAnimationMixerTrack* MixerTrack = Cast<UMovieSceneAnimationMixerTrack>(Section->GetTypedOuter<UMovieSceneTrack>());
	if (!MixerTrack)
	{
		OutError = TEXT("RecenterRootTransform: Section is not on a UMovieSceneAnimationMixerTrack");
		return false;
	}

	const UE::MovieScene::Private::FRootMotionEditorContext EditorContext =
		UE::MovieScene::Private::ResolveEditorContextForSection(Section, TEXT("RecenterRootTransform"), OutError);
	if (!EditorContext.IsValid())
	{
		return false;
	}
	TSharedPtr<ISequencer> SequencerPtr = EditorContext.Sequencer;

	UE::MovieScene::AnimMixerBakeEvaluation::FBakeFilter Filter;
	Filter.IncludeOnlySections.Add(FObjectKey(Section));
	Filter.bSkipRootMotionConversion = true;

	UE::MovieScene::AnimMixerBakeEvaluation::FBakeResult Result = UE::MovieScene::AnimMixerBakeEvaluation::EvaluateAtTime(
		EditorContext.Linker, EditorContext.SequenceRef, MixerTrack, EditorContext.Time, Filter);

	FScopedTransaction Transaction(LOCTEXT("ScriptRecenterRoot", "Re-center Root Transform"));
	Settings->Modify();

	// Mirrors SetBoneMatch: an unusable bake must not overwrite the existing origin
	// with a default-constructed transform and then report success.
	if (!Result.IsValid())
	{
		OutError = TEXT("RecenterRootTransform: bake evaluation produced no usable pose; RootOriginLocation left unchanged");
		Transaction.Cancel();
		return false;
	}

	Settings->RootOriginLocation = Result.RootMotionTransform.GetTranslation();

	// RootOriginLocation feeds evaluation, so the change has to be pushed to Sequencer
	// for the viewport and the outliner to reflect it - the equivalent editor menu
	// operation does this too. Without it a scripted re-center appears to do nothing
	// until some other action forces a refresh.
	Section->InvalidateChannelProxy();
	SequencerPtr->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChangedRefreshImmediately);
	return true;
}

bool UE::MovieSceneAnimMixerScripting::Private::TryMoveRoot(
	UMovieSceneRootMotionSettingsDecoration* Settings,
	UMovieSceneSection* Section,
	const FVector& WorldTranslation,
	FString& OutError)
{
	UMovieSceneAnimationMixerTrack* MixerTrack = Cast<UMovieSceneAnimationMixerTrack>(Section->GetTypedOuter<UMovieSceneTrack>());
	if (!MixerTrack)
	{
		OutError = TEXT("MoveRoot: Section is not on a UMovieSceneAnimationMixerTrack");
		return false;
	}

	const UE::MovieScene::Private::FRootMotionEditorContext EditorContext =
		UE::MovieScene::Private::ResolveEditorContextForSection(Section, TEXT("MoveRoot"), OutError);
	if (!EditorContext.IsValid())
	{
		return false;
	}
	if (WorldTranslation.IsZero())
	{
		return true;
	}

	// Where the root renders at the playhead, from the section evaluated on its own, as the viewport drag reads it.
	const FFrameNumber KeyTime = EditorContext.Time.GetFrame();
	UE::MovieScene::AnimMixerBakeEvaluation::FBakeFilter SoloFilter;
	SoloFilter.IncludeOnlySections.Add(FObjectKey(Section));
	auto EvaluateRenderedRoot = [&EditorContext, MixerTrack, KeyTime, &SoloFilter]() -> TOptional<FVector>
	{
		const UE::MovieScene::AnimMixerBakeEvaluation::FBakeResult Result = UE::MovieScene::AnimMixerBakeEvaluation::EvaluateAtTime(
			EditorContext.Linker, EditorContext.SequenceRef, MixerTrack, FFrameTime(KeyTime), SoloFilter);
		return Result.IsValid() ? TOptional<FVector>(Result.RenderedRootTransform.GetTranslation()) : TOptional<FVector>();
	};
	const TOptional<FVector> Start = EvaluateRenderedRoot();
	if (!Start.IsSet())
	{
		OutError = TEXT("MoveRoot: the section does not evaluate at the playhead, so there is no root to move");
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("ScriptMoveRoot", "Move Mixer Root"));
	Settings->Modify();
	const FMovieSceneDoubleChannel LocationBefore[3] = { Settings->Location[0], Settings->Location[1], Settings->Location[2] };
	const FMovieSceneByteChannelDefaultOnly TransformModeBefore = Settings->TransformMode;
	const EMovieSceneRootMotionTransformMode ModeBefore = Settings->GetRootTransformMode();

	UE::Sequencer::AnimMixerRootMotion::MoveRoot(EditorContext.Sequencer, *Section, *Settings, KeyTime, WorldTranslation);

	// The offset cannot always reach every direction (see FOffsetDragState::SolveOffsetDelta), so the move is checked
	// rather than assumed, and undone when it falls short.
	constexpr double Tolerance = 0.1;
	const TOptional<FVector> Moved = EvaluateRenderedRoot();
	const double Missed = Moved.IsSet() ? FVector::Dist(Start.GetValue() + WorldTranslation, Moved.GetValue()) : WorldTranslation.Size();
	if (!Moved.IsSet() || Missed > Tolerance)
	{
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			Settings->Location[Axis] = LocationBefore[Axis];
		}
		Settings->TransformMode = TransformModeBefore;
		Settings->InvalidateDecorationChannelProxy();
		MixerTrack->InvalidateAccumulatedOffsetCache();
		OutError = FString::Printf(TEXT("MoveRoot: the offset cannot move the root that far (it ended %.2f cm from where it was asked to go); the decoration is unchanged"), Missed);
		Transaction.Cancel();
		return false;
	}

	// A decoration moved out of the Asset mode shows the Offset mode's channels, which needs the outliner rebuilt.
	EditorContext.Sequencer->NotifyMovieSceneDataChanged(Settings->GetRootTransformMode() != ModeBefore
		? EMovieSceneDataChangeType::MovieSceneStructureItemsChanged
		: EMovieSceneDataChangeType::TrackValueChangedRefreshImmediately);
	return true;
}

USkeletalMeshComponent* UE::MovieSceneAnimMixerScripting::Private::FindBoundSkeletalMesh(ISequencer& Sequencer, UMovieSceneAnimationMixerTrack* Track)
{
	for (const TWeakObjectPtr<>& WeakObject : Sequencer.FindObjectsInCurrentSequence(Track->FindObjectBindingGuid()))
	{
		UObject* BoundObject = WeakObject.Get();
		if (USkeletalMeshComponent* SkeletalMesh = Cast<USkeletalMeshComponent>(BoundObject))
		{
			return SkeletalMesh;
		}
		if (const AActor* Actor = Cast<AActor>(BoundObject))
		{
			if (USkeletalMeshComponent* SkeletalMesh = Actor->FindComponentByClass<USkeletalMeshComponent>())
			{
				return SkeletalMesh;
			}
		}
	}
	return nullptr;
}

bool UE::MovieSceneAnimMixerScripting::Private::TrySetRootTransformMode(
	UMovieSceneRootMotionSettingsDecoration* Settings,
	EMovieSceneRootMotionTransformMode Mode,
	FString& OutError)
{
	if (!StaticEnum<EMovieSceneRootMotionTransformMode>()->IsValidEnumValue(static_cast<int64>(Mode)))
	{
		OutError = TEXT("SetRootTransformMode: the mode is not a Root Transform Mode");
		return false;
	}
	if (Mode == EMovieSceneRootMotionTransformMode::BoneMatch)
	{
		OutError = TEXT("SetRootTransformMode: BoneMatch is set together with its match by SetBoneMatchAsync");
		return false;
	}
	if (Settings->GetRootTransformMode() == Mode)
	{
		return true;
	}

	FScopedTransaction Transaction(LOCTEXT("ScriptSetTransformMode", "Set Transform Mode"));
	UE::Sequencer::AnimMixerRootMotion::SetRootTransformMode(*Settings, Mode);

	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	if (Sequencer && Sequencer->GetFocusedMovieSceneSequence() == Settings->GetTypedOuter<UMovieSceneSequence>())
	{
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	}
	return true;
}

bool UMovieSceneRootMotionDecorationExtensions::SetBoneMatch(
	UMovieSceneRootMotionSettingsDecoration* Settings,
	UMovieSceneSection* TargetSection,
	FName BoneName,
	UMovieSceneSection* ReferenceSection,
	EBoneMatchTimeMode TimeMode,
	bool bMatchLocationX,
	bool bMatchLocationY,
	bool bMatchLocationZ,
	bool bMatchRotationX,
	bool bMatchRotationY,
	bool bMatchRotationZ,
	EBoneMatchRotationReference RotationReference)
{
	if (!Settings)
	{
		FFrame::KismetExecutionMessage(TEXT("SetBoneMatch: Settings is null"), ELogVerbosity::Error);
		return false;
	}
	if (!TargetSection)
	{
		FFrame::KismetExecutionMessage(TEXT("SetBoneMatch: TargetSection is null"), ELogVerbosity::Error);
		return false;
	}
	if (BoneName.IsNone())
	{
		FFrame::KismetExecutionMessage(TEXT("SetBoneMatch: BoneName is empty"), ELogVerbosity::Error);
		return false;
	}
	if (!UE::MovieScene::Private::CheckSettingsBelongToSection(Settings, TargetSection, TEXT("SetBoneMatch")))
	{
		return false;
	}
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(Settings, true)
		|| !UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(TargetSection, true)
		|| (ReferenceSection && !UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(ReferenceSection, false)))
	{
		return false;
	}

	FString Error;
	if (!UE::MovieSceneAnimMixerScripting::Private::TrySetBoneMatch(Settings, TargetSection, BoneName, ReferenceSection, TimeMode,
		bMatchLocationX, bMatchLocationY, bMatchLocationZ, bMatchRotationX, bMatchRotationY, bMatchRotationZ, RotationReference, Error))
	{
		FFrame::KismetExecutionMessage(*Error, ELogVerbosity::Error);
		return false;
	}
	return true;
}

bool UMovieSceneRootMotionDecorationExtensions::ClearBoneMatch(
	UMovieSceneRootMotionSettingsDecoration* Settings,
	UMovieSceneSection* Section)
{
	if (!Settings)
	{
		FFrame::KismetExecutionMessage(TEXT("ClearBoneMatch: Settings is null"), ELogVerbosity::Error);
		return false;
	}
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("ClearBoneMatch: Section is null"), ELogVerbosity::Error);
		return false;
	}
	if (!UE::MovieScene::Private::CheckSettingsBelongToSection(Settings, Section, TEXT("ClearBoneMatch")))
	{
		return false;
	}
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(Settings, true)
		|| !UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(Section, true))
	{
		return false;
	}

	FString Error;
	if (!UE::MovieSceneAnimMixerScripting::Private::TryClearBoneMatch(Settings, Section, Error))
	{
		FFrame::KismetExecutionMessage(*Error, ELogVerbosity::Error);
		return false;
	}
	return true;
}

bool UMovieSceneRootMotionDecorationExtensions::RecenterRootTransform(
	UMovieSceneRootMotionSettingsDecoration* Settings,
	UMovieSceneSection* Section)
{
	if (!Settings)
	{
		FFrame::KismetExecutionMessage(TEXT("RecenterRootTransform: Settings is null"), ELogVerbosity::Error);
		return false;
	}
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("RecenterRootTransform: Section is null"), ELogVerbosity::Error);
		return false;
	}
	if (!UE::MovieScene::Private::CheckSettingsBelongToSection(Settings, Section, TEXT("RecenterRootTransform")))
	{
		return false;
	}
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(Settings, true)
		|| !UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(Section, true))
	{
		return false;
	}

	FString Error;
	if (!UE::MovieSceneAnimMixerScripting::Private::TryRecenterRootTransform(Settings, Section, Error))
	{
		FFrame::KismetExecutionMessage(*Error, ELogVerbosity::Error);
		return false;
	}
	return true;
}

EMovieSceneRootMotionTransformMode UMovieSceneRootMotionDecorationExtensions::GetRootTransformMode(UMovieSceneRootMotionSettingsDecoration* Settings)
{
	if (!Settings)
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("GetRootTransformMode: Settings is null"));
		return EMovieSceneRootMotionTransformMode::Asset;
	}
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(Settings, false))
	{
		return EMovieSceneRootMotionTransformMode::Asset;
	}
	return Settings->GetRootTransformMode();
}

bool UMovieSceneRootMotionDecorationExtensions::GetShowSkeleton(UMovieSceneRootMotionSettingsDecoration* Settings)
{
	if (!Settings)
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("GetShowSkeleton: Settings is null"));
		return false;
	}
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(Settings, false))
	{
		return false;
	}
#if WITH_EDITORONLY_DATA
	return Settings->bShowSkeleton;
#else
	return false;
#endif
}

void UMovieSceneRootMotionDecorationExtensions::SetShowSkeleton(UMovieSceneRootMotionSettingsDecoration* Settings, bool bShowSkeleton)
{
	if (!Settings)
	{
		UE::MovieSceneAnimMixerScripting::Private::RaiseScriptError(TEXT("SetShowSkeleton: Settings is null"));
		return;
	}
	// Viewport state that is not saved with the sequence, so a read-only sequence may still show its skeletons.
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(Settings, false))
	{
		return;
	}
#if WITH_EDITORONLY_DATA
	if (Settings->bShowSkeleton != bShowSkeleton)
	{
		Settings->bShowSkeleton = bShowSkeleton;
		GEditor->RedrawLevelEditingViewports();
	}
#endif
}

FMovieSceneBoneMatchScriptingData UMovieSceneRootMotionDecorationExtensions::GetBoneMatch(UMovieSceneRootMotionSettingsDecoration* Settings)
{
	using namespace UE::MovieScene;

	FMovieSceneBoneMatchScriptingData Out;
	if (!UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(Settings, false) || !Settings)
	{
		return Out;
	}
	if (!Settings->HasBoneMatch())
	{
		return Out;
	}

	const FMovieSceneBoneMatchData Data = Settings->GetBoneMatchData();
	Out.bHasBoneMatch = true;
	Out.BoneName = Data.BoneName;
	Out.ReferenceSection = Data.ReferenceSection.Get();
	Out.MatchTimeMode = Data.MatchTimeMode;
	Out.bMatchLocationX = Data.bMatchLocationX;
	Out.bMatchLocationY = Data.bMatchLocationY;
	Out.bMatchLocationZ = Data.bMatchLocationZ;
	Out.bMatchRotationX = Data.bMatchRotationX;
	Out.bMatchRotationY = Data.bMatchRotationY;
	Out.bMatchRotationZ = Data.bMatchRotationZ;
	Out.RotationReference = Data.RotationReference;
	Out.MatchTransform = Data.MatchTransform;
	Out.bIsValid = Data.bIsValid;
	Out.bIsDirty = Data.bIsDirty;

	if (const UMovieScene* MovieScene = Settings->GetTypedOuter<UMovieScene>())
	{
		Out.MatchFrame = Private::TickTimeToDisplayFrame(MovieScene, FFrameTime(Data.MatchTime));
	}
	return Out;
}

bool UE::MovieSceneAnimMixerScripting::Private::TryComputeBoneMatchDiagnostics(
	UMovieSceneSection* TargetSection,
	FName BoneName,
	UMovieSceneSection* ReferenceSection,
	EBoneMatchTimeMode TimeMode,
	bool bMatchLocationX,
	bool bMatchLocationY,
	bool bMatchLocationZ,
	bool bMatchRotationX,
	bool bMatchRotationY,
	bool bMatchRotationZ,
	EBoneMatchRotationReference RotationReference,
	FMovieSceneBoneMatchDiagnostics& OutDiagnostics,
	FString& OutError)
{
	OutDiagnostics = FMovieSceneBoneMatchDiagnostics();
	if (!TargetSection)
	{
		OutError = TEXT("ComputeBoneMatchDiagnostics: TargetSection is null");
		return false;
	}
	if (BoneName.IsNone())
	{
		OutError = TEXT("ComputeBoneMatchDiagnostics: BoneName is empty");
		return false;
	}

	UMovieSceneAnimationMixerTrack* MixerTrack = Cast<UMovieSceneAnimationMixerTrack>(TargetSection->GetTypedOuter<UMovieSceneTrack>());
	const UMovieScene* MovieScene = TargetSection->GetTypedOuter<UMovieScene>();
	if (!MixerTrack || !MovieScene)
	{
		OutError = TEXT("ComputeBoneMatchDiagnostics: TargetSection is not on a UMovieSceneAnimationMixerTrack");
		return false;
	}

	const UE::MovieScene::Private::FRootMotionEditorContext EditorContext =
		UE::MovieScene::Private::ResolveEditorContextForSection(TargetSection, TEXT("ComputeBoneMatchDiagnostics"), OutError);
	if (!EditorContext.IsValid())
	{
		return false;
	}

	UE::MovieScene::AnimMixerBoneMatching::FBoneMatchingContext Context;
	Context.Linker = EditorContext.Linker;
	Context.SequenceRef = EditorContext.SequenceRef;
	Context.MixerTrack = MixerTrack;
	Context.CurrentTime = EditorContext.Time;

	FMovieSceneBoneMatchData MatchSettings;
	MatchSettings.BoneName = BoneName;
	MatchSettings.ReferenceSection = ReferenceSection;
	MatchSettings.MatchTimeMode = TimeMode;
	MatchSettings.bMatchLocationX = bMatchLocationX;
	MatchSettings.bMatchLocationY = bMatchLocationY;
	MatchSettings.bMatchLocationZ = bMatchLocationZ;
	MatchSettings.bMatchRotationX = bMatchRotationX;
	MatchSettings.bMatchRotationY = bMatchRotationY;
	MatchSettings.bMatchRotationZ = bMatchRotationZ;
	MatchSettings.RotationReference = RotationReference;

	UE::MovieScene::AnimMixerBoneMatching::FBoneMatchDiagnostics Diagnostics;
	const FMovieSceneBoneMatchData Result = UE::MovieScene::AnimMixerBoneMatching::ComputeBoneMatch(TargetSection, MatchSettings, Context, &Diagnostics);

	OutDiagnostics.bIsValid = Result.bIsValid && Diagnostics.bUnderlyingValid && Diagnostics.bSectionValid;
	OutDiagnostics.MatchFrame = UE::MovieScene::Private::TickTimeToDisplayFrame(MovieScene, Diagnostics.MatchTime);
	OutDiagnostics.MatchTransform = OutDiagnostics.bIsValid ? Result.MatchTransform : FTransform::Identity;
	OutDiagnostics.bUnderlyingValid = Diagnostics.bUnderlyingValid;
	OutDiagnostics.UnderlyingRootMotionTransform = Diagnostics.UnderlyingRootMotionTransform;
	OutDiagnostics.UnderlyingAnimSpaceRoot = Diagnostics.UnderlyingAnimSpaceRoot;
	OutDiagnostics.UnderlyingAnimSpaceAccumulated = Diagnostics.UnderlyingAnimSpaceAccumulated;
	OutDiagnostics.UnderlyingBoneRelativeToRoot = Diagnostics.UnderlyingBoneRelativeToRoot;
	OutDiagnostics.UnderlyingBoneCS = Diagnostics.UnderlyingBoneCS;
	OutDiagnostics.bSectionValid = Diagnostics.bSectionValid;
	OutDiagnostics.SectionRootCS = Diagnostics.SectionRootCS;
	OutDiagnostics.SectionBoneRelativeToRoot = Diagnostics.SectionBoneRelativeToRoot;
	OutDiagnostics.SectionBoneCS = Diagnostics.SectionBoneCS;
	return true;
}

FMovieSceneBoneMatchDiagnostics UMovieSceneRootMotionDecorationExtensions::ComputeBoneMatchDiagnostics(
	UMovieSceneSection* TargetSection,
	FName BoneName,
	UMovieSceneSection* ReferenceSection,
	EBoneMatchTimeMode TimeMode,
	bool bMatchLocationX,
	bool bMatchLocationY,
	bool bMatchLocationZ,
	bool bMatchRotationX,
	bool bMatchRotationY,
	bool bMatchRotationZ,
	EBoneMatchRotationReference RotationReference)
{
	FMovieSceneBoneMatchDiagnostics Out;
	if (TargetSection
		&& (!UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(TargetSection, false)
			|| (ReferenceSection && !UE::MovieSceneAnimMixerScripting::Private::CheckDecorationObjectAccess(ReferenceSection, false))))
	{
		return Out;
	}
	FString Error;
	if (!UE::MovieSceneAnimMixerScripting::Private::TryComputeBoneMatchDiagnostics(TargetSection, BoneName, ReferenceSection, TimeMode,
		bMatchLocationX, bMatchLocationY, bMatchLocationZ, bMatchRotationX, bMatchRotationY, bMatchRotationZ, RotationReference, Out, Error))
	{
		FFrame::KismetExecutionMessage(*Error, ELogVerbosity::Error);
		return Out;
	}
	if (!Out.bIsValid)
	{
		FFrame::KismetExecutionMessage(
			*FString::Printf(TEXT("ComputeBoneMatchDiagnostics: no match computed (underlying pose %s, section pose %s)"),
				Out.bUnderlyingValid ? TEXT("valid") : TEXT("empty"),
				Out.bSectionValid ? TEXT("valid") : TEXT("empty")),
			ELogVerbosity::Warning);
	}
	return Out;
}

bool UE::MovieSceneAnimMixerScripting::Private::TryEvaluateMixerPose(
	UMovieSceneAnimationMixerTrack* Track,
	double Frame,
	const TArray<FName>& BoneNames,
	const TArray<UMovieSceneSection*>& IncludeOnlySections,
	const TArray<UMovieSceneSection*>& ExcludeSections,
	int32 MaxRow,
	bool bSkipRootMotionConversion,
	FMovieSceneMixerPoseScriptingResult& OutPose,
	FString& OutError)
{
	OutPose = FMovieSceneMixerPoseScriptingResult();
	OutPose.Frame = Frame;

	const UMovieScene* MovieScene = Track ? Track->GetTypedOuter<UMovieScene>() : nullptr;
	if (!MovieScene)
	{
		OutError = TEXT("EvaluateMixerPose: Track is null or not in a sequence");
		return false;
	}

	const UE::MovieScene::Private::FRootMotionEditorContext EditorContext =
		UE::MovieScene::Private::ResolveEditorContextForSection(Track, TEXT("EvaluateMixerPose"), OutError);
	if (!EditorContext.IsValid())
	{
		return false;
	}

	UE::MovieScene::AnimMixerBakeEvaluation::FBakeFilter Filter;
	for (UMovieSceneSection* Section : IncludeOnlySections)
	{
		if (Section)
		{
			Filter.IncludeOnlySections.Add(FObjectKey(Section));
		}
	}
	for (UMovieSceneSection* Section : ExcludeSections)
	{
		if (Section)
		{
			Filter.ExcludeSections.Add(FObjectKey(Section));
		}
	}
	Filter.MaxPriority = MaxRow;
	Filter.bSkipRootMotionConversion = bSkipRootMotionConversion;

	const UE::MovieScene::AnimMixerBakeEvaluation::FBakeResult Result = UE::MovieScene::AnimMixerBakeEvaluation::EvaluateAtTime(
		EditorContext.Linker, EditorContext.SequenceRef, Track, UE::MovieScene::Private::DisplayFrameToTickTime(MovieScene, Frame), Filter);

	OutPose.bIsValid = Result.IsValid();
	if (!OutPose.bIsValid)
	{
		return true;
	}

	OutPose.RootMotionTransform = Result.RootMotionTransform;
	OutPose.AnimationSpaceRootMotion = Result.AnimationSpaceRootMotion;
	OutPose.AnimSpaceAccumulatedTransform = Result.AnimSpaceAccumulatedTransform;

	for (const FName BoneName : BoneNames)
	{
		if (BoneName.IsNone() || Result.Pose.FindLODBoneIndexFromBoneName(BoneName) == INVALID_BONE_INDEX)
		{
			OutPose.MissingBoneNames.Add(BoneName);
			continue;
		}

		FTransform RelativeToRoot = UE::MovieScene::AnimMixerBoneMatching::ExtractBoneComponentSpaceTransform(Result.Pose, BoneName);
		RelativeToRoot.NormalizeRotation();
		FTransform AnimSpaceRoot = Result.AnimationSpaceRootMotion;
		AnimSpaceRoot.NormalizeRotation();

		OutPose.BoneNames.Add(BoneName);
		OutPose.BoneTransformsRelativeToRoot.Add(RelativeToRoot);
		OutPose.BoneTransformsAnimSpace.Add(RelativeToRoot * AnimSpaceRoot);
	}
	return true;
}

FMovieSceneMixerPoseScriptingResult UMovieSceneRootMotionDecorationExtensions::EvaluateMixerPose(
	UMovieSceneAnimationMixerTrack* Track,
	double Frame,
	const TArray<FName>& BoneNames,
	const TArray<UMovieSceneSection*>& IncludeOnlySections,
	const TArray<UMovieSceneSection*>& ExcludeSections,
	int32 MaxRow,
	bool bSkipRootMotionConversion)
{
	FMovieSceneMixerPoseScriptingResult Out;
	if (Track && !UE::MovieSceneAnimMixerScripting::Private::CheckTrackAccess(Track, false))
	{
		return Out;
	}
	FString Error;
	if (!UE::MovieSceneAnimMixerScripting::Private::TryEvaluateMixerPose(Track, Frame, BoneNames, IncludeOnlySections, ExcludeSections,
		MaxRow, bSkipRootMotionConversion, Out, Error))
	{
		FFrame::KismetExecutionMessage(*Error, ELogVerbosity::Error);
	}
	return Out;
}

#undef LOCTEXT_NAMESPACE
