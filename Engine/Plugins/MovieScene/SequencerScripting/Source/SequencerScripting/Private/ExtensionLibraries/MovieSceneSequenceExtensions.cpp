// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSequenceExtensions.h"
#include "MovieSceneBinding.h"
#include "MovieSceneBindingProxy.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "MovieSceneTrack.h"
#include "MovieSceneClock.h"
#include "Evaluation/IMovieSceneCustomClockSource.h"
#include "GameFramework/Actor.h"
#include "MovieScene.h"
#include "Math/UnrealMathUtility.h"
#include "MovieSceneFolder.h"
#include "Evaluation/MovieSceneEvaluationTemplateInstance.h"
#include "Compilation/MovieSceneCompiledDataManager.h"
#include "MovieSceneSpawnable.h"
#include "SequencerScriptingRange.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneCommonHelpers.h"
#include "UniversalObjectLocator.h"
#include "Bindings/MovieSceneSpawnableActorBinding.h"
#include "SequencerScriptingAccess.h"
#include "SequencerScriptingFrameConversion.h"
#include "UObject/Stack.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneSequenceExtensions)

namespace
{
	// Resolves the movie scene of a sequence after applying the owning asset's editor access policy.
	// Raises and returns null for a null or inaccessible sequence.
	UMovieScene* GetAccessibleSequenceStructureMovieScene(UMovieSceneSequence* Sequence, bool bRequireWritable, const TCHAR* Context = TEXT("sequence structure"))
	{
		if (!Sequence)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Cannot access %s on a null sequence"), Context));
			return nullptr;
		}

		FString Error;
		if (!UE::SequencerScripting::IsObjectAccessibleForScripting(Sequence, bRequireWritable, Error))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(Error);
			return nullptr;
		}

		return Sequence->GetMovieScene();
	}

	UMovieScene* GetAccessibleSequenceTimingMovieScene(UMovieSceneSequence* Sequence, bool bRequireWritable)
	{
		return GetAccessibleSequenceStructureMovieScene(Sequence, bRequireWritable, TEXT("sequence timing"));
	}

	// Applies the access policy to a sequence that the caller has already null-checked, or that it handles
	// as null itself: a null sequence passes.
	bool CheckSequenceAccess(const UMovieSceneSequence* Sequence, bool bRequireWritable)
	{
		FString Error;
		if (Sequence && !UE::SequencerScripting::IsObjectAccessibleForScripting(Sequence, bRequireWritable, Error))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(Error);
			return false;
		}
		return true;
	}

	// As CheckSequenceAccess, but only for the owning asset's policy so a read-only movie scene can still be toggled.
	bool CheckSequenceAssetAccess(const UMovieSceneSequence* Sequence, bool bRequireWritable)
	{
		FString Error;
		if (Sequence && !UE::SequencerScripting::IsAssetAccessibleForScripting(Sequence, bRequireWritable, Error))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(Error);
			return false;
		}
		return true;
	}

	bool IsValidTimingFrameRate(const FFrameRate& FrameRate, const TCHAR* Name)
	{
		if (FrameRate.Numerator <= 0 || FrameRate.Denominator <= 0)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("%s must have a positive numerator and denominator"), Name));
			return false;
		}
		return true;
	}

	bool HasValidTimingFrameRates(const UMovieScene* MovieScene)
	{
		return IsValidTimingFrameRate(MovieScene->GetTickResolution(), TEXT("Movie scene tick resolution"))
			&& IsValidTimingFrameRate(MovieScene->GetDisplayRate(), TEXT("Movie scene display rate"));
	}

	// True when InMovieScene still holds InTrack as a root, camera cut or binding track, which a removed track outered to it is not
	static bool IsTrackInMovieScene(const UMovieScene& InMovieScene, const UMovieSceneTrack& InTrack)
	{
		FGuid BindingGuid;
		return InMovieScene.ContainsTrack(InTrack) || InMovieScene.GetCameraCutTrack() == &InTrack || InMovieScene.FindTrackBinding(InTrack, BindingGuid);
	}

	// True when a track of InMovieScene still holds InSection, which a removed section or a section on a removed track is not
	static bool IsSectionInMovieScene(const UMovieScene* const InMovieScene, const UMovieSceneSection& InSection)
	{
		const UMovieSceneTrack* const Track = InSection.GetTypedOuter<UMovieSceneTrack>();
		return Track && IsTrackInMovieScene(*InMovieScene, *Track) && Track->HasSection(InSection);
	}

	// Raises and returns false when no track of InMovieScene holds InSection
	static bool CheckSectionInMovieScene(const UMovieScene* const InMovieScene, const UMovieSceneSection& InSection)
	{
		if (!IsSectionInMovieScene(InMovieScene, InSection))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("%s is not in a track of the given sequence"), *InSection.GetPathName()));
			return false;
		}

		return true;
	}

#if WITH_EDITORONLY_DATA
	// Returns the sections grouped with InSection that a track of InMovieScene still holds, including InSection
	static TArray<UMovieSceneSection*> GetLiveSectionGroup(const UMovieScene& InMovieScene, const UMovieSceneSection& InSection)
	{
		TArray<UMovieSceneSection*> SectionsInGroup;
		if (const FMovieSceneSectionGroup* const Group = InMovieScene.GetSectionGroup(InSection))
		{
			for (const TWeakObjectPtr<UMovieSceneSection>& WeakGroupSection : *Group)
			{
				UMovieSceneSection* const GroupSection = WeakGroupSection.Get();
				if (GroupSection && IsSectionInMovieScene(&InMovieScene, *GroupSection))
				{
					SectionsInGroup.Add(GroupSection);
				}
			}
		}

		return SectionsInGroup;
	}
#endif

}

TArray<UMovieSceneTrack*> UMovieSceneSequenceExtensions::FilterTracks(TArrayView<UMovieSceneTrack* const> InTracks, UClass* DesiredClass, bool bExactMatch)
{
	TArray<UMovieSceneTrack*> Tracks;

	for (UMovieSceneTrack* Track : InTracks)
	{
		UClass* TrackClass = Track->GetClass();

		if ( TrackClass == DesiredClass || (!bExactMatch && TrackClass->IsChildOf(DesiredClass)) )
		{
			Tracks.Add(Track);
		}
	}

	return Tracks;
}

UMovieScene* UMovieSceneSequenceExtensions::GetMovieScene(UMovieSceneSequence* Sequence)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetMovieScene on a null sequence"), ELogVerbosity::Error);
		return nullptr;
	}

	return Sequence->GetMovieScene();
}

bool UMovieSceneSequenceExtensions::IsPlayableDirectly(UMovieSceneSequence* Sequence)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call IsPlayableDirectly on a null sequence"), ELogVerbosity::Error);
		return false;
	}

	return Sequence->IsPlayableDirectly();
}

void UMovieSceneSequenceExtensions::SetPlayableDirectly(UMovieSceneSequence* Sequence, bool bPlayableDirectly)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetPlayableDirectly on a null sequence"), ELogVerbosity::Error);
		return;
	}

	Sequence->SetPlayableDirectly(bPlayableDirectly);
}

TArray<UMovieSceneTrack*> UMovieSceneSequenceExtensions::GetTracks(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, false);
	if (!MovieScene)
	{
		return {};
	}

	TArray<UMovieSceneTrack*> Tracks = MovieScene->GetTracks();
	if (UMovieSceneTrack* CameraCutTrack = MovieScene->GetCameraCutTrack())
	{
		Tracks.AddUnique(CameraCutTrack);
	}
	return Tracks;
}

TArray<UMovieSceneTrack*> UMovieSceneSequenceExtensions::FindTracksByType(UMovieSceneSequence* Sequence, TSubclassOf<UMovieSceneTrack> TrackType)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call FindTracksByType on a null sequence"), ELogVerbosity::Error);
		return TArray<UMovieSceneTrack*>();
	}

	if (!CheckSequenceAccess(Sequence, false))
	{
		return TArray<UMovieSceneTrack*>();
	}

	UMovieScene* MovieScene   = GetMovieScene(Sequence);
	UClass*      DesiredClass = TrackType.Get();

	if (MovieScene && DesiredClass)
	{
		bool bExactMatch = false;
		TArray<UMovieSceneTrack*> MatchedTracks = FilterTracks(MovieScene->GetTracks(), TrackType.Get(), bExactMatch);

		// Have to check camera cut tracks separately since they're not in the root tracks array (why?)
		UMovieSceneTrack* CameraCutTrack = MovieScene->GetCameraCutTrack();
		if (CameraCutTrack && CameraCutTrack->GetClass()->IsChildOf(DesiredClass))
		{
			MatchedTracks.Add(CameraCutTrack);
		}

		return MatchedTracks;
	}

	return TArray<UMovieSceneTrack*>();
}

