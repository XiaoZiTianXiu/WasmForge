// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneMediaTrack.h"

#include "AsyncFunctionResult/AsyncFunctionResultFloat.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "IMediaClock.h"
#include "IMediaClockSink.h"
#include "IMediaModule.h"
#include "MediaPlayer.h"
#include "MediaPlaylist.h"
#include "MediaSource.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneMediaSection.h"
#include "MovieSceneMediaTemplate.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#if WITH_EDITOR
#include "ScopedTransaction.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneMediaTrack)


#define LOCTEXT_NAMESPACE "MovieSceneMediaTrack"

#if WITH_EDITOR

/**
 * Media clock sink for media track.
 */
class FMovieSceneMediaTrackClockSink
	: public IMediaClockSink
{
public:

	FMovieSceneMediaTrackClockSink(UMovieSceneMediaTrack* InOwner)
		: Owner(InOwner)
	{ }

	virtual ~FMovieSceneMediaTrackClockSink() { }

	virtual void TickOutput(FTimespan DeltaTime, FTimespan Timecode) override
	{
		if (UMovieSceneMediaTrack* OwnerPtr = Owner.Get())
		{
			Owner->TickOutput();
		}
	}

	/**
	 * Call this when the owner is destroyed.
	 */
	void OwnerDestroyed()
	{
		Owner.Reset();
	}

private:

	TWeakObjectPtr<UMovieSceneMediaTrack> Owner;
};

#endif // WITH_EDITOR

/* UMovieSceneMediaTrack interface
 *****************************************************************************/

UMovieSceneMediaTrack::UMovieSceneMediaTrack(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	EvalOptions.bCanEvaluateNearestSection = false;
	EvalOptions.bEvalNearestSection = false;
	EvalOptions.bEvaluateInPreroll = true;
	EvalOptions.bEvaluateInPostroll = true;

	SupportedBlendTypes.Add(EMovieSceneBlendType::Absolute);

#if WITH_EDITORONLY_DATA
	TrackTint = FColor(0, 0, 0, 200);
	bSupportsDefaultSections = false;
#endif
}


/* UMovieSceneMediaTrack interface
 *****************************************************************************/

UMovieSceneSection* UMovieSceneMediaTrack::AddNewMediaSourceOnRow(UMediaSource& MediaSource, FFrameNumber Time, int32 RowIndex)
{
	UMovieSceneMediaSection* NewSection = AddNewSectionOnRow(Time, RowIndex);
	NewSection->SetMediaSource(&MediaSource);
	StartGetDuration(&MediaSource, NewSection);
	return NewSection;
}


UMovieSceneSection* UMovieSceneMediaTrack::AddNewMediaSourceProxyOnRow(UMediaSource* MediaSource, const FMovieSceneObjectBindingID& ObjectBinding, int32 MediaSourceProxyIndex, FFrameNumber Time, int32 RowIndex)
{
	UMovieSceneMediaSection* NewSection = AddNewSectionOnRow(Time, RowIndex);
	NewSection->SetMediaSourceProxy(ObjectBinding, MediaSourceProxyIndex);
	StartGetDuration(MediaSource, NewSection);
	return NewSection;
}


UMovieSceneMediaSection* UMovieSceneMediaTrack::AddNewSectionOnRow(FFrameNumber Time, int32 RowIndex)
{
	const float DefaultMediaSectionDuration = 1.0f;
	FFrameRate TickResolution = GetTypedOuter<UMovieScene>()->GetTickResolution();
	FFrameTime DurationToUse  = DefaultMediaSectionDuration * TickResolution;

	// add the section
	UMovieSceneMediaSection* NewSection = NewObject<UMovieSceneMediaSection>(this, NAME_None, RF_Transactional);

	NewSection->InitialPlacementOnRow(MediaSections, Time, DurationToUse.FrameNumber.Value, RowIndex);

	UMovieSceneTrack::AddSection(*NewSection);

	return NewSection;
}

