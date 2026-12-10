// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Tests/Mock/ChunkDataSerialization.mock.h"
#include "Tests/Fake/ChunkDataAccess.fake.h"
#include "Serialization/MemoryReader.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace BuildPatchServices
{
	class FFakeChunkDataSerialization
		: public FMockChunkDataSerialization
	{
	public:
		virtual IChunkDataAccess* LoadFromMemory(const TArray<uint8>& Memory, EChunkLoadResult& OutLoadResult) const override
		{
			if (TxLoadFromMemory.Num())
			{
				return FMockChunkDataSerialization::LoadFromMemory(Memory, OutLoadResult);
			}
			FFakeChunkDataAccess* ChunkDataAccess = new FFakeChunkDataAccess();
			FMemoryReader Ar(Memory);
			Ar << ChunkDataAccess->ChunkHeader;
			Ar.Close();
			OutLoadResult = EChunkLoadResult::Success;
			RxLoadFromMemory.Emplace(Memory, OutLoadResult);
			return ChunkDataAccess;
		}
	};
}

#endif //WITH_DEV_AUTOMATION_TESTS
