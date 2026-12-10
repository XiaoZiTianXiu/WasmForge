// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "Containers/UnrealString.h"
#include "Decorations/IMovieSceneSectionProviderDecoration.h"
#include "Evaluation/MovieSceneSequenceTransform.h"
#include "Evaluation/MovieSceneTimeTransform.h"
#include "Kismet/KismetSystemLibrary.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneTrack.h"
#include "Animation/AnimSequenceBase.h"
#include "SequencerScriptingAccess.h"
#include "SequencerScriptingFrameConversion.h"
#include "KeysAndChannels/MovieSceneScriptingBool.h"
#include "KeysAndChannels/MovieSceneScriptingCameraShakeSourceTrigger.h"
#include "KeysAndChannels/MovieSceneScriptingByte.h"
#include "KeysAndChannels/MovieSceneScriptingInteger.h"
#include "KeysAndChannels/MovieSceneScriptingFloat.h"
#include "KeysAndChannels/MovieSceneScriptingDouble.h"
#include "KeysAndChannels/MovieSceneScriptingString.h"
#include "KeysAndChannels/MovieSceneScriptingText.h"
#include "KeysAndChannels/MovieSceneScriptingEvent.h"
#include "KeysAndChannels/MovieSceneScriptingActorReference.h"
#include "KeysAndChannels/MovieSceneScriptingObjectPath.h"
#include "KeysAndChannels/MovieSceneScriptingParticle.h"
#include "KeysAndChannels/MovieSceneScriptingAudioTrigger.h"
#include "Math/Range.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "Misc/QualifiedFrameTime.h"
#include "MovieSceneTrack.h"
#include "Sections/MovieSceneSubSection.h"
#include "Channels/MovieSceneTimeWarpChannel.h"
#include "Sections/MovieSceneCameraCutSection.h"
#include "MovieSceneBindingProxy.h"
#include "ExtensionLibraries/MovieSceneSequenceExtensions.h"
#include "Sections/MovieSceneSkeletalAnimationSection.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneCinematicShotSection.h"
#include "Tracks/MovieSceneCommonAnimationTrack.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "MovieSceneCommonHelpers.h"
#include "Trace/Trace.inl"
#include "UObject/Package.h" // IWYU pragma: keep
#include "UObject/Stack.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetData.h"
#include "AssetScriptingUtils.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneSectionExtensions)

namespace
{
	/** Access check for an already null-checked section: the owning asset must be visible and, when bRequireWritable is set, writable and unlocked. */
	bool CheckSectionAccess(const UMovieSceneSection* Section, bool bRequireWritable)
	{
		return UE::SequencerScripting::CheckObjectAccessForScripting(Section, bRequireWritable, TEXT("A live section is required"));
	}

	UMovieScene* GetAccessibleSectionMovieScene(UMovieSceneSection* Section, bool bRequireWritable, const TCHAR* NullMessage)
	{
		if (!UE::SequencerScripting::CheckObjectAccessForScripting(Section, bRequireWritable, NullMessage))
		{
			return nullptr;
		}

		UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
		if (!MovieScene)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Section does not belong to a movie scene"));
			return nullptr;
		}
		return MovieScene;
	}
}

void UMovieSceneSectionExtensions::SetCameraCutBinding(UMovieSceneCameraCutSection* Section, const FMovieSceneBindingProxy& CameraBinding, UMovieSceneSequence* RootSequence)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Section, true, TEXT("A camera cut section is required")))
	{
		return;
	}
	UMovieSceneSequence* Destination = Section->GetTypedOuter<UMovieSceneSequence>();
	UMovieSceneSequence* Source = CameraBinding.Sequence.Get();
	if (!Destination || !Source || !Source->GetMovieScene() || !Source->GetMovieScene()->FindBinding(CameraBinding.BindingID))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The camera binding and section must belong to valid sequences"));
		return;
	}
	FString Error;
	if (!UE::SequencerScripting::IsAssetAccessibleForScripting(Source, false, Error))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(Error);
		return;
	}
	if (Source != Destination && !RootSequence)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A root sequence is required for a cross-sequence camera binding"));
		return;
	}
	if (RootSequence && !UE::SequencerScripting::IsAssetAccessibleForScripting(RootSequence, false, Error))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(Error);
		return;
	}
	const FMovieSceneObjectBindingID BindingID = Source == Destination
		? UMovieSceneSequenceExtensions::GetBindingID(Destination, CameraBinding)
		: UMovieSceneSequenceExtensions::GetPortableBindingID(RootSequence, Destination, CameraBinding);
	if (!BindingID.IsValid())
	{
		// Both resolvers raise their own error before returning an invalid ID.
		return;
	}

	Section->Modify();
	Section->SetCameraBindingID(BindingID);
}

bool UMovieSceneSectionExtensions::HasStartFrame(UMovieSceneSection* Section)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Section, false, TEXT("Cannot call HasStartFrame on a null section")))
	{
		return false;
	}

	return Section->HasStartFrame();
}

int32 UMovieSceneSectionExtensions::GetStartFrame(UMovieSceneSection* Section)
{
	UMovieScene* MovieScene = GetAccessibleSectionMovieScene(Section, false, TEXT("Cannot call GetStartFrame on a null section"));
	if (!MovieScene)
	{
		return -1;
	}

	if (!Section->HasStartFrame())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Section does not have a start frame"));
		return -1;
	}

	FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	return ConvertFrameTime(UE::MovieScene::DiscreteInclusiveLower(Section->GetRange()), MovieScene->GetTickResolution(), DisplayRate).FloorToFrame().Value;
}

float UMovieSceneSectionExtensions::GetStartFrameSeconds(UMovieSceneSection* Section)
{
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetStartFrameSeconds on a null section"), ELogVerbosity::Error);
		return -1.f;
	}

	if (!CheckSectionAccess(Section, false))
	{
		return -1.f;
	}

	if (!Section->HasStartFrame())
	{
		FFrame::KismetExecutionMessage(TEXT("Section does not have a start frame"), ELogVerbosity::Error);
		return -1.f;
	}

	UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
	if (MovieScene)
	{
		FFrameRate DisplayRate = MovieScene->GetDisplayRate();
		return DisplayRate.AsSeconds(ConvertFrameTime(UE::MovieScene::DiscreteInclusiveLower(Section->GetRange()), MovieScene->GetTickResolution(), DisplayRate));
	}

	return -1.f;
}

bool UMovieSceneSectionExtensions::HasEndFrame(UMovieSceneSection* Section)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Section, false, TEXT("Cannot call HasEndFrame on a null section")))
	{
		return false;
	}

	return Section->HasEndFrame();
}

int32 UMovieSceneSectionExtensions::GetEndFrame(UMovieSceneSection* Section)
{
	UMovieScene* MovieScene = GetAccessibleSectionMovieScene(Section, false, TEXT("Cannot call GetEndFrame on a null section"));
	if (!MovieScene)
	{
		return -1;
	}

	if (!Section->HasEndFrame())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Section does not have an end frame"));
		return -1;
	}

	FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	return ConvertFrameTime(UE::MovieScene::DiscreteExclusiveUpper(Section->GetRange()), MovieScene->GetTickResolution(), DisplayRate).FloorToFrame().Value;
}

float UMovieSceneSectionExtensions::GetEndFrameSeconds(UMovieSceneSection* Section)
{
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetEndFrameSeconds on a null section"), ELogVerbosity::Error);
		return -1.f;
	}

	if (!CheckSectionAccess(Section, false))
	{
		return -1.f;
	}

	if (!Section->HasEndFrame())
	{
		FFrame::KismetExecutionMessage(TEXT("Section does not have an end frame"), ELogVerbosity::Error);
		return -1.f;
	}

	UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
	if (MovieScene)
	{
		FFrameRate DisplayRate = MovieScene->GetDisplayRate();
		return DisplayRate.AsSeconds(ConvertFrameTime(UE::MovieScene::DiscreteExclusiveUpper(Section->GetRange()), MovieScene->GetTickResolution(), DisplayRate));
	}

	return -1.f;
}

