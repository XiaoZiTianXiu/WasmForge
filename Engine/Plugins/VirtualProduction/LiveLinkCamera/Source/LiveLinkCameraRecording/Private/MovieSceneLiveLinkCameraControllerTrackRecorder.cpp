// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneLiveLinkCameraControllerTrackRecorder.h"

#include "LiveLinkCameraController.h"
#include "MovieSceneLiveLinkCameraControllerTrack.h"

static const FName ControllerPropertyName = TEXT("LiveLinkCameraController");

bool UMovieSceneLiveLinkCameraControllerTrackRecorder::IsLiveLinkControllerSupported(const TSubclassOf<ULiveLinkControllerBase>& ControllerToSupport) const
{
	return ControllerToSupport == ULiveLinkCameraController::StaticClass();
}

void UMovieSceneLiveLinkCameraControllerTrackRecorder::CreateTrackImpl()
{
	UMovieSceneLiveLinkCameraControllerTrack* LiveLinkControllerTrack = MovieScene->FindTrack<UMovieSceneLiveLinkCameraControllerTrack>(ObjectGuid);
	if (!LiveLinkControllerTrack)
	{
		LiveLinkControllerTrack = MovieScene->AddTrack<UMovieSceneLiveLinkCameraControllerTrack>(ObjectGuid);
	}
	else
	{
		LiveLinkControllerTrack->RemoveAllAnimationData();
	}

	if (LiveLinkControllerTrack)
	{
		MovieSceneSection = Cast<UMovieSceneLiveLinkCameraControllerSection>(LiveLinkControllerTrack->CreateNewSection());

		if (MovieSceneSection.IsValid())
		{
			LiveLinkControllerTrack->UMovieSceneTrack::AddSection(*MovieSceneSection);

			MovieSceneSection->Initialize(LiveLinkControllerToRecord);
		}
	}
}

void UMovieSceneLiveLinkCameraControllerTrackRecorder::RecordSampleImpl(const FQualifiedFrameTime& CurrentTime)
{
	if (MovieSceneSection.IsValid())
	{
		FFrameRate TickResolution = MovieSceneSection->GetTypedOuter<UMovieScene>()->GetTickResolution();
		FFrameNumber CurrentFrame = CurrentTime.ConvertTo(TickResolution).FloorToFrame();
		MovieSceneSection->SetEndFrame(CurrentFrame);
	}
}