void UMovieSceneMediaTrack::TickOutput()
{
#if WITH_EDITOR
	// Completing a result runs script callbacks, which may add sections or edit the sequence.
	// They run last, outside the transaction and the loop over NewSections.
	TArray<FPendingDuration> CompletedSections;

	{
		const FScopedTransaction Transaction(NSLOCTEXT("Sequencer", "MediaSectionDuration_Transaction", "Set Media Section Duration"));

		// Loop over all new sections.
		for (int32 Index = 0; Index < NewSections.Num();)
		{
			// Try and get the duration.
			if (GetDuration(NewSections[Index]))
			{
				CompletedSections.Add(MoveTemp(NewSections[Index]));
				NewSections.RemoveAtSwap(Index);
			}
			else
			{
				++Index;
			}
		}
	}

	if (NewSections.Num() == 0)
	{
		if (ClockSink.IsValid())
		{
			IMediaModule* MediaModule = FModuleManager::GetModulePtr<IMediaModule>("Media");
			if (MediaModule != nullptr)
			{
				MediaModule->GetClock().RemoveSink(ClockSink.ToSharedRef());
			}
		}
	}

	for (const FPendingDuration& Completed : CompletedSections)
	{
		if (UAsyncFunctionResultFloat* Result = Completed.Result.Get())
		{
			if (Completed.Error.IsEmpty())
			{
				Result->SetValue(Completed.DurationSeconds);
			}
			else
			{
				Result->SetError(Completed.Error);
			}
		}
	}
#endif // WITH_EDITOR
}


/* UMovieSceneTrack interface
 *****************************************************************************/

void UMovieSceneMediaTrack::AddSection(UMovieSceneSection& Section)
{
	MediaSections.Add(&Section);
	UpdateSectionTextureIndices();
}


bool UMovieSceneMediaTrack::SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const
{
	return SectionClass == UMovieSceneMediaSection::StaticClass();
}


UMovieSceneSection* UMovieSceneMediaTrack::CreateNewSection()
{
	return NewObject<UMovieSceneMediaSection>(this, NAME_None, RF_Transactional);
}


const TArray<UMovieSceneSection*>& UMovieSceneMediaTrack::GetAllSections() const
{
	return MediaSections;
}


bool UMovieSceneMediaTrack::HasSection(const UMovieSceneSection& Section) const
{
	return MediaSections.Contains(&Section);
}


bool UMovieSceneMediaTrack::IsEmpty() const
{
	return MediaSections.Num() == 0;
}


void UMovieSceneMediaTrack::RemoveSection(UMovieSceneSection& Section)
{
	MediaSections.Remove(&Section);
	UpdateSectionTextureIndices();
}

void UMovieSceneMediaTrack::RemoveSectionAt(int32 SectionIndex)
{
	MediaSections.RemoveAt(SectionIndex);
	UpdateSectionTextureIndices();
}

#if WITH_EDITOR

void UMovieSceneMediaTrack::BeginDestroy()
{
	// Completing a result runs script callbacks, which must not happen during garbage collection.
	TArray<TWeakObjectPtr<UAsyncFunctionResultFloat>> PendingResults;
	for (const FPendingDuration& Pending : NewSections)
	{
		if (Pending.Result.IsValid())
		{
			PendingResults.Add(Pending.Result.Get());
		}
	}
	NewSections.Empty();
	if (!PendingResults.IsEmpty())
	{
		FTSTicker::GetCoreTicker().AddTicker(TEXT("MovieSceneMediaTrackPendingDurations"), 0.0f,
			[PendingResults = MoveTemp(PendingResults)](float) -> bool
			{
				for (const TWeakObjectPtr<UAsyncFunctionResultFloat>& WeakResult : PendingResults)
				{
					if (UAsyncFunctionResultFloat* Result = WeakResult.Get())
					{
						Result->SetError(TEXT("The media track was destroyed before the media duration was known."));
					}
				}
				return false;
			});
	}

	if (ClockSink.IsValid())
	{
		// Tell sink we are done.
		ClockSink->OwnerDestroyed();

		IMediaModule* MediaModule = FModuleManager::GetModulePtr<IMediaModule>("Media");
		if (MediaModule != nullptr)
		{
			MediaModule->GetClock().RemoveSink(ClockSink.ToSharedRef());
		}

		ClockSink.Reset();
	}

	Super::BeginDestroy();
}