bool UMovieSceneSectionExtensions::GetAutoSizeHasStartFrame(UMovieSceneSection* Section)
{
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetAutoSizeHasStartFrame on a null section"), ELogVerbosity::Error);
		return false;
	}

	if (!CheckSectionAccess(Section, false))
	{
		return false;
	}

	TOptional<TRange<FFrameNumber>> AutoSizeRange = Section->GetAutoSizeRange();
	return AutoSizeRange.IsSet() && AutoSizeRange->GetLowerBound().IsClosed();
}

int32 UMovieSceneSectionExtensions::GetAutoSizeStartFrame(UMovieSceneSection* Section)
{
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetAutoSizeStartFrame on a null section"), ELogVerbosity::Error);
		return -1;
	}

	if (!CheckSectionAccess(Section, false))
	{
		return -1;
	}

	TOptional<TRange<FFrameNumber>> AutoSizeRange = Section->GetAutoSizeRange();
	if (!AutoSizeRange.IsSet() || AutoSizeRange->GetLowerBound().IsOpen())
	{
		FFrame::KismetExecutionMessage(TEXT("Section does not have an AutoSize start frame"), ELogVerbosity::Error);
		return -1;
	}

	UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
	if (MovieScene)
	{
		FFrameRate DisplayRate = MovieScene->GetDisplayRate();
		return ConvertFrameTime(UE::MovieScene::DiscreteInclusiveLower(AutoSizeRange.GetValue()), MovieScene->GetTickResolution(), DisplayRate).FloorToFrame().Value;
	}

	return -1;
}

float UMovieSceneSectionExtensions::GetAutoSizeStartFrameSeconds(UMovieSceneSection* Section)
{
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetAutoSizeStartFrameSeconds on a null section"), ELogVerbosity::Error);
		return -1.f;
	}

	if (!CheckSectionAccess(Section, false))
	{
		return -1.f;
	}

	TOptional<TRange<FFrameNumber>> AutoSizeRange = Section->GetAutoSizeRange();
	if (!AutoSizeRange.IsSet() || AutoSizeRange->GetLowerBound().IsOpen())
	{
		FFrame::KismetExecutionMessage(TEXT("Section does not have an AutoSize start frame"), ELogVerbosity::Error);
		return -1.f;
	}

	UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
	if (MovieScene)
	{
		FFrameRate DisplayRate = MovieScene->GetDisplayRate();
		return DisplayRate.AsSeconds(ConvertFrameTime(UE::MovieScene::DiscreteInclusiveLower(AutoSizeRange.GetValue()), MovieScene->GetTickResolution(), DisplayRate));
	}

	return -1.f;
}

bool UMovieSceneSectionExtensions::GetAutoSizeHasEndFrame(UMovieSceneSection* Section)
{
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetAutoSizeHasEndFrame on a null section"), ELogVerbosity::Error);
		return false;
	}

	if (!CheckSectionAccess(Section, false))
	{
		return false;
	}

	TOptional<TRange<FFrameNumber>> AutoSizeRange = Section->GetAutoSizeRange();
	return AutoSizeRange.IsSet() && AutoSizeRange->GetUpperBound().IsClosed();
}

int32 UMovieSceneSectionExtensions::GetAutoSizeEndFrame(UMovieSceneSection* Section)
{
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetAutoSizeEndFrame on a null section"), ELogVerbosity::Error);
		return -1;
	}

	if (!CheckSectionAccess(Section, false))
	{
		return -1;
	}

	TOptional<TRange<FFrameNumber>> AutoSizeRange = Section->GetAutoSizeRange();
	if (!AutoSizeRange.IsSet() || AutoSizeRange->GetUpperBound().IsOpen())
	{
		FFrame::KismetExecutionMessage(TEXT("Section does not have an AutoSize end frame"), ELogVerbosity::Error);
		return -1;
	}

	UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
	if (MovieScene)
	{
		FFrameRate DisplayRate = MovieScene->GetDisplayRate();
		return ConvertFrameTime(UE::MovieScene::DiscreteExclusiveUpper(AutoSizeRange.GetValue()), MovieScene->GetTickResolution(), DisplayRate).FloorToFrame().Value;
	}

	return -1;
}

float UMovieSceneSectionExtensions::GetAutoSizeEndFrameSeconds(UMovieSceneSection* Section)
{
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call GetAutoSizeEndFrameSeconds on a null section"), ELogVerbosity::Error);
		return -1.f;
	}

	if (!CheckSectionAccess(Section, false))
	{
		return -1.f;
	}

	TOptional<TRange<FFrameNumber>> AutoSizeRange = Section->GetAutoSizeRange();
	if (!AutoSizeRange.IsSet() || AutoSizeRange->GetUpperBound().IsOpen())
	{
		FFrame::KismetExecutionMessage(TEXT("Section does not have an AutoSize end frame"), ELogVerbosity::Error);
		return -1.f;
	}

	UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
	if (MovieScene)
	{
		FFrameRate DisplayRate = MovieScene->GetDisplayRate();
		return DisplayRate.AsSeconds(ConvertFrameTime(UE::MovieScene::DiscreteExclusiveUpper(AutoSizeRange.GetValue()), MovieScene->GetTickResolution(), DisplayRate));
	}

	return -1.f;
}

void UMovieSceneSectionExtensions::SetRange(UMovieSceneSection* Section, int32 StartFrame, int32 EndFrame)
{
	UMovieScene* MovieScene = GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot call SetRange on a null section"));
	if (!MovieScene)
	{
		return;
	}

	if (StartFrame > EndFrame)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Invalid range specified"));
		return;
	}

	FFrameNumber StartTick;
	FFrameNumber EndTick;
	if (!UE::SequencerScripting::Private::TryConvertDisplayFrameToTicks(StartFrame, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution(), StartTick)
		|| !UE::SequencerScripting::Private::TryConvertDisplayFrameToTicks(EndFrame, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution(), EndTick))
	{
		return;
	}
	TRange<FFrameNumber> NewRange;
	NewRange.SetLowerBound(TRangeBound<FFrameNumber>::Inclusive(StartTick));
	NewRange.SetUpperBound(TRangeBound<FFrameNumber>::Exclusive(EndTick));

	if (NewRange.GetLowerBoundValue() > NewRange.GetUpperBoundValue())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Invalid range specified"));
		return;
	}
	Section->SetRange(NewRange);
}

void UMovieSceneSectionExtensions::SetRangeSeconds(UMovieSceneSection* Section, float StartTime, float EndTime)
{
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetRangeSeconds on a null section"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSectionAccess(Section, true))
	{
		return;
	}

	UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
	if (MovieScene)
	{
		FFrameRate DisplayRate = MovieScene->GetDisplayRate();

		TRange<FFrameNumber> NewRange;
		NewRange.SetLowerBound((StartTime * MovieScene->GetTickResolution()).RoundToFrame());
		NewRange.SetUpperBound((EndTime * MovieScene->GetTickResolution()).RoundToFrame());

		if (NewRange.GetLowerBound().IsOpen() || NewRange.GetUpperBound().IsOpen() || NewRange.GetLowerBoundValue() <= NewRange.GetUpperBoundValue())
		{
			Section->SetRange(NewRange);
		}
		else
		{
			FFrame::KismetExecutionMessage(TEXT("Invalid range specified"), ELogVerbosity::Error);
		}
	}
}

