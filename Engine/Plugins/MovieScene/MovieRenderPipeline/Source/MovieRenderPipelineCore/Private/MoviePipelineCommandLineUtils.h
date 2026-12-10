// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

class UMoviePipelineQueue;

namespace MoviePipeline::CommandLine
{
	/**
	 * Resolves the -MoviePipelineConfig= argument into the queue to render. Accepts a .utxt manifest, a Queue asset, or a
	 * Primary Config / Movie Graph Config asset. A config asset is wrapped in a new single-job queue that renders
	 * InSequenceAssetPath on the current world.
	 *
	 * @return MoviePipelineErrorCodes::Success with OutQueue set, or the error code to exit with (OutQueue is left null).
	 */
	uint8 CreateQueueFromConfigArgument(const FString& InConfigAssetPath, const FString& InSequenceAssetPath, UMoviePipelineQueue*& OutQueue);
}
