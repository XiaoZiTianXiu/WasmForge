// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ISequencer.h"

#include "AnimatedRange.h"
#include "Camera/CameraComponent.h"
#include "Capabilities/CameraCutViewTargetCacheCapability.h"
#include "CoreGlobals.h"
#include "Misc/AssertionMacros.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "ITimeSlider.h"
#include "SequencerUtilities.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ISequencer)

namespace UE::Sequencer
{
	static int32 GlobalEvaluationSuspendCount = 0;
}

TWeakObjectPtr<UCameraComponent> ISequencer::GetLastEvaluatedCameraCut() const
{
	const TSharedPtr<const UE::MovieScene::FSharedPlaybackState> PlaybackState = FindSharedPlaybackState();
	const UE::MovieScene::FCameraCutViewTargetCacheCapability* Capability = PlaybackState
	   ? PlaybackState->FindCapability<UE::MovieScene::FCameraCutViewTargetCacheCapability>() : nullptr;
	return Capability ? Capability->LastViewTargetCamera.Get() : nullptr;
}

FAnimatedRange ISequencer::GetViewRange() const
{
	return FAnimatedRange();
}

FFrameRate ISequencer::GetRootTickResolution() const
{
	UMovieSceneSequence* RootSequence = GetRootMovieSceneSequence();
	if (RootSequence)
	{
		return RootSequence->GetMovieScene()->GetTickResolution();
	}

	ensureMsgf(false, TEXT("No valid sequence found."));
	return FFrameRate();
}

FFrameRate ISequencer::GetRootDisplayRate() const
{
	UMovieSceneSequence* RootSequence = GetRootMovieSceneSequence();
	if (RootSequence)
	{
		return RootSequence->GetMovieScene()->GetDisplayRate();
	}

	ensureMsgf(false, TEXT("No valid sequence found."));
	return FFrameRate();
}

FFrameRate ISequencer::GetFocusedTickResolution() const
{
	UMovieSceneSequence* FocusedSequence = GetFocusedMovieSceneSequence();
	if (FocusedSequence)
	{
		return FocusedSequence->GetMovieScene()->GetTickResolution();
	}

	ensureMsgf(false, TEXT("No valid sequence found."));
	return FFrameRate();
}

FFrameRate ISequencer::GetFocusedDisplayRate() const
{
	UMovieSceneSequence* FocusedSequence = GetFocusedMovieSceneSequence();
	if (FocusedSequence)
	{
		return FocusedSequence->GetMovieScene()->GetDisplayRate();
	}

	ensureMsgf(false, TEXT("No valid sequence found."));
	return FFrameRate();
}

FGuid ISequencer::CreateBinding(UObject& InObject, const FString& InName)
{
	UE::Sequencer::FCreateBindingParams BindingParams;
	BindingParams.BindingNameOverride = InName;
	return CreateBinding(InObject, BindingParams);
}

FGuid ISequencer::CreateBinding(UMovieSceneSequence* InSequence, UObject* InObject)
{
	if (GetFocusedMovieSceneSequence() == InSequence && InObject)
	{
		UE::Sequencer::FCreateBindingParams BindingParams;
		BindingParams.bAllowCustomBinding = true;
		return CreateBinding(*InObject, BindingParams);
	}
	return IMovieScenePlayer::CreateBinding(InSequence, InObject);
}

void ISequencer::SuspendAllEvaluation()
{
	check(IsInGameThread());
	++UE::Sequencer::GlobalEvaluationSuspendCount;
}

void ISequencer::ResumeAllEvaluation()
{
	check(IsInGameThread());
	check(UE::Sequencer::GlobalEvaluationSuspendCount > 0);
	--UE::Sequencer::GlobalEvaluationSuspendCount;
}

bool ISequencer::IsGlobalEvaluationSuspended()
{
	return UE::Sequencer::GlobalEvaluationSuspendCount > 0;
}

void ISequencer::SuspendEvaluation()
{
	check(IsInGameThread());
	++EvaluationSuspendCount;

	// A suspend and resume that both fall between two ticks never reach Tick's suspended branch, so mark it here as well.
	// SuspendAllEvaluation cannot reach instances and has the same gap; its callers hold the suspension across frames.
	bWasEvaluationSuspended = true;
}

void ISequencer::ResumeEvaluation()
{
	check(IsInGameThread());
	check(EvaluationSuspendCount > 0);
	--EvaluationSuspendCount;
}

bool ISequencer::IsEvaluationSuspended() const
{
	return EvaluationSuspendCount > 0 || (IsGlobalEvaluationSuspended() && !bExemptFromGlobalEvaluationSuspension);
}

void ISequencer::SetExemptFromGlobalEvaluationSuspension(bool bInExempt)
{
	check(IsInGameThread());
	bExemptFromGlobalEvaluationSuspension = bInExempt;
}