void UMovieSceneSectionExtensions::SetStartFrame(UMovieSceneSection* Section, int32 StartFrame)
{
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetStartFrame on a null section"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSectionAccess(Section, true))
	{
		return;
	}

	UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
	if (MovieScene)
	{
		FFrameRate DisplayRate = MovieScene->GetDisplayRate();

		Section->SetStartFrame(ConvertFrameTime(StartFrame, DisplayRate, MovieScene->GetTickResolution()).FrameNumber);
	}
}

void UMovieSceneSectionExtensions::SetStartFrameSeconds(UMovieSceneSection* Section, float StartTime)
{
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetStartFrameSeconds on a null section"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSectionAccess(Section, true))
	{
		return;
	}

	UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
	if (MovieScene)
	{
		Section->SetStartFrame((StartTime * MovieScene->GetTickResolution()).RoundToFrame());
	}
}

void UMovieSceneSectionExtensions::SetStartFrameBounded(UMovieSceneSection* Section, bool bIsBounded)
{
	UMovieScene* MovieScene = GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot call SetStartFrameBounded on a null section"));
	if (!MovieScene)
	{
		return;
	}

	TRangeBound<FFrameNumber> NewBound;
	if (bIsBounded)
	{
		int32 NewFrameNumber = 0;
		if (!MovieScene->GetPlaybackRange().GetLowerBound().IsOpen())
		{
			NewFrameNumber = MovieScene->GetPlaybackRange().GetLowerBoundValue().Value;
		}
		NewBound = TRangeBound<FFrameNumber>(FFrameNumber(NewFrameNumber));
	}
	if (NewBound != Section->SectionRange.Value.GetLowerBound())
	{
		if (NewBound.IsClosed() && Section->SectionRange.Value.GetUpperBound().IsClosed()
			&& NewBound.GetValue() > Section->SectionRange.Value.GetUpperBoundValue())
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The playback range start lies after the section's end"));
			return;
		}
		Section->Modify();
		Section->SectionRange.Value.SetLowerBound(NewBound);
	}
}

void UMovieSceneSectionExtensions::SetEndFrame(UMovieSceneSection* Section, int32 EndFrame)
{
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetEndFrame on a null section"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSectionAccess(Section, true))
	{
		return;
	}

	UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
	if (MovieScene)
	{
		FFrameRate DisplayRate = MovieScene->GetDisplayRate();

		Section->SetEndFrame(TRangeBound<FFrameNumber>::Exclusive(ConvertFrameTime(EndFrame, DisplayRate, MovieScene->GetTickResolution()).FrameNumber));
	}
}

void UMovieSceneSectionExtensions::SetEndFrameSeconds(UMovieSceneSection* Section, float EndTime)
{
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetEndFrameSeconds on a null section"), ELogVerbosity::Error);
		return;
	}

	if (!CheckSectionAccess(Section, true))
	{
		return;
	}

	UMovieScene* MovieScene = Section->GetTypedOuter<UMovieScene>();
	if (MovieScene)
	{
		Section->SetEndFrame(TRangeBound<FFrameNumber>::Exclusive((EndTime * MovieScene->GetTickResolution()).RoundToFrame()));
	}
}

void UMovieSceneSectionExtensions::SetEndFrameBounded(UMovieSceneSection* Section, bool bIsBounded)
{
	UMovieScene* MovieScene = GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot call SetEndFrameBounded on a null section"));
	if (!MovieScene)
	{
		return;
	}

	TRangeBound<FFrameNumber> NewBound;
	if (bIsBounded)
	{
		int32 NewFrameNumber = 0;
		if (!MovieScene->GetPlaybackRange().GetUpperBound().IsOpen())
		{
			NewFrameNumber = MovieScene->GetPlaybackRange().GetUpperBoundValue().Value;
		}
		NewBound = TRangeBound<FFrameNumber>(FFrameNumber(NewFrameNumber));
	}
	if (NewBound != Section->SectionRange.Value.GetUpperBound())
	{
		if (NewBound.IsClosed() && Section->SectionRange.Value.GetLowerBound().IsClosed()
			&& NewBound.GetValue() < Section->SectionRange.Value.GetLowerBoundValue())
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The playback range end lies before the section's start"));
			return;
		}
		Section->Modify();
		Section->SectionRange.Value.SetUpperBound(NewBound);
	}
}

/**
 * Converts a display-rate frame on a writable, bounded section to a tick-resolution time. Raises and returns false
 * when the section is null, inaccessible, orphaned or open on either side, or when the frame overflows the tick resolution.
 */
static bool TryGetBoundedSectionTickTime(UMovieSceneSection* const InSection, const int32 InFrame, const TCHAR* const InNullMessage, FQualifiedFrameTime& OutTime)
{
	const UMovieScene* const MovieScene = GetAccessibleSectionMovieScene(InSection, true, InNullMessage);
	if (!MovieScene)
	{
		return false;
	}

	// Skeletal animation sections recompute their source offset from the section size, which has no value for an open bound
	if (!InSection->HasStartFrame() || !InSection->HasEndFrame())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The section must have a start and end frame"));
		return false;
	}

	const FFrameRate TickResolution = MovieScene->GetTickResolution();

	FFrameNumber Tick;
	if (!UE::SequencerScripting::Private::TryConvertDisplayFrameToTicks(InFrame, MovieScene->GetDisplayRate(), TickResolution, Tick))
	{
		return false;
	}

	OutTime = FQualifiedFrameTime(Tick, TickResolution);

	return true;
}

UMovieSceneSection* UMovieSceneSectionExtensions::SplitSection(UMovieSceneSection* const Section, const int32 Frame, const bool bDeleteKeys)
{
	using namespace UE::SequencerScripting;

	FQualifiedFrameTime SplitTime;
	if (!TryGetBoundedSectionTickTime(Section, Frame, TEXT("Cannot call SplitSection on a null section"), SplitTime))
	{
		return nullptr;
	}

	// The first included tick is compared rather than the bound, which sits one tick earlier when the start is exclusive
	const FFrameNumber SplitTick = SplitTime.Time.FrameNumber;
	const TRange<FFrameNumber> Range = Section->GetRange();
	if (!Range.Contains(SplitTick)
		|| UE::MovieScene::DiscreteInclusiveLower(Range) == SplitTick
		|| Range.GetUpperBoundValue() == SplitTick)
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("Frame %d does not lie strictly inside the section's range"), Frame));
		return nullptr;
	}

	// Checked here because the native split marks the section modified before it looks for an owner to register the new section with
	UObject* const Owner = Section->GetOuter();
	if (!Cast<UMovieSceneTrack>(Owner) && !Cast<IMovieSceneSectionProviderDecoration>(Owner))
	{
		RaiseScriptingChannelError(TEXT("The section's owner cannot hold the new section"));
		return nullptr;
	}

	UMovieSceneSection* const NewSection = Section->SplitSection(SplitTime, bDeleteKeys);
	if (!NewSection)
	{
		RaiseScriptingChannelError(TEXT("The section's owner cannot hold the new section"));
	}

	return NewSection;
}