TArray<UMovieSceneTrack*> UMovieSceneSequenceExtensions::FindTracksByExactType(UMovieSceneSequence* Sequence, TSubclassOf<UMovieSceneTrack> TrackType)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call FindTracksByExactType on a null sequence"), ELogVerbosity::Error);
		return TArray<UMovieSceneTrack*>();
	}

	if (!CheckSequenceAccess(Sequence, false))
	{
		return TArray<UMovieSceneTrack*>();
	}

	UMovieScene* MovieScene   = GetMovieScene(Sequence);
	UClass*      DesiredClass = TrackType.Get();

	if (MovieScene && DesiredClass)
	{
		bool bExactMatch = true;
		TArray<UMovieSceneTrack*> MatchedTracks = FilterTracks(MovieScene->GetTracks(), TrackType.Get(), bExactMatch);

		// Have to check camera cut tracks separately since they're not in the root tracks array (why?)
		UMovieSceneTrack* CameraCutTrack = MovieScene->GetCameraCutTrack();
		if (CameraCutTrack && CameraCutTrack->GetClass() == DesiredClass)
		{
			MatchedTracks.Add(CameraCutTrack);
		}

		return MatchedTracks;
	}

	return TArray<UMovieSceneTrack*>();
}

UMovieSceneTrack* UMovieSceneSequenceExtensions::AddTrack(UMovieSceneSequence* Sequence, TSubclassOf<UMovieSceneTrack> TrackType)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, true);
	if (!MovieScene)
	{
		return nullptr;
	}
	UClass* TrackClass = TrackType.Get();
	if (!TrackClass || !TrackClass->IsChildOf(UMovieSceneTrack::StaticClass())
		|| TrackClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("AddTrack requires a concrete movie scene track class"));
		return nullptr;
	}

	// @todo: sequencer-python: track type compatibility with sequence. Currently that's really only loosely defined by track editors, which is not sufficient here.
	UMovieSceneTrack* NewTrack = nullptr;
	if (TrackClass->IsChildOf(UMovieSceneCameraCutTrack::StaticClass()))
	{
		NewTrack = MovieScene->AddCameraCutTrack(TrackType);
	}
	else
	{
		NewTrack = MovieScene->AddTrack(TrackType);
	}
	if (!NewTrack)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Failed to add a track of this type to the sequence"));
	}
	return NewTrack;
}

bool UMovieSceneSequenceExtensions::RemoveTrack(UMovieSceneSequence* Sequence, UMovieSceneTrack* Track)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, true);
	if (!MovieScene)
	{
		return false;
	}
	if (!Track)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot call RemoveTrack on a null track"));
		return false;
	}

	if (Track == MovieScene->GetCameraCutTrack())
	{
		MovieScene->RemoveCameraCutTrack();
		return true;
	}

	if (Track->IsA<UMovieSceneCameraCutTrack>())
	{
		return false;
	}

	if (!MovieScene->GetTracks().Contains(Track))
	{
		const UMovieScene* ReadOnlyMovieScene = MovieScene;
		for (const FMovieSceneBinding& Binding : ReadOnlyMovieScene->GetBindings())
		{
			if (Binding.GetTracks().Contains(Track))
			{
				return MovieScene->RemoveTrack(*Track);
			}
		}
		return false;
	}
	return MovieScene->RemoveTrack(*Track);
}


FFrameRate UMovieSceneSequenceExtensions::GetDisplayRate(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, false);
	return MovieScene ? MovieScene->GetDisplayRate() : FFrameRate();
}

void UMovieSceneSequenceExtensions::SetDisplayRate(UMovieSceneSequence* Sequence, FFrameRate DisplayRate)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, true);
	if (MovieScene && IsValidTimingFrameRate(DisplayRate, TEXT("Display rate")))
	{
		MovieScene->Modify();
		MovieScene->SetDisplayRate(DisplayRate);
	}
}

FFrameRate UMovieSceneSequenceExtensions::GetTickResolution(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, false);
	return MovieScene ? MovieScene->GetTickResolution() : FFrameRate();
}

void UMovieSceneSequenceExtensions::SetTickResolution(UMovieSceneSequence* Sequence, FFrameRate TickResolution)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, true);
	if (MovieScene && IsValidTimingFrameRate(TickResolution, TEXT("Requested tick resolution"))
		&& IsValidTimingFrameRate(MovieScene->GetTickResolution(), TEXT("Current tick resolution")))
	{
		MovieScene->Modify();
		UE::MovieScene::TimeHelpers::MigrateFrameTimes(MovieScene->GetTickResolution(), TickResolution, MovieScene);
	}
}

void UMovieSceneSequenceExtensions::SetTickResolutionDirectly(UMovieSceneSequence* Sequence, FFrameRate TickResolution)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetTickResolutionDirectly on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return;
	}

	UMovieScene* MovieScene = GetMovieScene(Sequence);
	if (MovieScene)	
	{
		MovieScene->Modify();

		MovieScene->SetTickResolutionDirectly(TickResolution);
	}
}

FSequencerScriptingRange UMovieSceneSequenceExtensions::MakeRange(UMovieSceneSequence* Sequence, int32 StartFrame, int32 Duration)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call MakeRange on a null sequence"), ELogVerbosity::Error);
		return FSequencerScriptingRange();
	}

	FFrameRate FrameRate = GetDisplayRate(Sequence);
	return FSequencerScriptingRange::FromNative(TRange<FFrameNumber>(StartFrame, StartFrame+Duration), FrameRate, FrameRate);
}

FSequencerScriptingRange UMovieSceneSequenceExtensions::MakeRangeSeconds(UMovieSceneSequence* Sequence, float StartTime, float Duration)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call MakeRangeSeconds on a null sequence"), ELogVerbosity::Error);
		return FSequencerScriptingRange();
	}

	FFrameRate FrameRate = GetDisplayRate(Sequence);
	return FSequencerScriptingRange::FromNative(TRange<FFrameNumber>((StartTime*FrameRate).FloorToFrame(), ((StartTime+Duration) * FrameRate).CeilToFrame()), FrameRate, FrameRate);
}

FSequencerScriptingRange UMovieSceneSequenceExtensions::GetPlaybackRange(UMovieSceneSequence* Sequence)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetPlaybackRange on a null sequence"), ELogVerbosity::Error);
		return FSequencerScriptingRange();
	}

	if (!CheckSequenceAccess(Sequence, false))
	{
		return FSequencerScriptingRange();
	}

	UMovieScene* MovieScene = GetMovieScene(Sequence);
	if (MovieScene)
	{
		return FSequencerScriptingRange::FromNative(MovieScene->GetPlaybackRange(), GetTickResolution(Sequence), GetDisplayRate(Sequence));
	}
	else
	{
		return FSequencerScriptingRange();
	}
}

int32 UMovieSceneSequenceExtensions::GetPlaybackStart(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, false);
	if (MovieScene && HasValidTimingFrameRates(MovieScene))
	{
		return ConvertFrameTime(UE::MovieScene::DiscreteInclusiveLower(MovieScene->GetPlaybackRange()),
			MovieScene->GetTickResolution(), MovieScene->GetDisplayRate()).FloorToFrame().Value;
	}
	return -1;
}

float UMovieSceneSequenceExtensions::GetPlaybackStartSeconds(UMovieSceneSequence* Sequence)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetPlaybackStartSeconds on a null sequence"), ELogVerbosity::Error);
		return -1.f;
	}

	if (!CheckSequenceAccess(Sequence, false))
	{
		return -1.f;
	}

	UMovieScene* MovieScene = GetMovieScene(Sequence);
	if (MovieScene)
	{
		FFrameRate DisplayRate = GetDisplayRate(Sequence);
		return DisplayRate.AsSeconds(ConvertFrameTime(UE::MovieScene::DiscreteInclusiveLower(MovieScene->GetPlaybackRange()), GetTickResolution(Sequence), DisplayRate));
	}

	return -1.f;
}

int32 UMovieSceneSequenceExtensions::GetPlaybackEnd(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, false);
	if (MovieScene && HasValidTimingFrameRates(MovieScene))
	{
		return ConvertFrameTime(UE::MovieScene::DiscreteExclusiveUpper(MovieScene->GetPlaybackRange()),
			MovieScene->GetTickResolution(), MovieScene->GetDisplayRate()).FloorToFrame().Value;
	}
	return -1;
}

