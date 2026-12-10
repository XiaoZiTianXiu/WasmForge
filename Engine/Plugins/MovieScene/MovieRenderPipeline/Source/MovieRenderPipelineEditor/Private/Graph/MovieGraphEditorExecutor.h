// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/MovieGraphEditorDataSource.h"
#include "Internationalization/Text.h"
#include "MoviePipelineLinearExecutor.h"
#include "Templates/SharedPointer.h"
#include "UObject/ObjectPtr.h"
#include "MovieGraphEditorExecutor.generated.h"

class SWindow;

/**
 * Renders a single Movie Render Graph job against the live editor world, so no game world is created and
 * no PIE or Simulate session is started.
 *
 * Unlike UMoviePipelinePIEExecutor, this executor supplies the pipeline with the editor world and with a
 * UMovieGraphEditorDataSource (outered to the pipeline) in place of the default sequence data source. Configure()
 * provides the cameras, source sequence, and still/sequence options that data source evaluates; call it before
 * Execute().
 *
 * Start() rejects the job without creating a pipeline when the editor cannot render, a play session is active or
 * pending, the job is not graph-based, or the graph or sequence contains something the editor data source cannot
 * evaluate. Failures are reported through OnExecutorErroredImpl() and a notification, and the executor finishes.
 *
 * While rendering, a modeless progress window with a cancel button stands in for the in-viewport preview. Cancel
 * requests a pipeline shutdown, so the render finishes through the normal path, which restores the editor state the
 * data source cached and then applies the configured post-render action. Engine pre-exit shuts the pipeline down
 * synchronously so that state is restored before the editor closes.
 */
UCLASS()
class UMovieGraphEditorExecutor : public UMoviePipelineLinearExecutorBase
{
	GENERATED_BODY()

public:
	void Configure(const FMovieGraphEditorRenderSettings& InSettings);
	virtual void CancelCurrentJob_Implementation() override;
	virtual void CancelAllJobs_Implementation() override;
	virtual void OnExecutorFinishedImpl() override;

protected:
	virtual bool GetSupportsPostRenderActions_Implementation() override;
	virtual void Start(const UMoviePipelineExecutorJob* InJob) override;

private:
	void OnRenderFinished(FMoviePipelineOutputData InOutputData);
	void OnEnginePreExit();
	void UpdateProgress();

	/** Progress text for the current shot's warm-up frames, which produce no output. Empty outside warm-up. */
	FText GetWarmUpText() const;

	FMovieGraphEditorRenderSettings Settings;
	TSharedPtr<SWindow> ProgressWindow;

	UPROPERTY(Transient)
	TObjectPtr<UMovieGraphEditorDataSource> DataSource;
};