void UMovieSceneSectionExtensions::TrimSection(UMovieSceneSection* const Section, const int32 Frame, const bool bTrimLeft, const bool bDeleteKeys)
{
	using namespace UE::SequencerScripting;

	FQualifiedFrameTime TrimTime;
	if (!TryGetBoundedSectionTickTime(Section, Frame, TEXT("Cannot call TrimSection on a null section"), TrimTime))
	{
		return;
	}

	const FFrameNumber TrimTick = TrimTime.Time.FrameNumber;
	const TRange<FFrameNumber> Range = Section->GetRange();
	if (!Range.Contains(TrimTick))
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("Frame %d lies outside the section's range"), Frame));
		return;
	}

	// The end becomes exclusive at the frame, so an end trim at the first included tick leaves a section with no length
	if (!bTrimLeft && UE::MovieScene::DiscreteInclusiveLower(Range) == TrimTick)
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("Frame %d is the start of the section's range, so trimming the end there would leave it empty"), Frame));
		return;
	}

	Section->TrimSection(TrimTime, bTrimLeft, bDeleteKeys);
}

int32 UMovieSceneSectionExtensions::GetPreRollFrames(UMovieSceneSection* Section)
{
	if (!GetAccessibleSectionMovieScene(Section, false, TEXT("Cannot call GetPreRollFrames on a null section")))
	{
		return 0;
	}

	return Section->GetPreRollFrames();
}

void UMovieSceneSectionExtensions::SetPreRollFrames(UMovieSceneSection* Section, int32 InPreRollFrames)
{
	if (!GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot call SetPreRollFrames on a null section")))
	{
		return;
	}

	if (InPreRollFrames < 0)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Pre-roll frames must be non-negative"));
		return;
	}

	Section->Modify();
	Section->SetPreRollFrames(InPreRollFrames);
}

int32 UMovieSceneSectionExtensions::GetPostRollFrames(UMovieSceneSection* Section)
{
	if (!GetAccessibleSectionMovieScene(Section, false, TEXT("Cannot call GetPostRollFrames on a null section")))
	{
		return 0;
	}

	return Section->GetPostRollFrames();
}

void UMovieSceneSectionExtensions::SetPostRollFrames(UMovieSceneSection* Section, int32 InPostRollFrames)
{
	if (!GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot call SetPostRollFrames on a null section")))
	{
		return;
	}

	if (InPostRollFrames < 0)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Post-roll frames must be non-negative"));
		return;
	}

	Section->Modify();
	Section->SetPostRollFrames(InPostRollFrames);
}

FOptionalMovieSceneBlendType UMovieSceneSectionExtensions::GetBlendType(UMovieSceneSection* Section)
{
	if (!GetAccessibleSectionMovieScene(Section, false, TEXT("Cannot call GetBlendType on a null section")))
	{
		return {};
	}

	return Section->GetBlendType();
}

void UMovieSceneSectionExtensions::SetBlendType(UMovieSceneSection* Section, EMovieSceneBlendType InBlendType)
{
	if (!GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot call SetBlendType on a null section")))
	{
		return;
	}

	if (!Section->GetSupportedBlendTypes().Contains(InBlendType))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Blend type is not supported by this section"));
		return;
	}

	Section->Modify();
	Section->SetBlendType(InBlendType);
}

EMovieSceneCompletionMode UMovieSceneSectionExtensions::GetCompletionMode(UMovieSceneSection* Section)
{
	if (!GetAccessibleSectionMovieScene(Section, false, TEXT("Cannot call GetCompletionMode on a null section")))
	{
		return EMovieSceneCompletionMode::ProjectDefault;
	}

	return Section->GetCompletionMode();
}

void UMovieSceneSectionExtensions::SetCompletionMode(UMovieSceneSection* Section, EMovieSceneCompletionMode InCompletionMode)
{
	if (!GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot call SetCompletionMode on a null section")))
	{
		return;
	}

	Section->Modify();
	Section->SetCompletionMode(InCompletionMode);
}

void UMovieSceneSectionExtensions::SetSectionRowIndex(UMovieSceneSection* Section, int32 RowIndex)
{
	if (!GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot set row index on a null section")))
	{
		return;
	}
	if (RowIndex < 0)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Row index must be non-negative"));
		return;
	}
	if (Section->GetRowIndex() == RowIndex)
	{
		return;
	}
	const UMovieSceneTrack* Track = Section->GetTypedOuter<UMovieSceneTrack>();
	if (Track && RowIndex != 0 && !Track->SupportsMultipleRows())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("The owning track does not support multiple rows, so the section cannot move to row %d"), RowIndex));
		return;
	}

	Section->Modify();
	Section->SetRowIndex(RowIndex);

	// A track that keeps state derived from rows puts back a row it cannot take.
	if (Section->GetRowIndex() != RowIndex)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("The owning track does not allow the section on row %d and kept it on row %d"), RowIndex, Section->GetRowIndex()));
	}
}

int32 UMovieSceneSectionExtensions::GetSectionRowIndex(UMovieSceneSection* Section)
{
	if (!GetAccessibleSectionMovieScene(Section, false, TEXT("Cannot get row index on a null section")))
	{
		return INDEX_NONE;
	}
	return Section->GetRowIndex();
}

void UMovieSceneSectionExtensions::SetSkeletalAnimation(UMovieSceneSkeletalAnimationSection* Section, const FString& AnimationAssetPath)
{
	if (!GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot set animation on a null section")))
	{
		return;
	}
	if (AnimationAssetPath.IsEmpty())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Animation asset path is empty"));
		return;
	}

	FString ObjectPath = AnimationAssetPath;
	int32 LastSlash = INDEX_NONE;
	int32 LastDot = INDEX_NONE;
	ObjectPath.FindLastChar(TEXT('/'), LastSlash);
	if (!ObjectPath.FindLastChar(TEXT('.'), LastDot) || LastDot < LastSlash)
	{
		const FString AssetName = ObjectPath.Mid(LastSlash + 1);
		ObjectPath += TEXT(".");
		ObjectPath += AssetName;
	}
#if WITH_EDITOR
	// Reject a hidden asset from its registry entry, so it is never loaded into memory.
	switch (AssetScriptingUtils::GetAssetAccess(FSoftObjectPath(ObjectPath), /* bRequireWritable */ false))
	{
	case AssetScriptingUtils::EAssetAccess::PathNotAllowed:
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Animation asset path is not allowed in this editor"));
		return;
	case AssetScriptingUtils::EAssetAccess::NotVisible:
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The animation asset is not visible in this editor"));
		return;
	default:
		break;
	}
#endif
	UAnimSequenceBase* Animation = LoadObject<UAnimSequenceBase>(nullptr, *ObjectPath);
	if (!Animation)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Animation not found: %s"), *AnimationAssetPath));
		return;
	}
	FString AccessError;
	if (!UE::SequencerScripting::IsAssetAccessibleForScripting(Animation, false, AccessError))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(AccessError);
		return;
	}
#if WITH_EDITOR
	if (GEditor && Section->GetTypedOuter<UMovieSceneSequence>())
	{
		FText FailureReason;
		if (!AssetScriptingUtils::PassesAssetReferenceFilter(Section->GetTypedOuter<UMovieSceneSequence>(), FAssetData(Animation), &FailureReason))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FailureReason.IsEmpty() ? TEXT("Animation asset reference is not allowed") : FailureReason.ToString());
			return;
		}
	}
#endif

	Section->Modify();
	Section->Params.Animation = Animation;
}

bool UMovieSceneSectionExtensions::IsDeactivated(UMovieSceneSection* Section)
{
	if (!UE::SequencerScripting::CheckObjectAccessForScripting(Section, false, TEXT("Cannot call IsDeactivated on a null section")))
	{
		return false;
	}

	if (!Section->IsActive())
	{
		return true;
	}

	if (const UMovieSceneTrack* const Track = Section->GetTypedOuter<UMovieSceneTrack>())
	{
		return Track->IsEvalDisabled(/*bInCheckLocal=*/false)
			|| Track->IsRowEvalDisabled(Section->GetRowIndex(), /*bInCheckLocal=*/false);
	}

	return false;
}

