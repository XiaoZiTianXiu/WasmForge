// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieGraphTmvEncoderNode.h"

#include "MoviePipelineTelemetry.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphTmvEncoderNode)

#if WITH_EDITOR
FText UMovieGraphTmvEncoderNode::GetNodeTitle(const bool bGetDescriptive) const
{
	static const FText NodeName = NSLOCTEXT("MovieGraphNodes", "NodeName_ApvTmv", "APV TMV");
	return NodeName;
}

FText UMovieGraphTmvEncoderNode::GetKeywords() const
{
	static const FText Keywords = NSLOCTEXT("MovieGraphNodes", "TmvEncoderNode_Keywords", "tmv encoder apv exr movie video");
	return Keywords;
}

void UMovieGraphTmvEncoderNode::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UMovieGraphTmvEncoderNode, OutputType))
	{
		static const FString FrameNumberToken = TEXT("{frame_number}");

		if (OutputType == ETmvEncoderNodeOutputType::TmvVideoFile)
		{
			// Remove {frame_number} and its preceding separator (., -, _) if present anywhere in the format.
			const int32 TokenIndex = FileNameFormat.Find(FrameNumberToken);
			if (TokenIndex != INDEX_NONE)
			{
				int32 RemoveStart = TokenIndex;
				// Also remove a preceding separator character if present.
				if (RemoveStart > 0)
				{
					const TCHAR PrecedingChar = FileNameFormat[RemoveStart - 1];
					if (PrecedingChar == TEXT('.') || PrecedingChar == TEXT('-') || PrecedingChar == TEXT('_'))
					{
						RemoveStart--;
					}
				}
				FileNameFormat.RemoveAt(RemoveStart, TokenIndex - RemoveStart + FrameNumberToken.Len());
			}
		}
		else
		{
			// Append .{frame_number} if the token is not already present.
			if (!FileNameFormat.Contains(FrameNumberToken))
			{
				FileNameFormat += TEXT(".{frame_number}");
			}
		}

		OnNodeChangedDelegate.Broadcast(this);
	}
}
#endif // WITH_EDITOR

void UMovieGraphTmvEncoderNode::UpdateTelemetry(FMoviePipelineShotRenderTelemetry* InTelemetry) const
{
	const ETmvMediaTranscodeOutputFormat TranscodeOutputFormat = GetTranscodeOutputFormat();
	InTelemetry->bUsesTmvMovie |= (TranscodeOutputFormat == ETmvMediaTranscodeOutputFormat::Container);
	InTelemetry->bUsesTmvImageSequence |= (TranscodeOutputFormat == ETmvMediaTranscodeOutputFormat::FileSequence);
}

const TCHAR* UMovieGraphTmvEncoderNode::GetFilenameExtension() const
{
	if (OutputType == ETmvEncoderNodeOutputType::TmvVideoFile)
	{
		return TEXT("tmv");
	}
	return TEXT("apv1");
}

ETmvMediaTranscodeOutputFormat UMovieGraphTmvEncoderNode::GetTranscodeOutputFormat() const
{
	switch (OutputType)
	{
	case ETmvEncoderNodeOutputType::Apv1ImageSequence:
		return ETmvMediaTranscodeOutputFormat::FileSequence;
	case ETmvEncoderNodeOutputType::TmvVideoFile:
	default:
		return ETmvMediaTranscodeOutputFormat::Container;
	}
}

FName UMovieGraphTmvEncoderNode::GetMuxerName() const
{
	static const FName MuxerName(TEXT("Tmv"));
	return MuxerName;
}

bool UMovieGraphTmvEncoderNode::IsMipMappingEnabled() const
{
	return bEnableMipMapping;
}

FString UMovieGraphTmvEncoderNode::GetBurnInOutputName() const
{
	return TEXT("TMV");
}