float UMovieSceneSequenceExtensions::GetPlaybackEndSeconds(UMovieSceneSequence* Sequence)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetPlaybackEndSeconds on a null sequence"), ELogVerbosity::Error);
		return -1.f;
	}

	if (!CheckSequenceAccess(Sequence, false))
	{
		return -1.f;
	}

	UMovieScene* MovieScene = GetMovieScene(Sequence);
	if (MovieScene)
	{
		FFrameRate DisplayRate = GetDisplayRate(Sequence);
		return DisplayRate.AsSeconds(ConvertFrameTime(UE::MovieScene::DiscreteExclusiveUpper(MovieScene->GetPlaybackRange()), GetTickResolution(Sequence), DisplayRate));
	}

	return -1.f;
}

void UMovieSceneSequenceExtensions::SetPlaybackStart(UMovieSceneSequence* Sequence, int32 StartFrame)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, true);
	FFrameNumber NewStart;
	if (MovieScene && HasValidTimingFrameRates(MovieScene)
		&& UE::SequencerScripting::Private::TryConvertDisplayFrameToTicks(StartFrame, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution(), NewStart))
	{
		TRange<FFrameNumber> NewRange = MovieScene->GetPlaybackRange();
		NewRange.SetLowerBoundValue(NewStart);
		MovieScene->SetPlaybackRange(NewRange);
	}
}

void UMovieSceneSequenceExtensions::SetPlaybackStartSeconds(UMovieSceneSequence* Sequence, float StartTime)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetPlaybackStartSeconds on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return;
	}

	UMovieScene* MovieScene = GetMovieScene(Sequence);
	if (MovieScene)
	{
		TRange<FFrameNumber> NewRange = MovieScene->GetPlaybackRange();
		NewRange.SetLowerBoundValue((StartTime * GetTickResolution(Sequence)).RoundToFrame());

		MovieScene->SetPlaybackRange(NewRange);
	}
}

void UMovieSceneSequenceExtensions::SetPlaybackEnd(UMovieSceneSequence* Sequence, int32 EndFrame)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, true);
	FFrameNumber NewEnd;
	if (MovieScene && HasValidTimingFrameRates(MovieScene)
		&& UE::SequencerScripting::Private::TryConvertDisplayFrameToTicks(EndFrame, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution(), NewEnd))
	{
		TRange<FFrameNumber> NewRange = MovieScene->GetPlaybackRange();
		NewRange.SetUpperBoundValue(NewEnd);
		MovieScene->SetPlaybackRange(NewRange);
	}
}

void UMovieSceneSequenceExtensions::SetPlaybackRange(UMovieSceneSequence* Sequence, int32 StartFrame, int32 EndFrame)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, true);
	if (!MovieScene || !HasValidTimingFrameRates(MovieScene))
	{
		return;
	}
	if (StartFrame > EndFrame)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Playback start must not exceed playback end"));
		return;
	}

	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	FFrameNumber NewStart;
	FFrameNumber NewEnd;
	if (!UE::SequencerScripting::Private::TryConvertDisplayFrameToTicks(StartFrame, DisplayRate, TickResolution, NewStart)
		|| !UE::SequencerScripting::Private::TryConvertDisplayFrameToTicks(EndFrame, DisplayRate, TickResolution, NewEnd))
	{
		return;
	}
	MovieScene->SetPlaybackRange(TRange<FFrameNumber>(NewStart, NewEnd));
}

void UMovieSceneSequenceExtensions::SetPlaybackEndSeconds(UMovieSceneSequence* Sequence, float EndTime)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetPlaybackEndSeconds on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return;
	}

	UMovieScene* MovieScene = GetMovieScene(Sequence);
	if (MovieScene)
	{
		TRange<FFrameNumber> NewRange = MovieScene->GetPlaybackRange();
		NewRange.SetUpperBoundValue((EndTime * GetTickResolution(Sequence)).RoundToFrame());

		MovieScene->SetPlaybackRange(NewRange);
	}
}

void UMovieSceneSequenceExtensions::SetViewRangeStart(UMovieSceneSequence* Sequence, double StartTimeInSeconds)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetViewRangeStart on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return;
	}

	UMovieScene* MovieScene = GetMovieScene(Sequence);
	if (MovieScene)
	{
#if WITH_EDITORONLY_DATA
		MovieScene->SetViewRange(StartTimeInSeconds, MovieScene->GetEditorData().ViewEnd);
#endif
	}
}

double UMovieSceneSequenceExtensions::GetViewRangeStart(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, false);
	if (MovieScene)
	{
#if WITH_EDITORONLY_DATA
		return MovieScene->GetEditorData().ViewStart;
#endif
	}
	return 0;
}

void UMovieSceneSequenceExtensions::SetViewRangeEnd(UMovieSceneSequence* Sequence, double EndTimeInSeconds)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetViewRangeEnd on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return;
	}

	UMovieScene* MovieScene = GetMovieScene(Sequence);
	if (MovieScene)
	{
#if WITH_EDITORONLY_DATA
		MovieScene->SetViewRange(MovieScene->GetEditorData().ViewStart, EndTimeInSeconds);
#endif
	}
}

double UMovieSceneSequenceExtensions::GetViewRangeEnd(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, false);
	if (MovieScene)
	{
#if WITH_EDITORONLY_DATA
		return MovieScene->GetEditorData().ViewEnd;
#endif
	}
	return 0;
}

void UMovieSceneSequenceExtensions::SetWorkRangeStart(UMovieSceneSequence* Sequence, double StartTimeInSeconds)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetWorkRangeStart on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return;
	}

	UMovieScene* MovieScene = GetMovieScene(Sequence);
	if (MovieScene)
	{
#if WITH_EDITORONLY_DATA
		MovieScene->SetWorkingRange(StartTimeInSeconds, MovieScene->GetEditorData().WorkEnd);
#endif
	}
}

double UMovieSceneSequenceExtensions::GetWorkRangeStart(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, false);
	if (MovieScene)
	{
#if WITH_EDITORONLY_DATA
		return MovieScene->GetEditorData().WorkStart;
#endif
	}
	return 0;
}

void UMovieSceneSequenceExtensions::SetWorkRangeEnd(UMovieSceneSequence* Sequence, double EndTimeInSeconds)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetWorkRangeEnd on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return;
	}

	UMovieScene* MovieScene = GetMovieScene(Sequence);
	if (MovieScene)
	{
#if WITH_EDITORONLY_DATA
		MovieScene->SetWorkingRange(MovieScene->GetEditorData().WorkStart, EndTimeInSeconds);
#endif
	}
}

double UMovieSceneSequenceExtensions::GetWorkRangeEnd(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, false);
	if (MovieScene)
	{
#if WITH_EDITORONLY_DATA
		return MovieScene->GetEditorData().WorkEnd;
#endif
	}
	return 0;
}

void UMovieSceneSequenceExtensions::SetViewRange(UMovieSceneSequence* Sequence, double StartTimeInSeconds, double EndTimeInSeconds)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, true);
	if (!MovieScene)
	{
		return;
	}
	if (!FMath::IsFinite(StartTimeInSeconds) || !FMath::IsFinite(EndTimeInSeconds) || StartTimeInSeconds >= EndTimeInSeconds)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The view range requires finite bounds with start before end"));
		return;
	}
#if WITH_EDITORONLY_DATA
	MovieScene->Modify();
	MovieScene->SetViewRange(StartTimeInSeconds, EndTimeInSeconds);
#else
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Timeline editor ranges require editor-only sequence data"));
#endif
}

void UMovieSceneSequenceExtensions::SetWorkRange(UMovieSceneSequence* Sequence, double StartTimeInSeconds, double EndTimeInSeconds)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, true);
	if (!MovieScene)
	{
		return;
	}
	if (!FMath::IsFinite(StartTimeInSeconds) || !FMath::IsFinite(EndTimeInSeconds) || StartTimeInSeconds >= EndTimeInSeconds)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The work range requires finite bounds with start before end"));
		return;
	}
#if WITH_EDITORONLY_DATA
	MovieScene->Modify();
	MovieScene->SetWorkingRange(StartTimeInSeconds, EndTimeInSeconds);
#else
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Timeline editor ranges require editor-only sequence data"));
#endif
}

void UMovieSceneSequenceExtensions::SetEvaluationType(UMovieSceneSequence* Sequence, EMovieSceneEvaluationType InEvaluationType)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, true);
	if (MovieScene)
	{
		MovieScene->Modify();
		MovieScene->SetEvaluationType(InEvaluationType);
	}
}

EMovieSceneEvaluationType UMovieSceneSequenceExtensions::GetEvaluationType(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, false);
	if (MovieScene)
	{
		return MovieScene->GetEvaluationType();
	}

	return EMovieSceneEvaluationType::WithSubFrames;
}