namespace
{
	FMovieSceneScriptingTransformChannels MakeScriptingTransformChannels(EMovieSceneTransformChannel Channels)
	{
		FMovieSceneScriptingTransformChannels Result;
		Result.bTranslationX = EnumHasAnyFlags(Channels, EMovieSceneTransformChannel::TranslationX);
		Result.bTranslationY = EnumHasAnyFlags(Channels, EMovieSceneTransformChannel::TranslationY);
		Result.bTranslationZ = EnumHasAnyFlags(Channels, EMovieSceneTransformChannel::TranslationZ);
		Result.bRotationX = EnumHasAnyFlags(Channels, EMovieSceneTransformChannel::RotationX);
		Result.bRotationY = EnumHasAnyFlags(Channels, EMovieSceneTransformChannel::RotationY);
		Result.bRotationZ = EnumHasAnyFlags(Channels, EMovieSceneTransformChannel::RotationZ);
		Result.bScaleX = EnumHasAnyFlags(Channels, EMovieSceneTransformChannel::ScaleX);
		Result.bScaleY = EnumHasAnyFlags(Channels, EMovieSceneTransformChannel::ScaleY);
		Result.bScaleZ = EnumHasAnyFlags(Channels, EMovieSceneTransformChannel::ScaleZ);
		Result.bWeight = EnumHasAnyFlags(Channels, EMovieSceneTransformChannel::Weight);
		return Result;
	}

	EMovieSceneTransformChannel MakeTransformChannelFlags(const FMovieSceneScriptingTransformChannels& Channels)
	{
		EMovieSceneTransformChannel Result = EMovieSceneTransformChannel::None;
		Result |= Channels.bTranslationX ? EMovieSceneTransformChannel::TranslationX : EMovieSceneTransformChannel::None;
		Result |= Channels.bTranslationY ? EMovieSceneTransformChannel::TranslationY : EMovieSceneTransformChannel::None;
		Result |= Channels.bTranslationZ ? EMovieSceneTransformChannel::TranslationZ : EMovieSceneTransformChannel::None;
		Result |= Channels.bRotationX ? EMovieSceneTransformChannel::RotationX : EMovieSceneTransformChannel::None;
		Result |= Channels.bRotationY ? EMovieSceneTransformChannel::RotationY : EMovieSceneTransformChannel::None;
		Result |= Channels.bRotationZ ? EMovieSceneTransformChannel::RotationZ : EMovieSceneTransformChannel::None;
		Result |= Channels.bScaleX ? EMovieSceneTransformChannel::ScaleX : EMovieSceneTransformChannel::None;
		Result |= Channels.bScaleY ? EMovieSceneTransformChannel::ScaleY : EMovieSceneTransformChannel::None;
		Result |= Channels.bScaleZ ? EMovieSceneTransformChannel::ScaleZ : EMovieSceneTransformChannel::None;
		Result |= Channels.bWeight ? EMovieSceneTransformChannel::Weight : EMovieSceneTransformChannel::None;
		return Result;
	}

	/** Returns the section before or after Section in the order the track matches root motion in, or null at either end. */
	UMovieSceneSkeletalAnimationSection* FindNeighboringAnimationSection(const UMovieSceneCommonAnimationTrack& Track, const UMovieSceneSkeletalAnimationSection& Section, bool bPrevious)
	{
		TArray<UMovieSceneSection*> SortedSections(ObjectPtrDecay(Track.AnimationSections));
		MovieSceneHelpers::SortConsecutiveSections(SortedSections);
		const int32 Index = SortedSections.IndexOfByKey(&Section);
		const int32 NeighborIndex = bPrevious ? Index - 1 : Index + 1;
		return Index != INDEX_NONE && SortedSections.IsValidIndex(NeighborIndex) ? Cast<UMovieSceneSkeletalAnimationSection>(SortedSections[NeighborIndex]) : nullptr;
	}

	/** Matching and clearing rewrite the offsets of neighboring sections too, so every section is modified for undo. */
	void ModifyAnimationSections(UMovieSceneCommonAnimationTrack& Track)
	{
		for (UMovieSceneSection* Section : Track.AnimationSections)
		{
			if (Section)
			{
				Section->Modify();
			}
		}
	}
}

FMovieSceneSkeletalAnimationMatchSettings UMovieSceneSectionExtensions::GetSkeletalAnimationMatchSettings(UMovieSceneSkeletalAnimationSection* Section)
{
	if (!GetAccessibleSectionMovieScene(Section, false, TEXT("Cannot get match settings on a null section")))
	{
		return FMovieSceneSkeletalAnimationMatchSettings();
	}

	FMovieSceneSkeletalAnimationMatchSettings Settings;
	Settings.BoneName = Section->MatchedBoneName;
	Settings.bMatchWithPrevious = Section->bMatchWithPrevious;
	Settings.bMatchTranslation = Section->bMatchTranslation;
	Settings.bMatchIncludeZHeight = Section->bMatchIncludeZHeight;
	Settings.bMatchRotationYaw = Section->bMatchRotationYaw;
	Settings.bMatchRotationPitch = Section->bMatchRotationPitch;
	Settings.bMatchRotationRoll = Section->bMatchRotationRoll;
	return Settings;
}

void UMovieSceneSectionExtensions::MatchSkeletalAnimationSection(UMovieSceneSkeletalAnimationSection* Section, const FMovieSceneSkeletalAnimationMatchSettings& Settings, int32 Frame)
{
	UMovieScene* MovieScene = GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot match a null section"));
	if (!MovieScene)
	{
		return;
	}
	if (Settings.BoneName.IsNone())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Bone name is empty"));
		return;
	}
	UMovieSceneCommonAnimationTrack* Track = Section->GetTypedOuter<UMovieSceneCommonAnimationTrack>();
	if (!Track)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Section does not belong to an animation track"));
		return;
	}
	UMovieSceneSkeletalAnimationSection* Neighbor = FindNeighboringAnimationSection(*Track, *Section, Settings.bMatchWithPrevious);
	if (!Neighbor)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(Settings.bMatchWithPrevious
			? TEXT("Section has no previous section to match with")
			: TEXT("Section has no next section to match with"));
		return;
	}
	const UAnimSequence* Animation = Cast<UAnimSequence>(Section->Params.Animation);
	const UAnimSequence* NeighborAnimation = Cast<UAnimSequence>(Neighbor->Params.Animation);
	if (!Animation || !NeighborAnimation)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Both sections must use an animation sequence"));
		return;
	}
	for (const UAnimSequence* MatchedAnimation : { Animation, NeighborAnimation })
	{
		const USkeleton* Skeleton = MatchedAnimation->GetSkeleton();
		if (!Skeleton || Skeleton->GetReferenceSkeleton().FindBoneIndex(Settings.BoneName) == INDEX_NONE)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Bone %s is not in the skeleton of %s"), *Settings.BoneName.ToString(), *MatchedAnimation->GetName()));
			return;
		}
	}
	FFrameNumber FrameTick;
	if (!UE::SequencerScripting::Private::TryConvertDisplayFrameToTicks(Frame, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution(), FrameTick))
	{
		return;
	}

	ModifyAnimationSections(*Track);
	Section->bMatchWithPrevious = Settings.bMatchWithPrevious;
	Section->bMatchTranslation = Settings.bMatchTranslation;
	Section->bMatchIncludeZHeight = Settings.bMatchIncludeZHeight;
	Section->bMatchRotationYaw = Settings.bMatchRotationYaw;
	Section->bMatchRotationPitch = Settings.bMatchRotationPitch;
	Section->bMatchRotationRoll = Settings.bMatchRotationRoll;
	// The mesh component is not used when sampling bone transforms, so no binding or open editor is needed.
	Section->MatchSectionByBoneTransform(nullptr, FFrameTime(FrameTick), MovieScene->GetTickResolution(), Settings.BoneName);
}

