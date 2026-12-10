// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerPipelineNodeTestUtils.h"

FTestVideoNode::FTestVideoNode(const FString& InTakeName,
							   const FTakeMetadata::FVideo& InVideo,
							   const FString& InOutputDirectory) 
	: FConvertVideoNode(InVideo, InOutputDirectory)
{
}

FTestVideoNode::FResult FTestVideoNode::Run()
{
	return MakeValue();
}


FTestAudioNode::FTestAudioNode(const FString& InTakeName,
							   const FTakeMetadata::FAudio& InAudio,
							   const FString& InOutputDirectory)
	: FConvertAudioNode(InAudio, InOutputDirectory)
{
}

FTestVideoNode::FResult FTestAudioNode::Run()
{
	return MakeValue();
}

FTestDepthNode::FTestDepthNode(const FString& InTakeName,
							   const FTakeMetadata::FVideo& InDepth,
							   const FString& InOutputDirectory)
	: FConvertDepthNode(InDepth, InOutputDirectory)
{
}

FTestDepthNode::FResult FTestDepthNode::Run()
{
	return MakeValue();
}
