// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovieSceneLiveLinkControllerTrackRecorder.h"

#include "MovieSceneLiveLinkCameraControllerSection.h"

#include "MovieSceneLiveLinkCameraControllerTrackRecorder.generated.h"

/** Movie Scene track recorder for LiveLink Camera Controller properties */
UCLASS(BlueprintType)
class LIVELINKCAMERARECORDING_API UMovieSceneLiveLinkCameraControllerTrackRecorder : public UMovieSceneLiveLinkControllerTrackRecorder
{
	GENERATED_BODY()

public:
	//~ Begin UMovieSceneTrackRecorder Interface
	virtual void CreateTrackImpl() override;
	virtual void RecordSampleImpl(const FQualifiedFrameTime& CurrentTime) override;
	virtual UMovieSceneSection* GetMovieSceneSection() const override { return MovieSceneSection.Get(); }
	//~ End UMovieSceneTrackRecorder Interface

	//~ Begin UMovieSceneLiveLinkControllerTrackRecorder Interface
	virtual bool IsLiveLinkControllerSupported(const TSubclassOf<ULiveLinkControllerBase>& ControllerToSupport) const override;
	//~ End UMovieSceneLiveLinkControllerTrackRecorder Interface

private:
	/** Section to record to on the track */
	TWeakObjectPtr<UMovieSceneLiveLinkCameraControllerSection> MovieSceneSection;
};
