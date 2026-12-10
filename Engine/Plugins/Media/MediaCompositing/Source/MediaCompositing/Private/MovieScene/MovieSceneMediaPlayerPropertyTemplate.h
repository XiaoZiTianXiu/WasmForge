// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Evaluation/MovieScenePropertyTemplate.h"

#include "MovieSceneMediaPlayerPropertyTemplate.generated.h"

class UMediaSource;
class UMovieSceneMediaPlayerPropertyTrack;
class UMovieSceneMediaPlayerPropertySection;


USTRUCT()
struct FMovieSceneMediaPlayerPropertySectionTemplate
	: public FMovieScenePropertySectionTemplate
{
	GENERATED_BODY()

	/** Default constructor. */
	FMovieSceneMediaPlayerPropertySectionTemplate() : MediaSource(nullptr), bLoop(false) { }
	FMovieSceneMediaPlayerPropertySectionTemplate(const UMovieSceneMediaPlayerPropertySection* InSection, const UMovieSceneMediaPlayerPropertyTrack* InTrack);

public:

	virtual void Evaluate(const FMovieSceneEvaluationOperand& Operand, const FMovieSceneContext& Context, const FPersistentEvaluationData& PersistentData, FMovieSceneExecutionTokens& ExecutionTokens) const override;
	virtual UScriptStruct& GetScriptStructImpl() const override { return *StaticStruct(); }
	virtual void SetupOverrides() override { EnableOverrides(RequiresSetupFlag); }

private:

	UPROPERTY()
	TObjectPtr<UMediaSource> MediaSource;

	UPROPERTY()
	FFrameNumber SectionStartFrame;

	UPROPERTY()
	bool bLoop;
};