EMovieSceneSectionMovedResult UMovieSceneMediaTrack::OnSectionMoved(UMovieSceneSection& InSection, const FMovieSceneSectionMovedParams& Params)
{
	UpdateSectionTextureIndices();
	return EMovieSceneSectionMovedResult::None;
}

#endif // WITH_EDITOR

FMovieSceneEvalTemplatePtr UMovieSceneMediaTrack::CreateTemplateForSection(const UMovieSceneSection& InSection) const
{
	return FMovieSceneMediaSectionTemplate(*CastChecked<const UMovieSceneMediaSection>(&InSection), *this);
}

void UMovieSceneMediaTrack::UpdateSectionTextureIndices()
{
#if WITH_EDITOR
	// Do we have an object binding?
	const UMovieScene* MovieScene = Cast<UMovieScene>(GetOuter());
	if (MovieScene != nullptr)
	{
		const TArray<FMovieSceneBinding>& Bindings = MovieScene->GetBindings();
		for (const FMovieSceneBinding& Binding : Bindings)
		{
			bool bIsThisMyBinding = false;
			const TArray<UMovieSceneTrack*>& Tracks = Binding.GetTracks();
			for (UMovieSceneTrack* Track : Tracks)
			{
				if ((Track != nullptr) && (Track == this))
				{
					bIsThisMyBinding = true;
					break;
				}
			}

			if (bIsThisMyBinding)
			{
				// Get all sections.
				TArray<UMovieSceneMediaSection*> AllSections;
				for (UMovieSceneTrack* Track : Tracks)
				{
					if (Track != nullptr)
					{
						const TArray<UMovieSceneSection*>& Sections = Track->GetAllSections();
						for (UMovieSceneSection* Section : Sections)
						{
							UMovieSceneMediaSection* MediaSection = Cast<UMovieSceneMediaSection>(Section);
							if (MediaSection != nullptr)
							{
								AllSections.Add(MediaSection);
							}
						}
					}
				}

				// Set up indices from earliest section to latest.
				AllSections.Sort([](UMovieSceneMediaSection& A, UMovieSceneMediaSection& B)
				{ return A.GetRange().GetLowerBoundValue() < B.GetRange().GetLowerBoundValue(); });

				int32 CurrentTextureIndex = 0;
				TSet<int32> AllocatedTextures;
				TArray<UMovieSceneMediaSection*>ActiveSections;

				for (UMovieSceneMediaSection* Section : AllSections)
				{
					TRange <FFrameNumber> Range = Section->GetRange();
					FFrameNumber RangeStart = Range.GetLowerBoundValue();

					// Remove expired sections.
					for (int32 Index = 0; Index < ActiveSections.Num();)
					{
						UMovieSceneMediaSection* ActiveSection = ActiveSections[Index];
						if (ActiveSection->GetRange().GetUpperBoundValue() <= RangeStart)
						{
							if (CurrentTextureIndex > ActiveSection->TextureIndex)
							{
								CurrentTextureIndex = ActiveSection->TextureIndex;
							}
							AllocatedTextures.Remove(ActiveSection->TextureIndex);
							ActiveSections.RemoveAtSwap(Index);
						}
						else
						{
							Index++;
						}
					}
					
					// Set up our section.
					Section->TextureIndex = CurrentTextureIndex;
					AllocatedTextures.Add(CurrentTextureIndex);
					ActiveSections.Add(Section);

					// Get the next texture index to use.
					while (true)
					{
						CurrentTextureIndex++;
						if (AllocatedTextures.Contains(CurrentTextureIndex) == false)
						{
							break;
						}
					}
				}
				break;
			}
		}
	}
#endif // WITH_EDITOR
}

#if WITH_EDITOR