void UMovieSceneSectionExtensions::ClearSkeletalAnimationMatch(UMovieSceneSkeletalAnimationSection* Section)
{
	if (!GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot clear the match on a null section")))
	{
		return;
	}

	if (UMovieSceneCommonAnimationTrack* Track = Section->GetTypedOuter<UMovieSceneCommonAnimationTrack>())
	{
		ModifyAnimationSections(*Track);
	}
	else
	{
		Section->Modify();
	}
	Section->ClearMatchedOffsetTransforms();
}

FMovieSceneScriptingTransformChannels UMovieSceneSectionExtensions::GetTransformMask(UMovieScene3DTransformSection* Section)
{
	if (!GetAccessibleSectionMovieScene(Section, false, TEXT("Cannot get the transform mask on a null section")))
	{
		return FMovieSceneScriptingTransformChannels();
	}
	return MakeScriptingTransformChannels(Section->GetMask().GetChannels());
}

void UMovieSceneSectionExtensions::SetTransformMask(UMovieScene3DTransformSection* Section, const FMovieSceneScriptingTransformChannels& Channels)
{
	if (!GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot set the transform mask on a null section")))
	{
		return;
	}
	Section->Modify();
	Section->SetMask(MakeTransformChannelFlags(Channels));
}

FMovieSceneScriptingTransformChannels UMovieSceneSectionExtensions::GetOriginOverrideMask(UMovieSceneSubSection* Section)
{
	if (!GetAccessibleSectionMovieScene(Section, false, TEXT("Cannot get the origin override mask on a null section")))
	{
		return FMovieSceneScriptingTransformChannels();
	}
	return MakeScriptingTransformChannels(Section->GetMask().GetChannels());
}

void UMovieSceneSectionExtensions::SetOriginOverrideMask(UMovieSceneSubSection* Section, const FMovieSceneScriptingTransformChannels& Channels)
{
	if (!GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot set the origin override mask on a null section")))
	{
		return;
	}
	const EMovieSceneTransformChannel Flags = MakeTransformChannelFlags(Channels);
	if (EnumHasAnyFlags(Flags, EMovieSceneTransformChannel::Scale | EMovieSceneTransformChannel::Weight))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("An origin override only supports translation and rotation channels"));
		return;
	}
	Section->Modify();
	Section->SetMask(Flags);
}

float UMovieSceneSectionExtensions::GetThumbnailReferenceOffset(UMovieSceneSection* Section)
{
	if (!GetAccessibleSectionMovieScene(Section, false, TEXT("Cannot get the thumbnail offset on a null section")))
	{
		return 0.f;
	}
#if WITH_EDITORONLY_DATA
	if (const UMovieSceneCameraCutSection* CameraCutSection = Cast<UMovieSceneCameraCutSection>(Section))
	{
		return CameraCutSection->GetThumbnailReferenceOffset();
	}
	if (const UMovieSceneCinematicShotSection* ShotSection = Cast<UMovieSceneCinematicShotSection>(Section))
	{
		return ShotSection->GetThumbnailReferenceOffset();
	}
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Only camera cut and cinematic shot sections have a thumbnail offset"));
#else
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Thumbnail offsets are only available in the editor"));
#endif
	return 0.f;
}

void UMovieSceneSectionExtensions::SetThumbnailReferenceOffset(UMovieSceneSection* Section, float OffsetSeconds)
{
	if (!GetAccessibleSectionMovieScene(Section, true, TEXT("Cannot set the thumbnail offset on a null section")))
	{
		return;
	}
#if WITH_EDITORONLY_DATA
	// Both setters call Modify themselves.
	if (UMovieSceneCameraCutSection* CameraCutSection = Cast<UMovieSceneCameraCutSection>(Section))
	{
		CameraCutSection->SetThumbnailReferenceOffset(OffsetSeconds);
		return;
	}
	if (UMovieSceneCinematicShotSection* ShotSection = Cast<UMovieSceneCinematicShotSection>(Section))
	{
		ShotSection->SetThumbnailReferenceOffset(OffsetSeconds);
		return;
	}
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Only camera cut and cinematic shot sections have a thumbnail offset"));
#else
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Thumbnail offsets are only available in the editor"));
#endif
}

template<>
void SetScriptingChannelHandle<FMovieSceneFloatChannel, UMovieSceneScriptingFloatChannel>(UMovieSceneScriptingFloatChannel* ScriptingChannel, FMovieSceneChannelProxy& ChannelProxy, int32 ChannelIndex)
{
	ScriptingChannel->FloatChannelHandle = ChannelProxy.MakeHandle<FMovieSceneFloatChannel>(ChannelIndex);
}
template<>
void SetScriptingChannelHandle<FMovieSceneDoubleChannel, UMovieSceneScriptingFloatChannel>(UMovieSceneScriptingFloatChannel* ScriptingChannel, FMovieSceneChannelProxy& ChannelProxy, int32 ChannelIndex)
{
	ScriptingChannel->DoubleChannelHandle = ChannelProxy.MakeHandle<FMovieSceneDoubleChannel>(ChannelIndex);
}

TMap<FGuid,TFunction<bool(UMovieSceneSection* Section, TSubclassOf<UMovieSceneScriptingChannel> ChannelType, TArray<UMovieSceneScriptingChannel*>& OutChannels)>>  UMovieSceneSectionExtensions::CustomChannelsCallbacks;

FGuid UMovieSceneSectionExtensions::SetGetCustomChannelsFunction(TFunction<bool(UMovieSceneSection* Section, TSubclassOf<UMovieSceneScriptingChannel> ChannelType, TArray<UMovieSceneScriptingChannel*>& OutChannels) > CustommFunc)
{
	FGuid NewGuid = FGuid::NewGuid();
	CustomChannelsCallbacks.Add(NewGuid,CustommFunc);
	return NewGuid;
}
void UMovieSceneSectionExtensions::RemoveGetCustomChannelsFunction(const FGuid& InGuid)
{
	CustomChannelsCallbacks.Remove(InGuid);
}

TArray<UMovieSceneScriptingChannel*> UMovieSceneSectionExtensions::GetAllChannels(UMovieSceneSection* Section)
{
	TArray<UMovieSceneScriptingChannel*> Channels;
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot get channels for null section"), ELogVerbosity::Error);
		return Channels;
	}
	FMovieSceneChannelProxy& ChannelProxy = Section->GetChannelProxy();

	// ToDo: This isn't a great way of collecting all of the channel types and instantiating the correct UObject for it
	// but given that we're already hard-coding the UObject implementations... We currently support the following channel
	// types: Bool, Byte, Float, Double, Integer, String, Text, Event, ActorReference, AudioTrigger
	TWeakObjectPtr<UMovieSceneSequence> Sequence = Section->GetTypedOuter<UMovieSceneSequence>();
	GetScriptingChannelsForChannel<FMovieSceneBoolChannel, UMovieSceneScriptingBoolChannel>(ChannelProxy, Sequence, Section, Channels);
	GetScriptingChannelsForChannel<FMovieSceneByteChannel, UMovieSceneScriptingByteChannel>(ChannelProxy, Sequence, Section, Channels);
	GetScriptingChannelsForChannel<FMovieSceneFloatChannel, UMovieSceneScriptingFloatChannel>(ChannelProxy, Sequence, Section, Channels);
	GetScriptingChannelsForChannel<FMovieSceneDoubleChannel, UMovieSceneScriptingDoubleChannel>(ChannelProxy, Sequence, Section, Channels);
	GetScriptingChannelsForChannel<FMovieSceneIntegerChannel, UMovieSceneScriptingIntegerChannel>(ChannelProxy, Sequence, Section, Channels);
	GetScriptingChannelsForChannel<FMovieSceneStringChannel, UMovieSceneScriptingStringChannel>(ChannelProxy, Sequence, Section, Channels);
	GetScriptingChannelsForChannel<FMovieSceneTextChannel, UMovieSceneScriptingTextChannel>(ChannelProxy, Sequence, Section, Channels);
	GetScriptingChannelsForChannel<FMovieSceneEventChannel, UMovieSceneScriptingEventChannel>(ChannelProxy, Sequence, Section, Channels);
	GetScriptingChannelsForChannel<FMovieSceneActorReferenceChannel, UMovieSceneScriptingActorReferenceChannel>(ChannelProxy, Sequence, Section, Channels);
	GetScriptingChannelsForChannel<FMovieSceneObjectPathChannel, UMovieSceneScriptingObjectPathChannel>(ChannelProxy, Sequence, Section, Channels);
	GetScriptingChannelsForChannel<FMovieSceneParticleChannel, UMovieSceneScriptingParticleChannel>(ChannelProxy, Sequence, Section, Channels);
	GetScriptingChannelsForChannel<FMovieSceneCameraShakeSourceTriggerChannel, UMovieSceneScriptingCameraShakeSourceTriggerChannel>(ChannelProxy, Sequence, Section, Channels);
	GetScriptingChannelsForChannel<FMovieSceneAudioTriggerChannel, UMovieSceneScriptingAudioTriggerChannel>(ChannelProxy, Sequence, Section, Channels);
	// A time warp channel is a double channel with a time domain, so it is keyed through the double wrapper.
	GetScriptingChannelsForChannel<FMovieSceneTimeWarpChannel, UMovieSceneScriptingDoubleChannel>(ChannelProxy, Sequence, Section, Channels);
	

	for (const TPair<FGuid,TFunction<bool(UMovieSceneSection* Section, TSubclassOf<UMovieSceneScriptingChannel> ChannelType, TArray<UMovieSceneScriptingChannel*>& OutChannels)>>&
		Function : CustomChannelsCallbacks)
	{
		Function.Value(Section, UMovieSceneScriptingChannel::StaticClass(), Channels);
	}
	return Channels;
}

