// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Templates/Tuple.h"
#include "Core/BlockRange.h"
#include "Core/BlockStructure.h"
#include "Generation/DataScanner.h"

namespace BuildPatchServices
{
	struct FMatchEntry
	{
		FChunkMatch ChunkMatch;
		FBlockStructure BlockStructure;
	};

	class IChunkMatchProcessor
	{
	public:
		virtual ~IChunkMatchProcessor() = default;
		virtual void ProcessMatch(const int32 Layer, const FChunkMatch& Match, FBlockStructure BuildSpace) = 0;
		virtual void FlushLayer(const int32 Layer, const uint64 UpToByteOffset) = 0;
		virtual FBlockRange CollectLayer(const int32 Layer, TArray<FMatchEntry>& OutData) = 0;
	};

	class FChunkMatchProcessorFactory
	{
	public:
		static IChunkMatchProcessor* Create();
	};
}
