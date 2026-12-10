// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Blueprint/ScriptExceptionCapture.h"
#include "MovieScene.h"
#include "MovieSceneMediaSection.h"
#include "MovieSceneMediaTrack.h"
#include "StreamMediaSource.h"
#include "UObject/Package.h"

namespace UE::MovieSceneMediaSectionTest::Private
{
	UMovieSceneMediaSection* MakeSectionOnTrack()
	{
		UMovieScene* MovieScene = NewObject<UMovieScene>(GetTransientPackage());
		UMovieSceneMediaTrack* MediaTrack = MovieScene->AddTrack<UMovieSceneMediaTrack>();
		if (!MediaTrack)
		{
			return nullptr;
		}
		UMovieSceneMediaSection* Section = Cast<UMovieSceneMediaSection>(MediaTrack->CreateNewSection());
		if (Section)
		{
			MediaTrack->AddSection(*Section);
		}
		return Section;
	}

	FString CaptureRaisedErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}
}

// Requests the media track cannot complete must raise when made. Once queued, they are applied from the media clock tick,
// where an unbounded start frame asserts and a locked section would report success without being resized.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneMediaSectionSizeToMediaDurationTest, "System.Media.Compositing.MediaSection.SizeToMediaDuration", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneMediaSectionSizeToMediaDurationTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieSceneMediaSectionTest::Private;

	// The media player logs its own validation failure.
	AddExpectedErrorPlain(TEXT("Failed to validate media source"), EAutomationExpectedErrorFlags::Contains, 1);

	UMovieSceneMediaSection* Section = MakeSectionOnTrack();
	if (!Section)
	{
		AddError(TEXT("Could not create a media section on a media track."));
		return false;
	}

	UAsyncFunctionResultFloat* Result = nullptr;
	FString RaisedErrors = CaptureRaisedErrors([Section, &Result]() { Result = Section->SizeToMediaDuration(); });
	TestTrue(TEXT("No media source to measure raises"), RaisedErrors.Contains(TEXT("The section has no media source")));
	TestNull(TEXT("No result without a media source"), Result);

	UStreamMediaSource* InvalidSource = NewObject<UStreamMediaSource>(GetTransientPackage());
	InvalidSource->StreamUrl = TEXT("not a url");

	UMovieSceneMediaSection* LooseSection = NewObject<UMovieSceneMediaSection>(GetTransientPackage());
	LooseSection->SetMediaSource(InvalidSource);
	RaisedErrors = CaptureRaisedErrors([LooseSection, &Result]() { Result = LooseSection->SizeToMediaDuration(); });
	TestTrue(TEXT("A section outside a media track raises"), RaisedErrors.Contains(TEXT("not on a media track in a movie scene")));
	TestNull(TEXT("No result outside a media track"), Result);

	Section->SetMediaSource(InvalidSource);
	RaisedErrors = CaptureRaisedErrors([Section, &Result]() { Result = Section->SizeToMediaDuration(); });
	TestTrue(TEXT("Media that cannot be opened raises"), RaisedErrors.Contains(TEXT("could not be opened (URL 'not a url')")));
	TestNull(TEXT("No result for media that cannot be opened"), Result);

	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24)));
	Section->SetIsLocked(true);
	RaisedErrors = CaptureRaisedErrors([Section, &Result]() { Result = Section->SizeToMediaDuration(); });
	TestTrue(TEXT("A locked section raises"), RaisedErrors.Contains(TEXT("The section is locked or read-only")));
	TestNull(TEXT("No result for a locked section"), Result);
	Section->SetIsLocked(false);

	Section->SetRange(TRange<FFrameNumber>::All());
	RaisedErrors = CaptureRaisedErrors([Section, &Result]() { Result = Section->SizeToMediaDuration(); });
	TestTrue(TEXT("A section without a start frame raises"), RaisedErrors.Contains(TEXT("The section has no start frame")));
	TestNull(TEXT("No result without a start frame"), Result);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