TArray<UMovieSceneScriptingChannel*> UMovieSceneSectionExtensions::GetChannelsByType(UMovieSceneSection* Section, TSubclassOf<UMovieSceneScriptingChannel> ChannelType)
{
	TArray<UMovieSceneScriptingChannel*> Channels;
	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot get channels for null section"), ELogVerbosity::Error);
		return Channels;
	}
 
	FMovieSceneChannelProxy& ChannelProxy = Section->GetChannelProxy();
 
	// ToDo: This needs to be done dynamically in the future but there's not a good way to do that right now with all of the SFINAE-based Templating driving these channels
	TWeakObjectPtr<UMovieSceneSequence> Sequence = Section->GetTypedOuter<UMovieSceneSequence>();

	//But we added this to be able to specify custom UMoiveSceneScriptingChanngels
	for (const TPair<FGuid, TFunction<bool(UMovieSceneSection* Section, TSubclassOf<UMovieSceneScriptingChannel> ChannelType, TArray<UMovieSceneScriptingChannel*>& OutChannels)>>&
		Function : CustomChannelsCallbacks)
	{
		if (Function.Value(Section, ChannelType, Channels))
		{
			return Channels;
		}
	}

	if (ChannelType == UMovieSceneScriptingBoolChannel::StaticClass())					{ GetScriptingChannelsForChannel<FMovieSceneBoolChannel, UMovieSceneScriptingBoolChannel>(ChannelProxy, Sequence, Section, Channels); }
	else if (ChannelType == UMovieSceneScriptingByteChannel::StaticClass())				{ GetScriptingChannelsForChannel<FMovieSceneByteChannel, UMovieSceneScriptingByteChannel>(ChannelProxy, Sequence, Section, Channels); }
	else if (ChannelType == UMovieSceneScriptingFloatChannel::StaticClass())			{ GetScriptingChannelsForChannel<FMovieSceneFloatChannel, UMovieSceneScriptingFloatChannel>(ChannelProxy, Sequence, Section, Channels); }
	else if (ChannelType == UMovieSceneScriptingDoubleChannel::StaticClass())
	{
		GetScriptingChannelsForChannel<FMovieSceneDoubleChannel, UMovieSceneScriptingDoubleChannel>(ChannelProxy, Sequence, Section, Channels);
		GetScriptingChannelsForChannel<FMovieSceneTimeWarpChannel, UMovieSceneScriptingDoubleChannel>(ChannelProxy, Sequence, Section, Channels);
	}
	else if (ChannelType == UMovieSceneScriptingIntegerChannel::StaticClass())			{ GetScriptingChannelsForChannel<FMovieSceneIntegerChannel, UMovieSceneScriptingIntegerChannel>(ChannelProxy, Sequence, Section, Channels); }
	else if (ChannelType == UMovieSceneScriptingStringChannel::StaticClass())			{ GetScriptingChannelsForChannel<FMovieSceneStringChannel, UMovieSceneScriptingStringChannel>(ChannelProxy, Sequence, Section, Channels); }
	else if (ChannelType == UMovieSceneScriptingTextChannel::StaticClass())				{ GetScriptingChannelsForChannel<FMovieSceneTextChannel, UMovieSceneScriptingTextChannel>(ChannelProxy, Sequence, Section, Channels); }	
	else if (ChannelType == UMovieSceneScriptingEventChannel::StaticClass())			{ GetScriptingChannelsForChannel<FMovieSceneEventChannel, UMovieSceneScriptingEventChannel>(ChannelProxy, Sequence, Section, Channels); }
	else if (ChannelType == UMovieSceneScriptingActorReferenceChannel::StaticClass()) { GetScriptingChannelsForChannel<FMovieSceneActorReferenceChannel, UMovieSceneScriptingActorReferenceChannel>(ChannelProxy, Sequence, Section, Channels); }
	else if (ChannelType == UMovieSceneScriptingObjectPathChannel::StaticClass()) { GetScriptingChannelsForChannel<FMovieSceneObjectPathChannel, UMovieSceneScriptingObjectPathChannel>(ChannelProxy, Sequence, Section, Channels); }
	else if (ChannelType == UMovieSceneScriptingParticleChannel::StaticClass()) { GetScriptingChannelsForChannel<FMovieSceneParticleChannel, UMovieSceneScriptingParticleChannel>(ChannelProxy, Sequence, Section, Channels); }
	else if (ChannelType == UMovieSceneScriptingCameraShakeSourceTriggerChannel::StaticClass()) { GetScriptingChannelsForChannel<FMovieSceneCameraShakeSourceTriggerChannel, UMovieSceneScriptingCameraShakeSourceTriggerChannel>(ChannelProxy, Sequence, Section, Channels); }
	else if (ChannelType == UMovieSceneScriptingAudioTriggerChannel::StaticClass()) { GetScriptingChannelsForChannel<FMovieSceneAudioTriggerChannel, UMovieSceneScriptingAudioTriggerChannel>(ChannelProxy, Sequence, Section, Channels); }
	else
	{
		FFrame::KismetExecutionMessage(TEXT("Unsupported ChannelType for FindChannelsByType!"), ELogVerbosity::Error);
	}

	return Channels;
}

