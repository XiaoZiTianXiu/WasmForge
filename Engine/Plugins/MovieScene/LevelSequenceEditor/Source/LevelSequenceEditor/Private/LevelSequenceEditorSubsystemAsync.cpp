// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorSubsystem.h"

#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "HAL/PlatformTime.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequenceEditorScriptingAccess.h"
#include "Math/UnrealMathUtility.h"
#include "Compilation/MovieSceneCompiledDataManager.h"
#include "Evaluation/MovieSceneEvaluationTemplateInstance.h"
#include "Evaluation/MovieSceneSequenceHierarchy.h"
#include "MovieSceneSequence.h"
#include "MovieSceneSequenceID.h"
#include "MovieSceneSequencePlayer.h"
#include "Sections/MovieSceneSubSection.h"
#include "SequencerAsyncEvaluation.h"
#include "UObject/WeakObjectPtrTemplates.h"

namespace UE::Sequencer::Private
{
/** Fails the result unless scripting may read Sequence; operations must not reveal or drive hidden content. */
bool RequireReadableSequence(UAsyncFunctionResultVoid* Result, UMovieSceneSequence* Sequence, const TCHAR* SequenceDescription)
{
	FString Error;
	if (!UE::LevelSequenceEditor::Private::FindScriptableMovieScene(Sequence, false, SequenceDescription, Error))
	{
		Result->SetError(Error);
		return false;
	}
	return true;
}

/** The open Sequencer when scripting may read both its root and focused sequences; otherwise fails the result and returns null. */
TSharedPtr<ISequencer> RequireReadableSequencer(UAsyncFunctionResultVoid* Result)
{
	TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	UMovieSceneSequence* FocusedSequence = Sequencer ? Sequencer->GetFocusedMovieSceneSequence() : nullptr;
	if (!FocusedSequence)
	{
		Result->SetError(TEXT("No sequence is open in Sequencer."));
		return nullptr;
	}
	if (!RequireReadableSequence(Result, Sequencer->GetRootMovieSceneSequence(), TEXT("root level sequence"))
		|| !RequireReadableSequence(Result, FocusedSequence, TEXT("focused level sequence")))
	{
		return nullptr;
	}
	return Sequencer;
}

bool RequireSequence(UAsyncFunctionResultVoid* Result)
{
	return RequireReadableSequencer(Result).IsValid();
}

/** Whether the sub-section belongs to the sequence hierarchy open in Sequencer, which focusing requires. */
bool IsInOpenHierarchy(ISequencer& Sequencer, const UMovieSceneSubSection& SubSection)
{
	UMovieSceneCompiledDataManager* CompiledDataManager = Sequencer.GetEvaluationTemplate().GetCompiledDataManager();
	UMovieSceneSequence* RootSequence = Sequencer.GetRootMovieSceneSequence();
	if (!CompiledDataManager || !RootSequence)
	{
		return false;
	}
	const FMovieSceneSequenceHierarchy* Hierarchy = CompiledDataManager->FindHierarchy(CompiledDataManager->Compile(RootSequence));
	if (!Hierarchy)
	{
		return false;
	}
	// Sequencer identifies a sub-section's sequence instance by its deterministic ID within the root hierarchy.
	const FMovieSceneSequenceID SubSequenceID = SubSection.GetSequenceID();
	for (const TTuple<FMovieSceneSequenceID, FMovieSceneSubSequenceData>& Pair : Hierarchy->AllSubSequenceData())
	{
		if (Pair.Value.DeterministicSequenceID == SubSequenceID)
		{
			return true;
		}
	}
	return false;
}

bool IsFocusedOn(const TSharedPtr<ISequencer>& Sequencer, const TWeakObjectPtr<UMovieSceneSequence>& Sequence)
{
	return Sequencer && Sequence.IsValid() && Sequencer->GetFocusedMovieSceneSequence() == Sequence.Get();
}

FAsyncCompletion FailWith(UAsyncFunctionResultVoid* Result, FString Error)
{
	return [Result, Error = MoveTemp(Error)]()
	{
		Result->SetError(Error);
	};
}

FAsyncCompletion CompleteAfterNextWorldTick(UAsyncFunctionResultVoid* Result)
{
	return [Result]()
	{
		CompleteAfterWorldTick(Result);
	};
}

void WaitForPlayback(
	UAsyncFunctionResultVoid* Result,
	TWeakObjectPtr<UMovieSceneSequence> Sequence,
	TWeakPtr<ISequencer> WeakSequencer,
	int32 Frame,
	double Deadline)
{
	// Each wait spans one world tick; the playback deadline is enforced by the callback so a deadline that
	// falls inside a tick reports the playback timeout rather than a missing world tick.
	AfterWorldTick(Result, [Result, Sequence, WeakSequencer, Frame, Deadline]() -> FAsyncCompletion
	{
		TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
		if (!IsFocusedOn(Sequencer, Sequence))
		{
			if (Sequencer)
			{
				Sequencer->Pause();
			}
			return FailWith(Result, TEXT("The focused sequence changed before playback completed."));
		}
		if (Sequencer->GetPlaybackStatus() != EMovieScenePlayerStatus::Playing)
		{
			// PlayTo targets and stops at a time in the focused sequence, so compare in that local time.
			const FFrameTime StoppedTime = ConvertFrameTime(Sequencer->GetLocalTime().Time, Sequencer->GetFocusedTickResolution(), Sequencer->GetFocusedDisplayRate());
			const int32 StoppedAt = StoppedTime.RoundToFrame().Value;
			if (StoppedAt != Frame)
			{
				return FailWith(Result, FString::Printf(TEXT("Playback stopped at frame %d instead of %d. Check the playback range."), StoppedAt, Frame));
			}
			return CompleteAfterNextWorldTick(Result);
		}
		if (FPlatformTime::Seconds() >= Deadline)
		{
			Sequencer->Pause();
			return FailWith(Result, TEXT("Playback did not reach the requested frame before the timeout. Check the playback range and loop mode."));
		}
		return [Result, Sequence, WeakSequencer, Frame, Deadline]()
		{
			WaitForPlayback(Result, Sequence, WeakSequencer, Frame, Deadline);
		};
	}, [WeakSequencer]()
	{
		if (TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin())
		{
			Sequencer->Pause();
		}
	});
}
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::WaitForEvaluationAsync(double TimeoutSeconds)
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	UE::Sequencer::CompleteAfterWorldTick(Result, TimeoutSeconds);
	return Result;
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::OpenLevelSequenceAsync(ULevelSequence* Sequence)
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (Sequence && !UE::Sequencer::Private::RequireReadableSequence(Result, Sequence, TEXT("level sequence")))
	{
		return Result;
	}
	if (!Sequence || !ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Sequence))
	{
		Result->SetError(TEXT("The level sequence could not be opened."));
		return Result;
	}
	UE::Sequencer::CompleteAfterWorldTick(Result);
	return Result;
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::SetPlayheadFrameAsync(int32 Frame)
{
	using namespace UE::Sequencer::Private;
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	// Every step addresses this same Sequencer instance and the sequence it is focused on now.
	TSharedPtr<ISequencer> ActiveSequencer = RequireReadableSequencer(Result);
	if (!ActiveSequencer)
	{
		return Result;
	}
	TWeakObjectPtr<UMovieSceneSequence> Sequence = ActiveSequencer->GetFocusedMovieSceneSequence();
	TWeakPtr<ISequencer> WeakSequencer = ActiveSequencer;
	UE::Sequencer::AfterWorldTick(Result, [Result, Sequence, WeakSequencer, Frame]() -> UE::Sequencer::FAsyncCompletion
	{
		TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
		if (!IsFocusedOn(Sequencer, Sequence))
		{
			return FailWith(Result, TEXT("The focused sequence changed before the playhead could move."));
		}
		// The global playhead is root time, so the frame is in the root sequence's display rate.
		const FFrameTime GlobalTime = ConvertFrameTime(FFrameTime(FFrameNumber(Frame)), Sequencer->GetRootDisplayRate(), Sequencer->GetRootTickResolution());
		if (GlobalTime == Sequencer->GetGlobalTime().Time)
		{
			Sequencer->ForceEvaluate();
		}
		else
		{
			Sequencer->SetGlobalTime(GlobalTime);
		}
		return CompleteAfterNextWorldTick(Result);
	});
	return Result;
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::PlayToFrameAsync(int32 Frame, double TimeoutSeconds)
{
	using namespace UE::Sequencer::Private;
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	// Every step addresses this same Sequencer instance and the sequence it is focused on now.
	TSharedPtr<ISequencer> Sequencer = RequireReadableSequencer(Result);
	if (!Sequencer)
	{
		return Result;
	}
	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!FMath::IsFinite(TimeoutSeconds) || TimeoutSeconds <= 0.0)
	{
		Result->SetError(TEXT("Playback timeout must be positive and finite."));
		return Result;
	}
	FMovieSceneSequencePlaybackParams Params;
	Params.Frame = ConvertFrameTime(FFrameTime(FFrameNumber(Frame)), Sequencer->GetFocusedDisplayRate(), Sequencer->GetFocusedTickResolution());
	Sequencer->PlayTo(Params);
	WaitForPlayback(Result, Sequence, Sequencer, Frame, FPlatformTime::Seconds() + TimeoutSeconds);
	return Result;
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::FocusLevelSequenceAsync(UMovieSceneSubSection* SubSection)
{
	using namespace UE::AsyncFunctionResult;

	if (!SubSection || !SubSection->GetSequence())
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("A sub-section referencing a sequence is required."));
	}
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	const TSharedPtr<ISequencer> Sequencer = UE::Sequencer::Private::RequireReadableSequencer(Result);
	if (Sequencer && UE::Sequencer::Private::RequireReadableSequence(Result, SubSection->GetSequence(), TEXT("sub-sequence")))
	{
		if (!UE::Sequencer::Private::IsInOpenHierarchy(*Sequencer, *SubSection))
		{
			Result->SetError(TEXT("The sub-section is not part of the sequence hierarchy open in Sequencer."));
			return Result;
		}
		ULevelSequenceEditorBlueprintLibrary::FocusLevelSequence(SubSection);
		if (Sequencer->GetFocusedMovieSceneSequence() != SubSection->GetSequence())
		{
			Result->SetError(TEXT("Sequencer did not focus the sub-section's sequence."));
			return Result;
		}
		UE::Sequencer::CompleteAfterWorldTick(Result);
	}
	return Result;
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::CloseLevelSequenceAsync()
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
	UE::Sequencer::CompleteAfterWorldTick(Result);
	return Result;
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::RefreshCurrentLevelSequenceAsync()
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (!UE::Sequencer::Private::RequireSequence(Result))
	{
		return Result;
	}
	ULevelSequenceEditorBlueprintLibrary::RefreshCurrentLevelSequence();
	UE::Sequencer::CompleteAfterWorldTick(Result);
	return Result;
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::PlayAsync()
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (!UE::Sequencer::Private::RequireSequence(Result))
	{
		return Result;
	}
	ULevelSequenceEditorBlueprintLibrary::Play();
	UE::Sequencer::CompleteAfterWorldTick(Result);
	return Result;
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::PauseAsync()
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (!UE::Sequencer::Private::RequireSequence(Result))
	{
		return Result;
	}
	ULevelSequenceEditorBlueprintLibrary::Pause();
	UE::Sequencer::CompleteAfterWorldTick(Result);
	return Result;
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::ForceUpdateAsync()
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (!UE::Sequencer::Private::RequireSequence(Result))
	{
		return Result;
	}
	ULevelSequenceEditorBlueprintLibrary::ForceUpdate();
	UE::Sequencer::CompleteAfterWorldTick(Result);
	return Result;
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::RestorePreAnimatedStateAsync()
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	ULevelSequenceEditorBlueprintLibrary::RestorePreAnimatedState();
	UE::Sequencer::CompleteAfterWorldTick(Result);
	return Result;
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::SetLockCameraCutToViewportAsync(bool bLock)
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (!UE::Sequencer::Private::RequireSequence(Result))
	{
		return Result;
	}
	ULevelSequenceEditorBlueprintLibrary::SetLockCameraCutToViewport(bLock);
	UE::Sequencer::CompleteAfterWorldTick(Result);
	return Result;
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::FocusParentSequenceAsync()
{
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	const TSharedPtr<ISequencer> Sequencer = UE::Sequencer::Private::RequireReadableSequencer(Result);
	if (!Sequencer)
	{
		return Result;
	}
	// The parent becomes the focused sequence, so it must be readable too; it is the root or an intermediate sub-sequence.
	const TArray<FMovieSceneSequenceID>& Hierarchy = Sequencer->GetSubSequenceHierarchy();
	UMovieSceneSequence* ParentSequence = Sequencer->GetRootMovieSceneSequence();
	if (Hierarchy.Num() >= 2 && Hierarchy[Hierarchy.Num() - 2] != MovieSceneSequenceID::Root)
	{
		const UMovieSceneSubSection* ParentSection = Sequencer->FindSubSection(Hierarchy[Hierarchy.Num() - 2]);
		ParentSequence = ParentSection ? ParentSection->GetSequence() : nullptr;
	}
	if (!UE::Sequencer::Private::RequireReadableSequence(Result, ParentSequence, TEXT("parent sequence")))
	{
		return Result;
	}
	ULevelSequenceEditorBlueprintLibrary::FocusParentSequence();
	UE::Sequencer::CompleteAfterWorldTick(Result);
	return Result;
}

UAsyncFunctionResultVoid* ULevelSequenceEditorSubsystem::SetEmulatedNetworkMaskAsync(const EMovieSceneServerClientMask NetworkMask)
{
	UAsyncFunctionResultVoid* const Result = NewObject<UAsyncFunctionResultVoid>();

	const TSharedPtr<ISequencer> Sequencer = UE::Sequencer::Private::RequireReadableSequencer(Result);
	if (!Sequencer.IsValid())
	{
		return Result;
	}

	if (NetworkMask == EMovieSceneServerClientMask::None)
	{
		Result->SetError(TEXT("SetEmulatedNetworkMaskAsync cannot set the emulation mask to None"));
		return Result;
	}

	Sequencer->SetEmulatedNetworkMask(NetworkMask);
	UE::Sequencer::CompleteAfterWorldTick(Result);

	return Result;
}