bool UMovieSceneMediaTrack::StartGetDuration(UMediaSource* MediaSource, UMovieSceneSection* Section, UAsyncFunctionResultFloat* Result)
{
	if (Section == nullptr || !IsSectionInMovieScene(*Section))
	{
		return false;
	}

	// Create media player.
	TStrongObjectPtr<UMediaPlayer> MediaPlayer = TStrongObjectPtr<UMediaPlayer>(
		NewObject<UMediaPlayer>(GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(),
				UMediaPlayer::StaticClass())));

	// Open the media.
	MediaPlayer->PlayOnOpen = false;
	FMediaPlayerOptions PlayerOptions;
	PlayerOptions.SetAllAsOptional();
	PlayerOptions.InternalCustomOptions.Emplace(MediaPlayerOptionValues::ParseTimecodeInfo(), FVariant());
	
	const bool bIsOpening = MediaPlayer->OpenSourceWithOptions(MediaSource, PlayerOptions);
	if (bIsOpening)
	{
		// An earlier probe for this section must not overwrite the size this one sets.
		// Its result errors on the next tick rather than running script callbacks from here.
		for (FPendingDuration& Pending : NewSections)
		{
			if (Pending.Section.Get() == Section && Pending.Error.IsEmpty())
			{
				Pending.Error = TEXT("Superseded by a later request to size the same section.");
			}
		}

		NewSections.Add({ MediaPlayer, Section, TStrongObjectPtr<UAsyncFunctionResultFloat>(Result) });
	}

	// Start the clock sink so we can tick.
	IMediaModule* MediaModule = FModuleManager::LoadModulePtr<IMediaModule>("Media");
	if (MediaModule != nullptr)
	{
		if (ClockSink.IsValid() == false)
		{
			ClockSink = MakeShared<FMovieSceneMediaTrackClockSink, ESPMode::ThreadSafe>(this);
		}
		MediaModule->GetClock().AddSink(ClockSink.ToSharedRef());
	}

	return bIsOpening;
}

namespace UE::MovieSceneMediaTrack::Private
{
	/** How long a scripted request waits for the media to report a duration. */
	constexpr double ScriptedDurationTimeoutSeconds = 60.0;

	/** How long a player may report that it is closed before its open is considered failed. */
	constexpr double OpenGraceSeconds = 5.0;

	FString GetTimecodeStringFromMediaPlayer(const UMediaPlayer* InMediaPlayer)
	{
		if (UMediaPlaylist* Playlist = InMediaPlayer->GetPlaylist())
		{
			if (const UMediaSource* MediaSource = Playlist->Get(InMediaPlayer->GetPlaylistIndex()))
			{
				return MediaSource->GetMediaOption(UMediaPlayer::MediaInfoNameStartTimecodeValue.Resolve(), FString());
			}
		}
		return FString();
	}
}

bool UMovieSceneMediaTrack::IsSectionInMovieScene(const UMovieSceneSection& Section) const
{
	const UMovieScene* MovieScene = GetTypedOuter<UMovieScene>();
	FGuid BindingGuid;
	return (MovieScene != nullptr)
		&& HasSection(Section)
		&& (MovieScene->ContainsTrack(*this) || MovieScene->FindTrackBinding(*this, BindingGuid));
}