void UMovieSceneSequenceExtensions::SetClockSource(UMovieSceneSequence* Sequence, EUpdateClockSource InClockSource)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, true);
	if (MovieScene)
	{
		MovieScene->Modify();
		MovieScene->SetClockSource(InClockSource);
	}
}

EUpdateClockSource UMovieSceneSequenceExtensions::GetClockSource(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, false);
	if (MovieScene)
	{
		return MovieScene->GetClockSource();
	}

	return EUpdateClockSource::Tick;
}

void UMovieSceneSequenceExtensions::SetCustomClockSource(UMovieSceneSequence* Sequence, UObject* ClockSource)
{
	UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, true);
	if (!MovieScene)
	{
		return;
	}
	// The runtime resolves an actor to its first component implementing the interface, as the picker allows.
	const AActor* ClockSourceActor = Cast<AActor>(ClockSource);
	const bool bIsClockSource = ClockSource && (ClockSource->GetClass()->ImplementsInterface(UMovieSceneCustomClockSource::StaticClass())
		|| (ClockSourceActor && !ClockSourceActor->GetComponentsByInterface(UMovieSceneCustomClockSource::StaticClass()).IsEmpty()));
	if (!bIsClockSource)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("%s does not implement MovieSceneCustomClockSource"), *GetNameSafe(ClockSource)));
		return;
	}
	if (!UE::SequencerScripting::CheckAssetReferenceForScripting(Sequence, ClockSource))
	{
		return;
	}

	// A new clock is assigned every time, rather than repointing the current one, so the clock change is broadcast and
	// playback that already built a time controller from the old source picks up the new one.
	MovieScene->Modify();
	UMovieSceneExternalClock* ExternalClock = NewObject<UMovieSceneExternalClock>(MovieScene, NAME_None, RF_Transactional);
	ExternalClock->CustomClockSourcePath = ClockSource;
	MovieScene->SetCustomClock(ExternalClock);
}

UObject* UMovieSceneSequenceExtensions::GetCustomClockSource(UMovieSceneSequence* Sequence)
{
	const UMovieScene* MovieScene = GetAccessibleSequenceTimingMovieScene(Sequence, false);
	const UMovieSceneExternalClock* ExternalClock = MovieScene ? MovieScene->GetCustomClockAs<UMovieSceneExternalClock>() : nullptr;
	UObject* ClockSource = ExternalClock ? ExternalClock->CustomClockSourcePath.ResolveObject() : nullptr;
	FString AccessError;
	if (!UE::SequencerScripting::IsAssetAccessibleForScripting(ClockSource, false, AccessError))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The custom clock source is not visible in this editor"));
		return nullptr;
	}
	return ClockSource;
}

UMovieSceneClock* UMovieSceneSequenceExtensions::GetCustomClock(UMovieSceneSequence* InSequence)
{
	if (!InSequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetCustomClock on a null sequence"), ELogVerbosity::Error);
		return nullptr;
	}

	if (!CheckSequenceAccess(InSequence, false))
	{
		return nullptr;
	}

	UMovieScene* MovieScene = GetMovieScene(InSequence);
	if (MovieScene)
	{
		return MovieScene->GetCustomClock();
	}

	return nullptr;
}

FMovieSceneBindingProxy UMovieSceneSequenceExtensions::FindBindingByName(UMovieSceneSequence* Sequence, FString Name)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, false);
	if (!MovieScene)
	{
		return {};
	}
	if (Name.IsEmpty())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot find a binding with an empty name"));
		return {};
	}

	for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
	{
		const FMovieScenePossessable& Possessable = MovieScene->GetPossessable(Index);
		if (Possessable.GetName() == Name)
		{
			return FMovieSceneBindingProxy(Possessable.GetGuid(), Sequence);
		}
	}

	for (int32 Index = 0; Index < MovieScene->GetSpawnableCount(); ++Index)
	{
		const FMovieSceneSpawnable& Spawnable = MovieScene->GetSpawnable(Index);
		if (Spawnable.GetName() == Name)
		{
			return FMovieSceneBindingProxy(Spawnable.GetGuid(), Sequence);
		}
	}
	return {};
}

FMovieSceneBindingProxy UMovieSceneSequenceExtensions::FindBindingById(UMovieSceneSequence* Sequence, FGuid BindingId)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call FindBindingById on a null sequence"), ELogVerbosity::Error);
		return FMovieSceneBindingProxy();
	}

	if (!CheckSequenceAccess(Sequence, false))
	{
		return FMovieSceneBindingProxy();
	}

	UMovieScene* MovieScene = GetMovieScene(Sequence);
	if (MovieScene)
	{
		const FMovieSceneBinding* Binding = MovieScene->FindBinding(BindingId);
		if (Binding)
		{
			return FMovieSceneBindingProxy(Binding->GetObjectGuid(), Sequence);
		}
	}
	return FMovieSceneBindingProxy();
}

TArray<FMovieSceneBindingProxy> UMovieSceneSequenceExtensions::GetBindings(UMovieSceneSequence* Sequence)
{
	const UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, false);
	if (!MovieScene)
	{
		return {};
	}

	TArray<FMovieSceneBindingProxy> AllBindings;
	for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
	{
		AllBindings.Emplace(Binding.GetObjectGuid(), Sequence);
	}
	return AllBindings;
}

TArray<FMovieSceneBindingProxy> UMovieSceneSequenceExtensions::GetSpawnables(UMovieSceneSequence* Sequence)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetSpawnables on a null sequence"), ELogVerbosity::Error);
		return TArray<FMovieSceneBindingProxy>();
	}

	if (!CheckSequenceAccess(Sequence, false))
	{
		return TArray<FMovieSceneBindingProxy>();
	}

	TArray<FMovieSceneBindingProxy> AllSpawnables;

	UMovieScene* MovieScene = GetMovieScene(Sequence);
	if (MovieScene)
	{
		int32 Count = MovieScene->GetSpawnableCount();
		AllSpawnables.Reserve(Count);
		for (int32 i=0; i < Count; ++i)
		{
			AllSpawnables.Emplace(MovieScene->GetSpawnable(i).GetGuid(), Sequence);
		}
	}

	if (const FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
	{
		for (const FMovieSceneBindingReference& BindingReference : BindingReferences->GetAllReferences())
		{
			if (BindingReference.CustomBinding && BindingReference.CustomBinding->IsA<UMovieSceneSpawnableActorBinding>())
			{
				AllSpawnables.Emplace(BindingReference.ID, Sequence);
			}
		}
	}

	return AllSpawnables;
}

TArray<FMovieSceneBindingProxy> UMovieSceneSequenceExtensions::GetPossessables(UMovieSceneSequence* Sequence)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetPossessables on a null sequence"), ELogVerbosity::Error);
		return TArray<FMovieSceneBindingProxy>();
	}

	if (!CheckSequenceAccess(Sequence, false))
	{
		return TArray<FMovieSceneBindingProxy>();
	}

	TArray<FMovieSceneBindingProxy> AllPossessables;

	if (const FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
	{
		for (const FMovieSceneBindingReference& BindingReference : BindingReferences->GetAllReferences())
		{
			if (!BindingReference.CustomBinding)
			{
				AllPossessables.Emplace(BindingReference.ID, Sequence);
			}
		}
	}
	else
	{
		UMovieScene* MovieScene = GetMovieScene(Sequence);
		if (MovieScene)
		{
			int32 Count = MovieScene->GetPossessableCount();
			for (int32 i = 0; i < Count; ++i)
			{
				AllPossessables.Emplace(MovieScene->GetPossessable(i).GetGuid(), Sequence);
			}
		}
	}

	return AllPossessables;
}

FMovieSceneBindingProxy UMovieSceneSequenceExtensions::AddPossessable(UMovieSceneSequence* Sequence, UObject* ObjectToPossess)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call AddPossessable on a null sequence"), ELogVerbosity::Error);
		return FMovieSceneBindingProxy();
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return FMovieSceneBindingProxy();
	}

	if (!ObjectToPossess)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call AddPossessable on a null object"), ELogVerbosity::Error);
		return FMovieSceneBindingProxy();
	}

	FGuid NewGuid = Sequence->CreatePossessable(ObjectToPossess);
	return FMovieSceneBindingProxy(NewGuid, Sequence);
}

