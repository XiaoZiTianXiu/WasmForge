// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "PoseSearch/PoseSearchHistory.h"
#include "UAF/AnimNodeCore/UAFMemoryArchive.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::PoseSearchHistorySerializationTests
{
	constexpr int32 MaxNumPoses = 2;

	// An empty history's buffer ends with its entry count and then its pose indices history, an empty map,
	// each written as a single int32
	constexpr int32 EmptyHistoryTailSize = sizeof(int32) + sizeof(int32);

	TArray<uint8> SaveHistory(FPoseSearchHistory& History)
	{
		TArray<uint8> Buffer;
		FUAFMemoryArchive Writer(Buffer, true);
		Writer << History;
		return Buffer;
	}

	bool LoadHistory(TArray<uint8> Buffer, FPoseSearchHistory& OutHistory)
	{
		FUAFMemoryArchive Reader(Buffer, false);
		Reader << OutHistory;
		return !Reader.IsError();
	}

	/**
	 * Replaces an empty history's entries with ones of the given ages.
	 *
	 * Filling a history for real takes a skeleton and a pose, and operator<<(FArchive&, FPoseHistoryEntry&) is not
	 * exported, so the entries are written the way that operator lays them out: four arrays, left empty here, the
	 * age, and a transform. The layout test below round trips this output, so a change to that operator fails
	 * there rather than quietly testing something else.
	 */
	TArray<uint8> MakeHistoryBuffer(const TArray<uint8>& EmptyHistoryBuffer, const TArray<float>& EntryAccumulatedSeconds)
	{
		TArray<uint8> Buffer(EmptyHistoryBuffer.GetData(), EmptyHistoryBuffer.Num() - EmptyHistoryTailSize);

		FUAFMemoryArchive Writer(Buffer, true);
		Writer.Seek(Buffer.Num());

		int32 NumEntries = EntryAccumulatedSeconds.Num();
		Writer << NumEntries;

		for (float AccumulatedSeconds : EntryAccumulatedSeconds)
		{
			TArray<FQuat4f> ComponentSpaceRotations;
			TArray<FVector> ComponentSpacePositions;
			TArray<FVector3f> ComponentSpaceScales;
			TArray<float> CurveValues;
			FTransform DebugMeshTransform = FTransform::Identity;

			Writer << ComponentSpaceRotations;
			Writer << ComponentSpacePositions;
			Writer << ComponentSpaceScales;
			Writer << CurveValues;
			Writer << AccumulatedSeconds;
			Writer << DebugMeshTransform;
		}

		int32 NumPoseIndices = 0;
		Writer << NumPoseIndices;

		return Buffer;
	}
}

TEST_CASE("FPoseSearchHistory.Serialize.EntryCountBounds", "[UAF][UAFPoseSearch][unit][MustPass]")
{
	using namespace UE::UAF::PoseSearchHistorySerializationTests;

	FPoseSearchHistory EmptyHistory;
	EmptyHistory.Initialize(MaxNumPoses, 0.1f);
	const TArray<uint8> EmptyHistoryBuffer = SaveHistory(EmptyHistory);

	SECTION("The hand written layout matches what a history writes")
	{
		REQUIRE(MakeHistoryBuffer(EmptyHistoryBuffer, TArray<float>()) == EmptyHistoryBuffer);

		const TArray<uint8> Buffer = MakeHistoryBuffer(EmptyHistoryBuffer, { -0.1f, 0.f });

		FPoseSearchHistory History;
		REQUIRE(LoadHistory(Buffer, History));
		CHECK(History.GetNumEntries() == 2);
		CHECK(SaveHistory(History) == Buffer);
	}

	SECTION("A full queue with the future root bone entry an update appends reads back")
	{
		// What EvaluateComponentSpace leaves with root bone recovery on: MaxNumPoses past poses, the newest at
		// zero, and one entry ahead of now
		const TArray<uint8> Buffer = MakeHistoryBuffer(EmptyHistoryBuffer, { -0.1f, 0.f, 0.3f });

		FPoseSearchHistory History;
		REQUIRE(LoadHistory(Buffer, History));
		CHECK(History.GetNumEntries() == MaxNumPoses + 1);
		CHECK(SaveHistory(History) == Buffer);
	}

	SECTION("An entry past MaxNumPoses that is not a future entry is refused")
	{
		// The next update would keep all three and, never holding exactly MaxNumPoses, add one every update
		const TArray<uint8> Buffer = MakeHistoryBuffer(EmptyHistoryBuffer, { -0.2f, -0.1f, 0.f });

		FPoseSearchHistory History;
		CHECK_FALSE(LoadHistory(Buffer, History));
	}

	SECTION("More than one entry past MaxNumPoses is refused, future entry or not")
	{
		const TArray<uint8> Buffer = MakeHistoryBuffer(EmptyHistoryBuffer, { -0.2f, -0.1f, 0.f, 0.3f });

		FPoseSearchHistory History;
		CHECK_FALSE(LoadHistory(Buffer, History));
	}
}
