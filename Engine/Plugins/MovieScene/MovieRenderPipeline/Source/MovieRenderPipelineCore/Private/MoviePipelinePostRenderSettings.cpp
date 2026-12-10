// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoviePipelinePostRenderSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MoviePipelinePostRenderSettings)

FMovieGraphPostRenderVideoPlayOptions::FMovieGraphPostRenderVideoPlayOptions()
	: PlaybackMethod(EMovieGraphPlaybackMethod::OperatingSystem)
	, JobPlayback(EMovieGraphJobPlaybackRange::FirstJobOnly)
	, RenderLayerPlayback(EMovieGraphRenderLayerPlaybackRange::FirstRenderLayerOnly)
{
	
}

FMovieGraphPostRenderImageSequencePlayOptions::FMovieGraphPostRenderImageSequencePlayOptions()
	: FrameRangeNotation(EMovieGraphFrameRangeNotation::HashWithStartEndFrame)
	, PlaybackRange(EMovieGraphImageSequencePlaybackRange::FirstFrameOnly)
{
	
}

FMovieGraphPostRenderSettings::FMovieGraphPostRenderSettings()
	: OutputTypePriorityOrder({TEXT("EXR"), TEXT("PNG"), TEXT("JPEG"), TEXT("MP4"), TEXT("BMP"), TEXT("MOV"), TEXT("MXF"), TEXT("PSD")})
	, OutputTypePlayback(EMovieGraphOutputTypePlayback::UsePriorityOrder)
	, DirectoryOpenBehavior(EMovieGraphDirectoryOpenBehavior::OpenDirectoryForAllJobs)
{
	
}