bool UMovieSceneMediaTrack::GetDuration(FPendingDuration& Pending)
{
	const TStrongObjectPtr<UMediaPlayer>& MediaPlayer = Pending.MediaPlayer;
	TWeakObjectPtr<UMovieSceneSection>& NewSection = Pending.Section;

	if (!Pending.Error.IsEmpty())
	{
		return true;
	}

	// Count from the first check rather than the request, so a game thread blocked after the request does not use up the player's time.
	const double CurrentTimeSeconds = FPlatformTime::Seconds();
	if (Pending.FirstCheckTimeSeconds < 0.0)
	{
		Pending.FirstCheckTimeSeconds = CurrentTimeSeconds;
	}
	const double PendingTimeSeconds = CurrentTimeSeconds - Pending.FirstCheckTimeSeconds;

	// Only a script waits on the result; the editor keeps waiting as long as the track lives.
	if (const UAsyncFunctionResultFloat* Result = Pending.Result.Get())
	{
		if (Result->IsCanceled())
		{
			Pending.Error = TEXT("Canceled before the media duration was known.");
			return true;
		}
		if (PendingTimeSeconds > UE::MovieSceneMediaTrack::Private::ScriptedDurationTimeoutSeconds)
		{
			Pending.Error = FString::Printf(TEXT("The media '%s' did not report a duration within %.0f seconds."),
				MediaPlayer.IsValid() ? *MediaPlayer->GetUrl() : TEXT(""), UE::MovieSceneMediaTrack::Private::ScriptedDurationTimeoutSeconds);
			return true;
		}
	}

	// Check everything is ok.
	if ((MediaPlayer.IsValid() == false) || (MediaPlayer->HasError()))
	{
		Pending.Error = FString::Printf(TEXT("The media '%s' failed before reporting a duration."), MediaPlayer.IsValid() ? *MediaPlayer->GetUrl() : TEXT(""));
		return true;
	}

	if (MediaPlayer->IsClosed())
	{
		// Some players like Electra report that they are closed for a few frames after the open call.
		if (!Pending.bHasPlayerOpened && (PendingTimeSeconds < UE::MovieSceneMediaTrack::Private::OpenGraceSeconds))
		{
			return false;
		}
		Pending.Error = FString::Printf(TEXT("The media '%s' closed before reporting a duration."), *MediaPlayer->GetUrl());
		return true;
	}
	Pending.bHasPlayerOpened = true;

	if ((NewSection.IsValid() == false) || (IsSectionInMovieScene(*NewSection) == false) || (NewSection->HasStartFrame() == false))
	{
		Pending.Error = TEXT("The section was destroyed, removed from the sequence or lost its start frame before the media duration was known.");
		return true;
	}

	// Get the duration.
	const FTimespan Duration = MediaPlayer->GetDuration();
	if (Duration == 0)
	{
		return false;
	}

	// Once it is non zero, then set the length of the section, if it fits (live streams report an unbounded duration).
	const FFrameRate TickResolution = GetTypedOuter<UMovieScene>()->GetTickResolution();
	const FFrameNumber StartFrame = NewSection->GetInclusiveStartFrame();
	const double DurationFrames = (Duration.GetTotalSeconds() * TickResolution.Numerator) / TickResolution.Denominator;
	const double EndFrameValue = FMath::FloorToDouble(static_cast<double>(StartFrame.Value) + DurationFrames);
	if ((Duration < FTimespan::Zero()) || (Duration == FTimespan::MaxValue()) || (EndFrameValue > static_cast<double>(TNumericLimits<int32>::Max())))
	{
		Pending.Error = FString::Printf(TEXT("The media '%s' has no finite duration that fits in the sequence."), *MediaPlayer->GetUrl());
		return true;
	}
	const FFrameNumber EndFrame(static_cast<int32>(EndFrameValue));
	NewSection->SetEndFrame(TRangeBound<FFrameNumber>::Exclusive(EndFrame));
	if (!NewSection->HasEndFrame() || NewSection->GetExclusiveEndFrame() != EndFrame)
	{
		Pending.Error = TEXT("The section's end frame could not be set: the section is locked or read-only.");
		return true;
	}

	// Timecode from the source. Either player's meta data or media source.
	using namespace UE::MovieSceneMediaTrack::Private;
	const FVariant Value = MediaPlayer->GetMediaInfo(UMediaPlayer::MediaInfoNameStartTimecodeValue.Resolve());
	const FString TimecodeString = Value.IsEmpty() ? GetTimecodeStringFromMediaPlayer(MediaPlayer.Get()) : Value.GetValue<FString>();  
	if (!TimecodeString.IsEmpty())
	{
		const TOptional<FTimecode> Timecode = FTimecode::ParseTimecode(*TimecodeString);
		if (Timecode.IsSet())
		{
			NewSection->TimecodeSource = FMovieSceneTimecodeSource(Timecode.GetValue());
		}
	}

	Pending.DurationSeconds = Duration.GetTotalSeconds();
	return true;
}

#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE

