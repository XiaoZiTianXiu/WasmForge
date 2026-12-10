// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieGraphFilenameResolveParams.h"

#include "Graph/MovieGraphPipeline.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "MoviePipelineQueue.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphFilenameResolveParams)

namespace UE::MovieGraph::Private
{
	/**
	 * Calculates the offset (in frames) that relative root frame numbers add to themselves so they are offset by the
	 * starting frame of the root sequence (rather than starting at zero), matching the updated relative behavior. The
	 * first shot is used because it has the correct root time for rendered frames (accounting for handle frames, which
	 * are included, vs warmup, which is not).
	 */
	static int32 GetRootFrameNumberRelOffset(const UMovieGraphPipeline* InPipeline)
	{
		if (IsValid(InPipeline) && (InPipeline->GetActiveShotList().Num() > 0))
		{
			const TObjectPtr<UMoviePipelineExecutorShot>& RootShot = InPipeline->GetActiveShotList()[0];
			return FFrameRate::TransformTime(RootShot->ShotInfo.InitialTimeInRoot, RootShot->ShotInfo.CachedTickResolution, RootShot->ShotInfo.CachedFrameRate).FloorToFrame().Value;
		}
		return 0;
	}

	/**
	 * {frame_number} tokens are forced into relative numbering when time dilation (or relative time) is used, because
	 * the absolute sequence numbers would otherwise contain duplicates and overwrite each other on disk.
	 */
	static bool AreFrameNumbersForcedRelative(const FMovieGraphTimeStepData& InTime)
	{
		return !FMath::IsNearlyEqual(InTime.WorldTimeDilation, 1.f) || InTime.bHasRelativeTimeBeenUsed;
	}
}

FMovieGraphFilenameResolveParams FMovieGraphFilenameResolveParams::MakeResolveParams(
	const FMovieGraphRenderDataIdentifier& InRenderId,
	const UMovieGraphPipeline* InPipeline,
	const TObjectPtr<UMovieGraphEvaluatedConfig>& InEvaluatedConfig,
	const FMovieGraphTraversalContext& InTraversalContext,
	const TMap<FString, FString>& InAdditionalFormatArgs,
	const UE::MovieGraph::FMovieGraphSampleState* InSamplePayload)
{
    FMovieGraphFilenameResolveParams Params = FMovieGraphFilenameResolveParams();
	
	int32 RootFrameNumberRelOffset = 0;
	int32 ShotFrameNumberRelOffset = 0;

	// Initialize the job/shot with the pipeline if available; otherwise, fall back to the traversal context.
	// Using the traversal context may result in a slightly under-initialized set of resolve parameters, but generally
	// these parameters aren't needed in the contexts that a pipeline isn't available.
	if (IsValid(InPipeline))
	{
		Params.InitializationTime = InPipeline->GetInitializationTime();
		Params.InitializationTimeOffset = InPipeline->GetInitializationTimeOffset();
		Params.Job = InPipeline->GetCurrentJob();
		
		if (InPipeline->GetActiveShotList().IsValidIndex(InTraversalContext.ShotIndex))
		{
			Params.Shot = InPipeline->GetActiveShotList()[InTraversalContext.ShotIndex];
		}

		RootFrameNumberRelOffset = UE::MovieGraph::Private::GetRootFrameNumberRelOffset(InPipeline);
	}
	else
	{
		Params.Job = InTraversalContext.Job;
		Params.Shot = InTraversalContext.Shot;
	}

	if (const TObjectPtr<UMoviePipelineExecutorShot>& Shot = Params.Shot)
	{
		Params.Version = Shot->ShotInfo.VersionNumber;
		
		ShotFrameNumberRelOffset = FFrameRate::TransformTime(Shot->ShotInfo.InitialTimeInShot, Shot->ShotInfo.CachedTickResolution, Shot->ShotInfo.CachedFrameRate).FloorToFrame().Value;
	}
        
	Params.RenderDataIdentifier = InRenderId;
	
	Params.RootFrameNumber = InTraversalContext.Time.RootFrameNumber.Value;
	Params.ShotFrameNumber = InTraversalContext.Time.ShotFrameNumber.Value;

	// Starting in MRG, relative file numbers are now relative to the first frame of the shot/sequence, and not
	// to zero. To do this, we use our zero-relative numbers and offset them by the starting point of the shot/sequence.
	Params.RootFrameNumberRel = InTraversalContext.Time.OutputFrameNumber + RootFrameNumberRelOffset;
	Params.ShotFrameNumberRel = InTraversalContext.Time.ShotOutputFrameNumber + ShotFrameNumberRelOffset;

	if (InEvaluatedConfig)
	{
		const UMovieGraphGlobalOutputSettingNode* OutputSettingNode = InEvaluatedConfig->GetSettingForBranch<UMovieGraphGlobalOutputSettingNode>(UMovieGraphNode::GlobalsPinName);
		if (IsValid(OutputSettingNode))
		{
			Params.ZeroPadFrameNumberCount = OutputSettingNode->ZeroPadFrameNumbers;
			Params.FrameNumberOffset = OutputSettingNode->FrameNumberOffset;
		}
		Params.EvaluatedConfig = InEvaluatedConfig;
	}

	Params.bForceRelativeFrameNumbers = UE::MovieGraph::Private::AreFrameNumbersForcedRelative(InTraversalContext.Time);
	Params.bEnsureAbsolutePath = true;
	Params.FileNameFormatOverrides = InAdditionalFormatArgs;

	if (InSamplePayload)
	{
		Params.FileNameFormatOverrides.Append(InSamplePayload->AdditionalFormatArgs);
		Params.FileMetadata.Append(InSamplePayload->AdditionalFileMetadata);
	}

	return Params;
}

int32 FMovieGraphFilenameResolveParams::GetResolvedOutputFrameNumber(
	const UMovieGraphPipeline* InPipeline,
	const FMovieGraphTraversalContext& InTraversalContext,
	const UMovieGraphEvaluatedConfig* InEvaluatedConfig)
{
	const FMovieGraphTimeStepData& Time = InTraversalContext.Time;
	int32 FrameNumber = Time.RootFrameNumber.Value;

	if (UE::MovieGraph::Private::AreFrameNumbersForcedRelative(Time))
	{
		FrameNumber = Time.OutputFrameNumber + UE::MovieGraph::Private::GetRootFrameNumberRelOffset(InPipeline);
	}

	if (IsValid(InEvaluatedConfig))
	{
		if (const UMovieGraphGlobalOutputSettingNode* OutputSettingNode = InEvaluatedConfig->GetSettingForBranch<UMovieGraphGlobalOutputSettingNode>(UMovieGraphNode::GlobalsPinName))
		{
			FrameNumber += OutputSettingNode->FrameNumberOffset;
		}
	}

	return FrameNumber;
}
