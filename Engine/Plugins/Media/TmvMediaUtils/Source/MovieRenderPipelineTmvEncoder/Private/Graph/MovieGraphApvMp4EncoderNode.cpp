// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieGraphApvMp4EncoderNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphApvMp4EncoderNode)

UMovieGraphApvMp4EncoderNode::UMovieGraphApvMp4EncoderNode()
{
	// The H.264 MP4 node writes {sequence_name}.{layer_name}.mp4 by default.
	FileNameFormat = TEXT("{sequence_name}.{layer_name}.apv");
}

#if WITH_EDITOR
FText UMovieGraphApvMp4EncoderNode::GetNodeTitle(const bool bGetDescriptive) const
{
	static const FText NodeName = NSLOCTEXT("MovieGraphNodes", "NodeName_ApvMp4", "APV MP4");
	return NodeName;
}

FText UMovieGraphApvMp4EncoderNode::GetKeywords() const
{
	static const FText Keywords = NSLOCTEXT("MovieGraphNodes", "ApvMp4EncoderNode_Keywords", "mp4 encoder apv movie video");
	return Keywords;
}
#endif // WITH_EDITOR

const TCHAR* UMovieGraphApvMp4EncoderNode::GetFilenameExtension() const
{
	return TEXT("mp4");
}

ETmvMediaTranscodeOutputFormat UMovieGraphApvMp4EncoderNode::GetTranscodeOutputFormat() const
{
	return ETmvMediaTranscodeOutputFormat::Container;
}

FName UMovieGraphApvMp4EncoderNode::GetMuxerName() const
{
	// Registered by the TmvMediaMp4Utils module.
	static const FName MuxerName(TEXT("ApvMp4"));
	return MuxerName;
}

bool UMovieGraphApvMp4EncoderNode::IsMipMappingEnabled() const
{
	return false;
}

FString UMovieGraphApvMp4EncoderNode::GetBurnInOutputName() const
{
	return TEXT("APV MP4");
}
