// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovieSceneEventSectionBase.h"
#include "Channels/MovieSceneEventChannel.h"
#include "EntitySystem/IMovieSceneEntityProvider.h"
#include "MovieSceneEventTriggerSection.generated.h"


/**
 * Event section that triggeres specific timed events.
 */
UCLASS(MinimalAPI)
class UMovieSceneEventTriggerSection
	: public UMovieSceneEventSectionBase
	, public IMovieSceneEntityProvider
{
public:
	GENERATED_BODY()

	UMovieSceneEventTriggerSection(const FObjectInitializer& ObjInit);

	virtual bool PopulateEvaluationFieldImpl(const TRange<FFrameNumber>& EffectiveRange, const FMovieSceneEvaluationFieldEntityMetaData& InMetaData, FMovieSceneEntityComponentFieldBuilder* OutFieldBuilder) override;
	virtual void ImportEntityImpl(UMovieSceneEntitySystemLinker* EntityLinker, const FEntityImportParams& Params, FImportedEntity* OutImportedEntity) override;

#if WITH_EDITORONLY_DATA
	virtual TArrayView<FMovieSceneEvent> GetAllEntryPoints() override { return EventChannel.GetData().GetValues(); }
#endif

	/** The channel that defines this section's timed events */
	UPROPERTY()
	FMovieSceneEventChannel EventChannel;
};