UMovieSceneScriptingChannel* UMovieSceneSectionExtensions::GetChannel(UMovieSceneSection* Section, const FName& ChannelName)
{
#if WITH_EDITORONLY_DATA

	if (!Section)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot get channel for null section"), ELogVerbosity::Error);
		return nullptr;
	}
	FMovieSceneChannel* MovieSceneChannel =  UMovieSceneSectionExtensions::GetMovieSceneChannel(Section, ChannelName);
	if (!MovieSceneChannel)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot get channel with this name"), ELogVerbosity::Error);
		return nullptr;
	}

	FMovieSceneChannelProxy& ChannelProxy = Section->GetChannelProxy();
	FMovieSceneChannelHandle ChanneHandle = ChannelProxy.GetChannelByName(ChannelName);
	TWeakObjectPtr<UMovieSceneSequence> Sequence = Section->GetTypedOuter<UMovieSceneSequence>();
	if (ChanneHandle.GetChannelTypeName() == FMovieSceneBoolChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneBoolChannel, UMovieSceneScriptingBoolChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	} 
	else if (ChanneHandle.GetChannelTypeName() == FMovieSceneByteChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneByteChannel, UMovieSceneScriptingByteChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	}
	else if (ChanneHandle.GetChannelTypeName() == FMovieSceneFloatChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneFloatChannel, UMovieSceneScriptingFloatChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	}
	else if (ChanneHandle.GetChannelTypeName() == FMovieSceneDoubleChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneDoubleChannel, UMovieSceneScriptingDoubleChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	}
	else if (ChanneHandle.GetChannelTypeName() == FMovieSceneIntegerChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneIntegerChannel, UMovieSceneScriptingIntegerChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	}
	else if (ChanneHandle.GetChannelTypeName() == FMovieSceneStringChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneStringChannel, UMovieSceneScriptingStringChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	}
	else if (ChanneHandle.GetChannelTypeName() == FMovieSceneTextChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneTextChannel, UMovieSceneScriptingTextChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	}
	else if (ChanneHandle.GetChannelTypeName() == FMovieSceneEventChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneEventChannel, UMovieSceneScriptingEventChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	}
	else if (ChanneHandle.GetChannelTypeName() == FMovieSceneActorReferenceChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneActorReferenceChannel, UMovieSceneScriptingActorReferenceChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	}
	else if (ChanneHandle.GetChannelTypeName() == FMovieSceneObjectPathChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneObjectPathChannel, UMovieSceneScriptingObjectPathChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	}
	else if (ChanneHandle.GetChannelTypeName() == FMovieSceneParticleChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneParticleChannel, UMovieSceneScriptingParticleChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	}
	else if (ChanneHandle.GetChannelTypeName() == FMovieSceneCameraShakeSourceTriggerChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneCameraShakeSourceTriggerChannel, UMovieSceneScriptingCameraShakeSourceTriggerChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	}
	else if (ChanneHandle.GetChannelTypeName() == FMovieSceneAudioTriggerChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneAudioTriggerChannel, UMovieSceneScriptingAudioTriggerChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	}
	else if (ChanneHandle.GetChannelTypeName() == FMovieSceneTimeWarpChannel::StaticStruct()->GetFName())
	{
		return GetScriptingChannelForChannel<FMovieSceneTimeWarpChannel, UMovieSceneScriptingDoubleChannel>(MovieSceneChannel, ChannelProxy, ChanneHandle, Sequence, Section, ChannelName);
	}
#endif
	FFrame::KismetExecutionMessage(TEXT("Could not find channel"), ELogVerbosity::Error);
	return nullptr;
}

bool GetSubSectionChain(UMovieSceneSubSection* InSubSection, UMovieSceneSequence* ParentSequence, TArray<UMovieSceneSubSection*>& SubSectionChain)
{
	UMovieScene* ParentMovieScene = ParentSequence->GetMovieScene();
	for (UMovieSceneTrack* Track : ParentMovieScene->GetTracks())
	{
		for (UMovieSceneSection* Section : Track->GetAllSections())
		{
			if (Section == InSubSection)
			{
				SubSectionChain.Add(InSubSection);
				return true;
			}
			if (Section->IsA(UMovieSceneSubSection::StaticClass()))
			{
				UMovieSceneSubSection* SubSection = Cast<UMovieSceneSubSection>(Section);
				if (GetSubSectionChain(InSubSection, SubSection->GetSequence(), SubSectionChain))
				{
					SubSectionChain.Add(SubSection);
				}
			}
		}
	}
	return false;
}

int32 UMovieSceneSectionExtensions::GetParentSequenceFrame(UMovieSceneSubSection* InSubSection, int32 InFrame, UMovieSceneSequence* ParentSequence)
{
	if (InSubSection == nullptr || ParentSequence == nullptr)
	{
		UE_LOGF(LogMovieScene, Error, "UMovieSceneSectionExtension::GetParentSequenceFrame failed because either sub section or parent sequence is null! SubSection: %ls ParentSequence: %ls", InSubSection ? *InSubSection->GetFullName() : TEXT("None"), ParentSequence ? *ParentSequence->GetFullName() : TEXT("None"));
		return InFrame;
	}

	FString AccessError;
	if (!UE::SequencerScripting::IsObjectAccessibleForScripting(InSubSection, false, AccessError)
		|| !UE::SequencerScripting::IsObjectAccessibleForScripting(ParentSequence, false, AccessError))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(AccessError);
		return InFrame;
	}

	TArray<UMovieSceneSubSection*> SubSectionChain;
	GetSubSectionChain(InSubSection, ParentSequence, SubSectionChain);

	FFrameRate LocalDisplayRate = InSubSection->GetSequence()->GetMovieScene()->GetDisplayRate();
	FFrameRate LocalTickResolution = InSubSection->GetSequence()->GetMovieScene()->GetTickResolution();
	FFrameTime LocalFrameTime = ConvertFrameTime(InFrame, LocalDisplayRate, LocalTickResolution);

	for (int32 SectionIndex = 0; SectionIndex < SubSectionChain.Num(); ++SectionIndex)
	{
		TOptional<FFrameTime> NewLocalTime = SubSectionChain[SectionIndex]->OuterToInnerTransform().Inverse().TryTransformTime(LocalFrameTime);
		if (NewLocalTime)
		{
			LocalFrameTime = NewLocalTime.GetValue();
		}
	}

	FFrameRate ParentDisplayRate = ParentSequence->GetMovieScene()->GetDisplayRate();
	FFrameRate ParentTickResolution = ParentSequence->GetMovieScene()->GetTickResolution();

	LocalFrameTime = ConvertFrameTime(LocalFrameTime, ParentTickResolution, ParentDisplayRate);
	return LocalFrameTime.GetFrame().Value;
}

FMovieSceneChannel* UMovieSceneSectionExtensions::GetMovieSceneChannel(UMovieSceneSection* Section, const FName& Name)
{
#if WITH_EDITORONLY_DATA

	FMovieSceneChannelProxy& ChannelProxy = Section->GetChannelProxy();
	for (const FMovieSceneChannelEntry& Entry : Section->GetChannelProxy().GetAllEntries())
	{
		TArrayView<FMovieSceneChannel* const>  Channels = Entry.GetChannels();
		TArrayView<const FMovieSceneChannelMetaData> MetaData = Entry.GetMetaData();
		for (int32 Index = 0; Index < MetaData.Num(); ++Index)
		{
			if (MetaData[Index].bEnabled)
			{
				const FName ChannelName = MetaData[Index].Name;
				if (ChannelName == Name)
				{
					return Channels[Index];
				}
			}
		}
	}
#endif
	return nullptr;
}