FMovieSceneBindingProxy UMovieSceneSequenceExtensions::AddEmptyBinding(UMovieSceneSequence* Sequence, const FString& Name)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, true, TEXT("bindings"));
	if (!MovieScene)
	{
		return FMovieSceneBindingProxy();
	}

	Sequence->Modify();

	const FString BindingName = MovieSceneHelpers::MakeUniqueBindingName(MovieScene, Name.IsEmpty() ? FString(TEXT("EmptyBinding")) : Name);
	const FGuid NewGuid = MovieScene->AddPossessable(BindingName, nullptr);

	// Sequencer's empty binding also holds an empty locator, so assigning an object later replaces it like any other binding.
	// Sequences without an FMovieSceneBindingReferences table return null here and get a plain possessable; Day Sequences
	// are one, since they store bindings in their own FDaySequenceBindingReferences.
	if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
	{
		BindingReferences->AddBinding(NewGuid, FUniversalObjectLocator());
	}

	return FMovieSceneBindingProxy(NewGuid, Sequence);
}

FMovieSceneBindingProxy UMovieSceneSequenceExtensions::AddSpawnableFromInstance(UMovieSceneSequence* Sequence, UObject* ObjectToSpawn)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call AddSpawnableFromInstance on a null sequence"), ELogVerbosity::Error);
		return FMovieSceneBindingProxy();
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return FMovieSceneBindingProxy();
	}

	if (!ObjectToSpawn)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call AddSpawnableFromInstance on a null object"), ELogVerbosity::Error);
		return FMovieSceneBindingProxy();
	}

	FGuid NewGuid = Sequence->AllowsSpawnableObjects() ? Sequence->CreateSpawnable(ObjectToSpawn) : FGuid();
	if (!NewGuid.IsValid())
	{
		FFrame::KismetExecutionMessage(*FString::Printf(TEXT("Cannot create a spawnable for %s: no spawnable binding type allowed in this editor supports it"), *GetNameSafe(ObjectToSpawn)), ELogVerbosity::Error);
	}
	return FMovieSceneBindingProxy(NewGuid, Sequence);
}

FMovieSceneBindingProxy UMovieSceneSequenceExtensions::AddSpawnableFromClass(UMovieSceneSequence* Sequence, UClass* ClassToSpawn)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call AddSpawnableFromClass on a null sequence"), ELogVerbosity::Error);
		return FMovieSceneBindingProxy();
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return FMovieSceneBindingProxy();
	}

	if (!ClassToSpawn)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call AddSpawnableFromClass on a null class"), ELogVerbosity::Error);
		return FMovieSceneBindingProxy();
	}

	FGuid NewGuid = Sequence->AllowsSpawnableObjects() ? Sequence->CreateSpawnable(ClassToSpawn) : FGuid();
	return FMovieSceneBindingProxy(NewGuid, Sequence);
}

TArray<UObject*> UMovieSceneSequenceExtensions::LocateBoundObjects(UMovieSceneSequence* Sequence, const FMovieSceneBindingProxy& InBinding, UObject* Context)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call LocateBoundObjects on a null sequence"), ELogVerbosity::Error);
		return TArray<UObject*>();
	}

	if (!CheckSequenceAccess(Sequence, false))
	{
		return TArray<UObject*>();
	}

	using namespace UE::MovieScene;

	FSharedPlaybackStateCreateParams CreateParams;
	CreateParams.PlaybackContext = Context;
	TSharedRef<FSharedPlaybackState> TransientPlaybackState = MakeShared<FSharedPlaybackState>(*Sequence, CreateParams);

	FMovieSceneEvaluationState State;
	TransientPlaybackState->AddCapabilityRaw(&State);
	State.AssignSequence(MovieSceneSequenceID::Root, *Sequence, TransientPlaybackState);

	TArrayView<TWeakObjectPtr<>> Objects = State.FindBoundObjects(InBinding.BindingID, MovieSceneSequenceID::Root, TransientPlaybackState);

	TArray<UObject*> Result;
	for (TWeakObjectPtr<> WeakObject : Objects)
	{
		if (WeakObject.IsValid())
		{
			Result.Add(WeakObject.Get());
		}
	}
	return Result;
}

FMovieSceneObjectBindingID UMovieSceneSequenceExtensions::GetBindingID(UMovieSceneSequence* Sequence, const FMovieSceneBindingProxy& InBinding)
{
	if (!CheckSequenceAccess(Sequence, false) || !CheckSequenceAccess(InBinding.Sequence, false))
	{
		return FMovieSceneObjectBindingID();
	}
	if (!InBinding.BindingID.IsValid())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot get a binding ID for an invalid binding GUID"));
		return FMovieSceneObjectBindingID();
	}
	return UE::MovieScene::FRelativeObjectBindingID(InBinding.BindingID);
}

FMovieSceneObjectBindingID UMovieSceneSequenceExtensions::GetPortableBindingID(UMovieSceneSequence* RootSequence, UMovieSceneSequence* DestinationSequence, const FMovieSceneBindingProxy& InBinding)
{
	if (!RootSequence || !DestinationSequence || !InBinding.Sequence)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Invalid sequence specified."));
		return FMovieSceneObjectBindingID();
	}

	if (!CheckSequenceAccess(RootSequence, false) || !CheckSequenceAccess(DestinationSequence, false) || !CheckSequenceAccess(InBinding.Sequence, false))
	{
		return FMovieSceneObjectBindingID();
	}

	// If they are all the same sequence, we're dealing with a local binding - this requires no computation
	if (RootSequence == DestinationSequence && RootSequence == InBinding.Sequence)
	{
		return UE::MovieScene::FRelativeObjectBindingID(InBinding.BindingID);
	}

	// Destination is the destination for the BindingID to be serialized / resolved within
	// Target is the target sequence that contains the actual binding

	TOptional<FMovieSceneSequenceID> DestinationSequenceID;
	TOptional<FMovieSceneSequenceID> TargetSequenceID;

	if (RootSequence == DestinationSequence)
	{
		DestinationSequenceID = MovieSceneSequenceID::Root;
	}
	if (RootSequence == InBinding.Sequence)
	{
		TargetSequenceID = MovieSceneSequenceID::Root;
	}

	// We know that we have at least one sequence ID to find, otherwise we would have entered the ::Local branch above
	UMovieSceneCompiledDataManager*     CompiledDataManager = UMovieSceneCompiledDataManager::GetPrecompiledData();
	const FMovieSceneCompiledDataID     DataID              = CompiledDataManager->Compile(RootSequence);
	const FMovieSceneSequenceHierarchy* Hierarchy           = CompiledDataManager->FindHierarchy(DataID);

	// If we have no hierarchy, the supplied RootSequence does not have any sub-sequences so the callee has given us bogus parameters
	if (!Hierarchy)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Root Sequence ('%s') does not have any sub-sequences."), *RootSequence->GetPathName()));
		return FMovieSceneObjectBindingID();
	}

	// Find the destination and/or target sequence IDs as required.
	// This method is flawed if there is more than one instance of the sequence within the hierarchy
	// In this case we just pick the first one we find
	for (const TTuple<FMovieSceneSequenceID, FMovieSceneSubSequenceData>& Pair : Hierarchy->AllSubSequenceData())
	{
		if (UMovieSceneSequence* SubSequence = Pair.Value.GetSequence())
		{
			if (!TargetSequenceID.IsSet() && SubSequence == InBinding.Sequence)
			{
				TargetSequenceID = Pair.Key;
			}
			if (!DestinationSequenceID.IsSet() && SubSequence == DestinationSequence)
			{
				DestinationSequenceID = Pair.Key;
			}

			if (DestinationSequenceID.IsSet() && TargetSequenceID.IsSet())
			{
				break;
			}
		}
	}

	if (!DestinationSequenceID.IsSet())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Unable to locate DestinationSequence ('%s') within Root Sequence hierarchy ('%s')."), *DestinationSequence->GetPathName(), *RootSequence->GetPathName()));
		return FMovieSceneObjectBindingID();
	}

	if (!TargetSequenceID.IsSet())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Unable to locate Sequence for InBinding ('%s') within Root Sequence hierarchy ('%s')."), *InBinding.Sequence->GetPathName(), *RootSequence->GetPathName()));
		return FMovieSceneObjectBindingID();
	}

	return UE::MovieScene::FRelativeObjectBindingID(DestinationSequenceID.GetValue(), TargetSequenceID.GetValue(), InBinding.BindingID, Hierarchy);
}

FMovieSceneBindingProxy UMovieSceneSequenceExtensions::ResolveBindingID(UMovieSceneSequence* RootSequence, FMovieSceneObjectBindingID InObjectBindingID)
{
	if (!RootSequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call ResolveBindingID on a null sequence"), ELogVerbosity::Error);
		return FMovieSceneBindingProxy();
	}

	UMovieSceneSequence* Sequence = RootSequence;

	FMovieSceneCompiledDataID DataID = UMovieSceneCompiledDataManager::GetPrecompiledData()->Compile(RootSequence);

	const FMovieSceneSequenceHierarchy* Hierarchy = UMovieSceneCompiledDataManager::GetPrecompiledData()->FindHierarchy(DataID);
	if (Hierarchy)
	{
		if (UMovieSceneSequence* SubSequence = Hierarchy->FindSubSequence(InObjectBindingID.ResolveSequenceID(MovieSceneSequenceID::Root, Hierarchy)))
		{
			Sequence = SubSequence;
		}
	}

	return FMovieSceneBindingProxy(InObjectBindingID.GetGuid(), Sequence);
}

TArray<UMovieSceneFolder*> UMovieSceneSequenceExtensions::GetRootFoldersInSequence(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, false);
	if (!MovieScene)
	{
		return {};
	}

#if WITH_EDITORONLY_DATA
	return TArray<UMovieSceneFolder*>(MovieScene->GetRootFolders());
#else
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Root folders require editor-only movie scene data"));
	return {};
#endif
}

UMovieSceneFolder* UMovieSceneSequenceExtensions::AddRootFolderToSequence(UMovieSceneSequence* Sequence, FString NewFolderName)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, true);
	if (!MovieScene)
	{
		return nullptr;
	}
	if (NewFolderName.IsEmpty())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot add a root folder with an empty name"));
		return nullptr;
	}
#if WITH_EDITORONLY_DATA
	UMovieSceneFolder* NewFolder = NewObject<UMovieSceneFolder>(MovieScene, NAME_None, RF_Transactional);
	MovieScene->Modify();
	NewFolder->SetFolderName(FName(*NewFolderName));
	MovieScene->AddRootFolder(NewFolder);
	return NewFolder;
#else
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Root folders require editor-only movie scene data"));
	return nullptr;
#endif
}

void UMovieSceneSequenceExtensions::RemoveRootFolderFromSequence(UMovieSceneSequence* Sequence, UMovieSceneFolder* Folder)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, true);
	if (!MovieScene)
	{
		return;
	}
	if (!Folder)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot remove a null root folder"));
		return;
	}
	if (Folder->GetTypedOuter<UMovieScene>() != MovieScene)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Folder does not belong to the given sequence"));
		return;
	}
#if WITH_EDITORONLY_DATA
	if (!MovieScene->GetRootFolders().Contains(Folder))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The specified folder is not a root folder"));
		return;
	}
	MovieScene->Modify();
	MovieScene->RemoveRootFolder(Folder);
#else
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Root folders require editor-only movie scene data"));
#endif
}

void UMovieSceneSequenceExtensions::GroupSections(UMovieSceneSequence* const Sequence, const TArray<UMovieSceneSection*>& Sections)
{
	UMovieScene* const MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, true);
	if (!MovieScene)
	{
		return;
	}

	TArray<UMovieSceneSection*> DistinctSections;
	for (int32 Index = 0; Index < Sections.Num(); ++Index)
	{
		UMovieSceneSection* const Section = Sections[Index];
		if (!Section)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Sections[%d] is null"), Index));
			return;
		}

		if (!CheckSectionInMovieScene(MovieScene, *Section))
		{
			return;
		}

		// A section with neither bound cannot move, so grouping it would do nothing
		if (!Section->HasStartFrame() && !Section->HasEndFrame())
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("%s has neither a start nor an end frame and cannot be grouped"), *Section->GetPathName()));
			return;
		}

		DistinctSections.AddUnique(Section);
	}

	if (DistinctSections.Num() < 2)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Grouping requires at least two distinct sections"));
		return;
	}

#if WITH_EDITORONLY_DATA
	MovieScene->GroupSections(DistinctSections);
#else
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Section groups require editor-only movie scene data"));
#endif
}

void UMovieSceneSequenceExtensions::UngroupSection(UMovieSceneSequence* const Sequence, UMovieSceneSection* const Section)
{
	UMovieScene* const MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, true);
	if (!MovieScene)
	{
		return;
	}

	if (!Section)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot ungroup a null section"));
		return;
	}

	if (!CheckSectionInMovieScene(MovieScene, *Section))
	{
		return;
	}

#if WITH_EDITORONLY_DATA
	// The scene decides membership, so a group reduced to this one held section can still be dissolved through it
	if (!MovieScene->IsSectionInGroup(*Section))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The section is not in a group"));
		return;
	}

	MovieScene->UngroupSection(*Section);
#else
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Section groups require editor-only movie scene data"));
#endif
}

TArray<UMovieSceneSection*> UMovieSceneSequenceExtensions::GetSectionGroup(UMovieSceneSequence* const Sequence, UMovieSceneSection* const Section)
{
	const UMovieScene* const MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, false);
	if (!MovieScene)
	{
		return {};
	}

	if (!Section)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot get the group of a null section"));
		return {};
	}

	if (!CheckSectionInMovieScene(MovieScene, *Section))
	{
		return {};
	}

#if WITH_EDITORONLY_DATA
	return GetLiveSectionGroup(*MovieScene, *Section);
#else
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Section groups require editor-only movie scene data"));
	return {};
#endif
}

TArray<UMovieSceneSection*> UMovieSceneSequenceExtensions::GetSectionGroups(UMovieSceneSequence* const Sequence)
{
	const UMovieScene* const MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, false);
	if (!MovieScene)
	{
		return {};
	}

#if WITH_EDITORONLY_DATA
	// The movie scene exposes groups only through their members, so each group is represented by the first of its held sections
	TArray<UMovieSceneSection*> FirstSections;
	TArray<const FMovieSceneSectionGroup*> SeenGroups;
	for (UMovieSceneSection* const Section : MovieScene->GetAllSections())
	{
		const FMovieSceneSectionGroup* const Group = Section ? MovieScene->GetSectionGroup(*Section) : nullptr;
		if (Group && !SeenGroups.Contains(Group))
		{
			SeenGroups.Add(Group);
			FirstSections.Add(Section);
		}
	}

	return FirstSections;
#else
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Section groups require editor-only movie scene data"));
	return {};
#endif
}

TArray<FMovieSceneMarkedFrame> UMovieSceneSequenceExtensions::GetMarkedFramesFromSequence(UMovieSceneSequence* Sequence, EMovieSceneTimeUnit TimeUnit)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, false, TEXT("sequence markers"));
	if (MovieScene)
	{
		TArray<FMovieSceneMarkedFrame> MarkedFrames = MovieScene->GetMarkedFrames();
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			FFrameRate TickResolution = MovieScene->GetTickResolution();
			FFrameRate DisplayRate = MovieScene->GetDisplayRate();

			for (FMovieSceneMarkedFrame& MarkedFrame : MarkedFrames)
			{
				MarkedFrame.TransformFrames(TickResolution, DisplayRate);
			}
		}

		return MarkedFrames;
	}

	return TArray<FMovieSceneMarkedFrame>();
}

// Repair a copy first. A script-constructed struct can carry a range shape the accessors cannot read.
static FMovieSceneMarkedFrame GetRepairedMarkedFrameCopy(const FMovieSceneMarkedFrame& MarkedFrame)
{
	FMovieSceneMarkedFrame RepairedMarkedFrame = MarkedFrame;
	RepairedMarkedFrame.RepairRange();
	return RepairedMarkedFrame;
}

FFrameNumber UMovieSceneSequenceExtensions::GetMarkedFrameStartFrame(const FMovieSceneMarkedFrame& MarkedFrame)
{
	return GetRepairedMarkedFrameCopy(MarkedFrame).GetStartFrame();
}

FFrameNumber UMovieSceneSequenceExtensions::GetMarkedFrameEndFrame(const FMovieSceneMarkedFrame& MarkedFrame)
{
	return GetRepairedMarkedFrameCopy(MarkedFrame).GetEndFrame();
}

bool UMovieSceneSequenceExtensions::IsMarkedFrameRange(const FMovieSceneMarkedFrame& MarkedFrame)
{
	return GetRepairedMarkedFrameCopy(MarkedFrame).IsRange();
}

int32 UMovieSceneSequenceExtensions::AddMarkedFrameToSequence(UMovieSceneSequence* Sequence, const FMovieSceneMarkedFrame& InMarkedFrame, EMovieSceneTimeUnit TimeUnit)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call AddMarkedFrame on a null sequence"), ELogVerbosity::Error);
		return INDEX_NONE;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return INDEX_NONE;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (MovieScene)
	{
		MovieScene->Modify();

		FMovieSceneMarkedFrame MarkedFrame(InMarkedFrame);

		// Repair the copy so a script-constructed range shape (inverted or open bounds) cannot be
		// persisted into the movie scene. This also migrates the default struct legacy scripts fill
		// through the deprecated FrameNumber property, keeping their marks where they always landed.
		MarkedFrame.RepairRange();

		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			MarkedFrame.TransformFrames(MovieScene->GetDisplayRate(), MovieScene->GetTickResolution());
		}

		return MovieScene->AddMarkedFrame(MarkedFrame);
	}
	return INDEX_NONE;
}


int32 UMovieSceneSequenceExtensions::AddMarkedFrameRangeToSequence(UMovieSceneSequence* Sequence
	, FFrameNumber StartFrame
	, FFrameNumber EndFrame
	, EMovieSceneTimeUnit TimeUnit
	, const FString& Label)
{
	if (!GetAccessibleSequenceStructureMovieScene(Sequence, true, TEXT("sequence markers")))
	{
		return INDEX_NONE;
	}

	FMovieSceneMarkedFrame MarkedFrame(StartFrame, EndFrame);
	MarkedFrame.Label = Label;

	return AddMarkedFrameToSequence(Sequence, MarkedFrame, TimeUnit);
}

void UMovieSceneSequenceExtensions::SetMarkedFrameRange(UMovieSceneSequence* Sequence
	, int32 MarkIndex
	, FFrameNumber StartFrame
	, FFrameNumber EndFrame
	, EMovieSceneTimeUnit TimeUnit)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetMarkedFrameRange on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (MovieScene)
	{
		FMovieSceneMarkedFrame TransformedMarkedFrame(StartFrame, EndFrame);
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			TransformedMarkedFrame.TransformFrames(MovieScene->GetDisplayRate(), MovieScene->GetTickResolution());
		}

		if (MovieScene->GetMarkedFrames().IsValidIndex(MarkIndex))
		{
			MovieScene->Modify();
			MovieScene->SetMarkedFrame(MarkIndex, TransformedMarkedFrame.GetStartFrame(), TransformedMarkedFrame.GetEndFrame());
		}
	}
}

void UMovieSceneSequenceExtensions::SetMarkedFrameComment(UMovieSceneSequence* Sequence, int32 MarkIndex, const FString& Comment)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetMarkedFrameComment on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return;
	}

	UMovieScene* const MovieScene = Sequence->GetMovieScene();
	if (MovieScene && MovieScene->GetMarkedFrames().IsValidIndex(MarkIndex))
	{
#if WITH_EDITORONLY_DATA
		FMovieSceneMarkedFrame MarkedFrame = MovieScene->GetMarkedFrames()[MarkIndex];
		MarkedFrame.Comment = Comment;
		MovieScene->Modify();
		MovieScene->SetMarkedFrame(MarkIndex, MarkedFrame);
#endif
	}
}

void UMovieSceneSequenceExtensions::SetMarkedFrameColor(UMovieSceneSequence* Sequence, int32 MarkIndex, const FLinearColor& Color)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetMarkedFrameColor on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return;
	}

	UMovieScene* const MovieScene = Sequence->GetMovieScene();
	if (MovieScene && MovieScene->GetMarkedFrames().IsValidIndex(MarkIndex))
	{
#if WITH_EDITORONLY_DATA
		FMovieSceneMarkedFrame MarkedFrame = MovieScene->GetMarkedFrames()[MarkIndex];
		MarkedFrame.CustomColor = Color;
		MarkedFrame.bUseCustomColor = true;
		MovieScene->Modify();
		MovieScene->SetMarkedFrame(MarkIndex, MarkedFrame);
#endif
	}
}

void UMovieSceneSequenceExtensions::SetMarkedFrameInSequence(UMovieSceneSequence* Sequence
	, int32 InMarkIndex
	, FFrameNumber InFrameNumber
	, EMovieSceneTimeUnit TimeUnit)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetMarkedFrameInSequence on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (MovieScene)
	{
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			InFrameNumber = FFrameRate::TransformTime(InFrameNumber, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
		}

		// The old single-frame API meant "move the mark". Delegate to the deprecated core overload,
		// which translates a mark range rigidly to the new start instead of collapsing it to a
		// single frame. The translation delta must be computed after the conversion above, in tick space.
		if (MovieScene->GetMarkedFrames().IsValidIndex(InMarkIndex))
		{
			MovieScene->Modify();

			PRAGMA_DISABLE_DEPRECATION_WARNINGS
			MovieScene->SetMarkedFrame(InMarkIndex, InFrameNumber);
			PRAGMA_ENABLE_DEPRECATION_WARNINGS
		}
	}
}


void UMovieSceneSequenceExtensions::DeleteMarkedFrame(UMovieSceneSequence* Sequence, int32 DeleteIndex)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, true, TEXT("sequence markers"));
	if (MovieScene && MovieScene->GetMarkedFrames().IsValidIndex(DeleteIndex))
	{
		MovieScene->Modify();

		MovieScene->DeleteMarkedFrame(DeleteIndex);
	}
}

void UMovieSceneSequenceExtensions::DeleteMarkedFrames(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, true, TEXT("sequence markers"));
	if (MovieScene)
	{
		MovieScene->Modify();

		MovieScene->DeleteMarkedFrames();
	}
}

void UMovieSceneSequenceExtensions::SortMarkedFrames(UMovieSceneSequence* Sequence)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SortMarkedFrames on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (MovieScene)
	{
		return MovieScene->SortMarkedFrames();
	}
}

int32 UMovieSceneSequenceExtensions::FindMarkedFrameByLabel(UMovieSceneSequence* Sequence, const FString& InLabel)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, false, TEXT("sequence markers"));
	if (MovieScene)
	{
		return MovieScene->FindMarkedFrameByLabel(InLabel);
	}
	return INDEX_NONE;
}

int32 UMovieSceneSequenceExtensions::FindMarkedFrameByFrameNumberInSequence(UMovieSceneSequence* Sequence, FFrameNumber InFrameNumber, EMovieSceneTimeUnit TimeUnit)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call FindMarkedFrameByFrameNumber on a null sequence"), ELogVerbosity::Error);
		return INDEX_NONE;
	}

	if (!CheckSequenceAccess(Sequence, false))
	{
		return INDEX_NONE;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (MovieScene)
	{
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			InFrameNumber = FFrameRate::TransformTime(InFrameNumber, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
		}

		return MovieScene->FindMarkedFrameByFrameNumber(InFrameNumber);
	}
	return INDEX_NONE;
}

int32 UMovieSceneSequenceExtensions::FindSingleMarkedFrame(UMovieSceneSequence* Sequence, FFrameNumber InFrameNumber, EMovieSceneTimeUnit TimeUnit)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call FindSingleMarkedFrame on a null sequence"), ELogVerbosity::Error);
		return INDEX_NONE;
	}

	if (!CheckSequenceAccess(Sequence, false))
	{
		return INDEX_NONE;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (MovieScene)
	{
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			InFrameNumber = FFrameRate::TransformTime(InFrameNumber, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
		}

		return MovieScene->FindSingleMarkedFrame(InFrameNumber);
	}
	return INDEX_NONE;
}

int32 UMovieSceneSequenceExtensions::FindNextMarkedFrameInSequence(UMovieSceneSequence* Sequence, FFrameNumber InFrameNumber, bool bForward, EMovieSceneTimeUnit TimeUnit)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call FindNextMarkedFrame on a null sequence"), ELogVerbosity::Error);
		return INDEX_NONE;
	}

	if (!CheckSequenceAccess(Sequence, false))
	{
		return INDEX_NONE;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (MovieScene)
	{
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			InFrameNumber = FFrameRate::TransformTime(InFrameNumber, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
		}

		return MovieScene->FindNextMarkedFrame(InFrameNumber, bForward);
	}
	return INDEX_NONE;
}

void UMovieSceneSequenceExtensions::SetReadOnly(UMovieSceneSequence* Sequence, bool bInReadOnly)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetReadOnly on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAssetAccess(Sequence, true))
	{
		return;
	}

#if WITH_EDITORONLY_DATA
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (MovieScene)
	{
		MovieScene->SetReadOnly(bInReadOnly);
	}
#endif
}

bool UMovieSceneSequenceExtensions::IsReadOnly(UMovieSceneSequence* Sequence)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call IsReadOnly on a null sequence"), ELogVerbosity::Error);
		return false;
	}

	if (!CheckSequenceAssetAccess(Sequence, false))
	{
		return false;
	}

#if WITH_EDITORONLY_DATA
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (MovieScene)
	{

		return MovieScene->IsReadOnly();
	}
#endif

	return false;
}

void UMovieSceneSequenceExtensions::SetPlaybackRangeLocked(UMovieSceneSequence* Sequence, bool bInLocked)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, true, TEXT("playback range lock"));
	if (!MovieScene)
	{
		return;
	}
#if WITH_EDITORONLY_DATA
	if (MovieScene->IsPlaybackRangeLocked() != bInLocked)
	{
		MovieScene->Modify();
		MovieScene->SetPlaybackRangeLocked(bInLocked);
	}
#endif
}

bool UMovieSceneSequenceExtensions::IsPlaybackRangeLocked(UMovieSceneSequence* Sequence)
{
	UMovieScene* MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, false, TEXT("playback range lock"));
	if (!MovieScene)
	{
		return false;
	}
#if WITH_EDITORONLY_DATA
	return MovieScene->IsPlaybackRangeLocked();
#else
	return false;
#endif
}

FMovieSceneObjectBindingID UMovieSceneSequenceExtensions::FindBindingByTag(UMovieSceneSequence* Sequence, FName TagName)
{
	if (!GetAccessibleSequenceStructureMovieScene(Sequence, false, TEXT("binding tags")))
	{
		return FMovieSceneObjectBindingID();
	}
	if (TagName.IsNone())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Tag name is empty"));
		return FMovieSceneObjectBindingID();
	}

	// A missing tag is an expected result, so the lookup uses the tag map directly rather than the
	// sequence's warning-logging FindBindingByTag.
	const TArray<FMovieSceneObjectBindingID>& Bindings = Sequence->FindBindingsByTag(TagName);
	return Bindings.Num() > 0 ? Bindings[0] : FMovieSceneObjectBindingID();
}

TArray<FMovieSceneObjectBindingID> UMovieSceneSequenceExtensions::FindBindingsByTag(UMovieSceneSequence* Sequence, FName TagName)
{
	if (!GetAccessibleSequenceStructureMovieScene(Sequence, false, TEXT("binding tags")))
	{
		return {};
	}
	if (TagName.IsNone())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Tag name is empty"));
		return {};
	}
	return Sequence->FindBindingsByTag(TagName);
}

void UMovieSceneSequenceExtensions::SetMarkedFramesShownGlobally(UMovieSceneSequence* const Sequence, const bool bShow)
{
	using namespace UE::SequencerScripting;

	UMovieScene* const MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, true, TEXT("global mark visibility"));
	if (!MovieScene)
	{
		return;
	}

#if WITH_EDITORONLY_DATA
	if (MovieScene->GetGloballyShowMarkedFrames() != bShow)
	{
		MovieScene->Modify();
		MovieScene->SetGloballyShowMarkedFrames(bShow);
	}
#else
	RaiseScriptingChannelError(TEXT("Global mark visibility requires editor-only movie scene data"));
#endif
}

bool UMovieSceneSequenceExtensions::AreMarkedFramesShownGlobally(UMovieSceneSequence* const Sequence)
{
	using namespace UE::SequencerScripting;

	const UMovieScene* const MovieScene = GetAccessibleSequenceStructureMovieScene(Sequence, false, TEXT("global mark visibility"));
	if (!MovieScene)
	{
		return false;
	}

#if WITH_EDITORONLY_DATA
	return MovieScene->GetGloballyShowMarkedFrames();
#else
	RaiseScriptingChannelError(TEXT("Global mark visibility requires editor-only movie scene data"));
	return false;
#endif
}

void UMovieSceneSequenceExtensions::ClearMarkedFramesShownGlobally(UMovieSceneSequence* const Sequence)
{
	using namespace UE::SequencerScripting;

	if (!GetAccessibleSequenceStructureMovieScene(Sequence, false, TEXT("global mark visibility")))
	{
		return;
	}

#if WITH_EDITORONLY_DATA
	TArray<UMovieSceneSequence*> Sequences = { Sequence };

	UMovieSceneCompiledDataManager* const CompiledDataManager = UMovieSceneCompiledDataManager::GetPrecompiledData();
	const FMovieSceneCompiledDataID DataID = CompiledDataManager->Compile(Sequence);
	if (const FMovieSceneSequenceHierarchy* const Hierarchy = CompiledDataManager->FindHierarchy(DataID))
	{
		for (const TTuple<FMovieSceneSequenceID, FMovieSceneSubSequenceData>& Pair : Hierarchy->AllSubSequenceData())
		{
			UMovieSceneSequence* const SubSequence = Pair.Value.GetSequence();
			if (SubSequence && !Sequences.Contains(SubSequence))
			{
				Sequences.Add(SubSequence);
			}
		}
	}

	// Check the whole hierarchy before changing any of it. A sequence whose marks are already hidden is not written, so it only needs
	// to be visible. A hidden sequence, or a read-only one that still shows its marks, raises and leaves the hierarchy as it was.
	TArray<UMovieScene*> ShownMovieScenes;
	for (UMovieSceneSequence* const HierarchySequence : Sequences)
	{
		FString Error;
		if (!IsObjectAccessibleForScripting(HierarchySequence, false, Error))
		{
			RaiseScriptingChannelError(FString::Printf(TEXT("%s: %s"), *HierarchySequence->GetPathName(), *Error));
			return;
		}

		UMovieScene* const MovieScene = HierarchySequence->GetMovieScene();
		if (MovieScene && MovieScene->GetGloballyShowMarkedFrames())
		{
			if (!IsObjectAccessibleForScripting(HierarchySequence, true, Error))
			{
				RaiseScriptingChannelError(FString::Printf(TEXT("%s: %s"), *HierarchySequence->GetPathName(), *Error));
				return;
			}

			ShownMovieScenes.Add(MovieScene);
		}
	}

	for (UMovieScene* const ShownMovieScene : ShownMovieScenes)
	{
		ShownMovieScene->Modify();
		ShownMovieScene->SetGloballyShowMarkedFrames(false);
	}
#else
	RaiseScriptingChannelError(TEXT("Global mark visibility requires editor-only movie scene data"));
#endif
}

void UMovieSceneSequenceExtensions::SetMarkedFramesLocked(UMovieSceneSequence* Sequence, bool bInLocked)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetMarkedFramesLocked on a null sequence"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSequenceAccess(Sequence, true))
	{
		return;
	}

#if WITH_EDITORONLY_DATA
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (MovieScene)
	{
		MovieScene->SetMarkedFramesLocked(bInLocked);
	}
#endif
}

bool UMovieSceneSequenceExtensions::AreMarkedFramesLocked(UMovieSceneSequence* Sequence)
{
	if (!Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call AreMarkedFramesLocked on a null sequence"), ELogVerbosity::Error);
		return false;
	}

	if (!CheckSequenceAccess(Sequence, false))
	{
		return false;
	}

#if WITH_EDITORONLY_DATA
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (MovieScene)
	{

		return MovieScene->AreMarkedFramesLocked();
	}
#endif

	return false;
}

TArray<EMovieSceneSequenceFlags> UMovieSceneSequenceExtensions::GetSequenceFlags(UMovieSceneSequence* Sequence)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Sequence, false, TEXT("Cannot call GetSequenceFlags on a null sequence")))
	{
		return {};
	}

	const UEnum* FlagsEnum = StaticEnum<EMovieSceneSequenceFlags>();
	const EMovieSceneSequenceFlags SequenceFlags = Sequence->GetFlags();
	TArray<EMovieSceneSequenceFlags> Result;
	for (uint32 Bit = 1; Bit <= MAX_uint8; Bit <<= 1)
	{
		const EMovieSceneSequenceFlags Flag = static_cast<EMovieSceneSequenceFlags>(Bit);
		if (EnumHasAnyFlags(SequenceFlags, Flag) && FlagsEnum->IsValidEnumValue(Bit))
		{
			Result.Add(Flag);
		}
	}
	return Result;
}

void UMovieSceneSequenceExtensions::SetSequenceFlag(UMovieSceneSequence* Sequence, EMovieSceneSequenceFlags Flag, bool bEnabled)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Sequence, true, TEXT("Cannot call SetSequenceFlag on a null sequence")))
	{
		return;
	}
	const uint8 FlagValue = static_cast<uint8>(Flag);
	if (FlagValue == 0 || !FMath::IsPowerOfTwo(FlagValue) || !StaticEnum<EMovieSceneSequenceFlags>()->IsValidEnumValue(FlagValue))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Flag must be a single sequence flag"));
		return;
	}

	EMovieSceneSequenceFlags NewFlags = Sequence->GetFlags();
	if (bEnabled)
	{
		EnumAddFlags(NewFlags, Flag);
	}
	else
	{
		EnumRemoveFlags(NewFlags, Flag);
	}
	if (NewFlags != Sequence->GetFlags())
	{
		Sequence->Modify();
		Sequence->SetSequenceFlags(NewFlags);
	}
}
