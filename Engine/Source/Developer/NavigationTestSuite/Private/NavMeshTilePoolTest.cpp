// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR

#include "NavMeshTestWorld.h"
#include "ActorFactories/ActorFactory.h"
#include "Builders/CubeBuilder.h"
#include "Detour/DetourNavMesh.h"
#include "EngineUtils.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMeshDataChunk.h"
#include "NavMesh/RecastNavMeshGenerator.h"
#include "WorldPartition/NavigationData/NavigationDataChunkActor.h"

using UE::Navigation::NavMeshTestUtils::FNavMeshTestEnvironment;

namespace UE::Navigation::NavMeshTilePoolTest
{
	// Makes Box the bounds of the test world's NavMeshBoundsVolume and lets the navigation system process the update
	bool SetBounds(FAutomationTestBase& Test, FNavMeshTestEnvironment& Environment, const FBox& Box)
	{
		TActorIterator<ANavMeshBoundsVolume> It(Environment.World);
		ANavMeshBoundsVolume* Volume = It ? *It : nullptr;
		if (!Volume)
		{
			Test.AddError(TEXT("No ANavMeshBoundsVolume in the test world"));
			return false;
		}

		UCubeBuilder* CubeBuilder = NewObject<UCubeBuilder>();
		const FVector Size = Box.GetSize();
		CubeBuilder->X = static_cast<float>(Size.X);
		CubeBuilder->Y = static_cast<float>(Size.Y);
		CubeBuilder->Z = static_cast<float>(Size.Z);
		Volume->SetActorLocation(Box.GetCenter());
		UActorFactory::CreateBrushForVolumeActor(Volume, CubeBuilder);
		Environment.NavSys->OnNavigationBoundsUpdated(Volume);
		GFrameCounter++;
		Environment.NavSys->Tick(0.01f);
		return true;
	}

	// Makes Box the bounds while building is locked (so the navmesh does not resize or rebuild for it), then constructs the
	// generator again: its Init decides, from the bounds registered now, whether the navmesh it finds is kept or recreated,
	// as at a level load where only part of the bounds have registered.
	bool ReinitWithBounds(FAutomationTestBase& Test, FNavMeshTestEnvironment& Environment, const FBox& Box)
	{
		Environment.NavSys->AddNavigationBuildLock(ENavigationBuildLock::Custom);
		const bool bSet = SetBounds(Test, Environment, Box);
		if (bSet)
		{
			Environment.NavMesh->ConditionalConstructGenerator();
		}
		Environment.NavSys->RemoveNavigationBuildLock(ENavigationBuildLock::Custom, UNavigationSystemV1::ELockRemovalRebuildAction::NoRebuild);
		return bSet;
	}

	FBox SmallBounds()
	{
		return FBox(FVector(-150.f, -150.f, -200.f), FVector(150.f, 150.f, 200.f));
	}

	int32 MaxTiles(const FNavMeshTestEnvironment& Environment)
	{
		const dtNavMesh* DetourMesh = Environment.NavMesh->GetRecastMesh();
		return DetourMesh ? DetourMesh->getMaxTiles() : 0;
	}

	// The memory dtNavMesh::init allocates for a tile pool: the tile array and the position lookup table
	int64 PoolBytes(const int32 InMaxTiles)
	{
		const int64 LookupSize = FMath::Max<int64>(FMath::RoundUpToPowerOfTwo(FMath::Max(InMaxTiles / 4, 1)), 1);
		return int64(sizeof(dtMeshTile)) * InMaxTiles + int64(sizeof(dtMeshTile*)) * LookupSize;
	}

	// The most tiles the navmesh's pool can be built with, as the generator computes it: the tile bits that hold its tile
	// hard limit
	int32 TileLimit(const FNavMeshTestEnvironment& Environment)
	{
		int32 MaxTileBits = 0;
		int32 MaxPolyBits = 0;
		FRecastNavMeshGenerator::CalcPolyRefBits(Environment.NavMesh, MaxTileBits, MaxPolyBits);
		return 1 << MaxTileBits;
	}

	// Removes every tile from the navmesh through its generator and keeps the tile pool. A World Partition navmesh saves its
	// pool without tiles (they are in the navigation data chunks, which attach after the navmesh registers), so this is the
	// pool the generator's init sees when a World Partition level loads.
	bool RemoveAllTiles(FAutomationTestBase& Test, FNavMeshTestEnvironment& Environment)
	{
		FRecastNavMeshGenerator* Generator = static_cast<FRecastNavMeshGenerator*>(Environment.NavMesh->GetGenerator());
		const dtNavMesh* DetourMesh = Environment.NavMesh->GetRecastMesh();
		if (!Generator || !DetourMesh)
		{
			Test.AddError(TEXT("The test navmesh has no generator or no tile pool"));
			return false;
		}
		TArray<FIntPoint> TileCoords;
		for (int32 Index = 0; Index < DetourMesh->getMaxTiles(); ++Index)
		{
			const dtMeshTile* Tile = DetourMesh->getTile(Index);
			if (Tile && Tile->header && Tile->dataSize > 0)
			{
				TileCoords.AddUnique(FIntPoint(Tile->header->x, Tile->header->y));
			}
		}
		Generator->RemoveTiles(TileCoords);
		return true;
	}

	// The test world's navmesh, built, then made what the rule is for: a World Partition navmesh (its tiles come from
	// streamed chunks in a real level) whose pool follows the registered bounds (no Fixed Tile Pool Size). bWorldPartitioned
	// false keeps a navmesh whose tiles are its own, for which nothing changes.
	bool SetupResizable(FAutomationTestBase& Test, FNavMeshTestEnvironment& Environment, const bool bWorldPartitioned = true)
	{
		if (!Environment.Setup(Test))
		{
			return false;
		}
		Environment.NavMesh->bFixedTilePoolSize = false;
		Environment.NavMesh->bIsWorldPartitioned = bWorldPartitioned;
		if (!Environment.NavMesh->IsResizable())
		{
			Test.AddError(TEXT("The test navmesh should be resizable (bFixedTilePoolSize false)"));
			return false;
		}
		// The tests need a saved pool that takes more tile bits than SmallBounds (a few tiles at the default tile size, the
		// saved pool there is 75). The tile size comes from the project's RecastNavMesh settings, so a tile size too large for
		// the test floor fails here rather than letting a test pass or fail for the wrong reason.
		if (MaxTiles(Environment) <= 16)
		{
			Test.AddError(FString::Printf(TEXT("The test floor gives a saved pool of %d tiles; the tests need more than 16 (a smaller RecastNavMesh tile size)"),
				MaxTiles(Environment)));
			return false;
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshTilePool_FewerBoundsKeepsSavedNavMesh,
	"System.Navigation.NavMesh.TilePool.FewerBoundsKeepsSavedNavMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshTilePool_FewerBoundsKeepsSavedNavMesh::RunTest(const FString& Parameters)
{
	using namespace UE::Navigation::NavMeshTilePoolTest;
	FNavMeshTestEnvironment Environment;
	if (!SetupResizable(*this, Environment))
	{
		return false;
	}

	const int32 SavedMaxTiles = MaxTiles(Environment);
	const int32 SavedTiles = Environment.NavMesh->GetNumActiveTiles();

	// Only a small part of the bounds registered when the generator starts (a level still streaming in): the count calculated
	// from them needs fewer tile bits than the navmesh holds, which still fits, so the navmesh and its tiles are kept
	if (!ReinitWithBounds(*this, Environment, SmallBounds()))
	{
		return false;
	}

	AddInfo(FString::Printf(TEXT("saved maxTiles %d with %d tiles; after the generator's init with smaller bounds: maxTiles %d, %d tiles"),
		SavedMaxTiles, SavedTiles, MaxTiles(Environment), Environment.NavMesh->GetNumActiveTiles()));
	TestEqual(TEXT("The saved tile pool should be kept"), MaxTiles(Environment), SavedMaxTiles);
	TestEqual(TEXT("The saved tiles should be kept"), Environment.NavMesh->GetNumActiveTiles(), SavedTiles);
	TestTrue(TEXT("The origin should still be on the navmesh"), Environment.IsPointOnNavMesh(Environment.NavMeshOrigin));
	const FVector Far = Environment.NavMeshOrigin + FVector(1500.f, -1500.f, 0.f);
	TestTrue(TEXT("A point outside the small bounds should still be on the navmesh"), Environment.IsPointOnNavMesh(Far));

	// The next bounds update while the level streams in, with building unlocked, still partial: the pool is not shrunk
	if (!SetBounds(*this, Environment, FBox(FVector(-600.f, -600.f, -200.f), FVector(600.f, 600.f, 200.f))))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("after a later partial bounds update: maxTiles %d, %d tiles"), MaxTiles(Environment),
		Environment.NavMesh->GetNumActiveTiles()));
	TestEqual(TEXT("A later partial bounds update should keep the pool"), MaxTiles(Environment), SavedMaxTiles);
	TestEqual(TEXT("A later partial bounds update should keep the tiles"), Environment.NavMesh->GetNumActiveTiles(), SavedTiles);

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshTilePool_EmptySavedPoolFewerBoundsKept,
	"System.Navigation.NavMesh.TilePool.EmptySavedPoolFewerBoundsKept",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshTilePool_EmptySavedPoolFewerBoundsKept::RunTest(const FString& Parameters)
{
	using namespace UE::Navigation::NavMeshTilePoolTest;
	FNavMeshTestEnvironment Environment;
	if (!SetupResizable(*this, Environment))
	{
		return false;
	}

	const int32 SavedMaxTiles = MaxTiles(Environment);
	const int32 SavedTiles = Environment.NavMesh->GetNumActiveTiles();

	// The test floor's tiles in a navigation data chunk, as the World Partition navigation builder stores a cell's: its chunk
	// actor collects a copy of every tile in the query bounds, with its tile cache layer
	ANavigationDataChunkActor* ChunkActor = Environment.World->SpawnActor<ANavigationDataChunkActor>();
	if (!ChunkActor)
	{
		AddError(TEXT("Failed to spawn ANavigationDataChunkActor"));
		return false;
	}
	FBox TilesBounds(ForceInit);
	ChunkActor->CollectNavData(Environment.NavMesh->GetNavMeshBounds(), TilesBounds);
	ChunkActor->SetDataChunkActorBounds(TilesBounds);
	URecastNavMeshDataChunk* Chunk = nullptr;
	for (UNavigationDataChunk* DataChunk : ChunkActor->GetNavDataChunk())
	{
		if (DataChunk && DataChunk->NavigationDataName == Environment.NavMesh->GetFName())
		{
			Chunk = Cast<URecastNavMeshDataChunk>(DataChunk);
		}
	}
	if (!Chunk || Chunk->GetNumTiles() != SavedTiles)
	{
		AddError(FString::Printf(TEXT("The navigation data chunk should hold the test floor's %d tiles; it holds %d"), SavedTiles,
			Chunk ? Chunk->GetNumTiles() : 0));
		return false;
	}

	// The pool without tiles and the chunk's tiles not attached, as a World Partition level loads them: the navmesh saves its
	// pool without tiles, and a loaded chunk attaches its tiles only when its actor is added to the world
	if (!RemoveAllTiles(*this, Environment))
	{
		return false;
	}
	for (FRecastTileData& Tile : Chunk->GetMutableTiles())
	{
		Tile.bAttached = false;
	}
	const dtNavMesh* SavedPool = Environment.NavMesh->GetRecastMesh();

	// The generator's init with only a small part of the bounds registered (a level still streaming in): the count calculated
	// from them needs fewer tiles, and fewer tile bits, than the empty pool holds. Recreated for that count, the pool could not
	// hold the chunk tiles outside those bounds, so it is kept.
	if (!ReinitWithBounds(*this, Environment, SmallBounds()))
	{
		return false;
	}
	const bool bSamePool = Environment.NavMesh->GetRecastMesh() == SavedPool;
	AddInfo(FString::Printf(TEXT("saved maxTiles %d, emptied of its %d tiles; after the generator's init with smaller bounds: maxTiles %d (%s)"),
		SavedMaxTiles, SavedTiles, MaxTiles(Environment), bSamePool ? TEXT("the same pool") : TEXT("a new pool")));
	TestEqual(TEXT("The saved tile pool should keep its size"), MaxTiles(Environment), SavedMaxTiles);
	TestTrue(TEXT("The saved tile pool should not be recreated"), bSamePool);
	TestEqual(TEXT("The pool should hold no tiles before the chunk is added"), Environment.NavMesh->GetNumActiveTiles(), 0);

	// The chunk added to the world, as its actor adds it when it loads (from PostLoad in the editor, from BeginPlay in a game):
	// every tile attaches to the pool, those outside the small bounds too
	Environment.NavSys->AddNavigationDataChunk(*ChunkActor);
	int32 AttachedTiles = 0;
	for (const FRecastTileData& Tile : Chunk->GetTiles())
	{
		AttachedTiles += Tile.bAttached ? 1 : 0;
	}
	AddInfo(FString::Printf(TEXT("after the chunk is added: %d of its %d tiles attached, maxTiles %d"), AttachedTiles,
		Chunk->GetNumTiles(), MaxTiles(Environment)));
	TestEqual(TEXT("Every chunk tile should attach"), AttachedTiles, Chunk->GetNumTiles());
	TestTrue(TEXT("The origin should be on the navmesh"), Environment.IsPointOnNavMesh(Environment.NavMeshOrigin));
	const FVector Far = Environment.NavMeshOrigin + FVector(1500.f, -1500.f, 0.f);
	TestTrue(TEXT("A point outside the small bounds should be on the navmesh"), Environment.IsPointOnNavMesh(Far));

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshTilePool_NotWorldPartitionedFollowsBounds,
	"System.Navigation.NavMesh.TilePool.NotWorldPartitionedFollowsBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshTilePool_NotWorldPartitionedFollowsBounds::RunTest(const FString& Parameters)
{
	using namespace UE::Navigation::NavMeshTilePoolTest;
	FNavMeshTestEnvironment Environment;
	if (!SetupResizable(*this, Environment, /*bWorldPartitioned*/ false))
	{
		return false;
	}

	// A navmesh that holds its own tiles keeps following its bounds, as before: smaller bounds at init recreate it smaller
	const int32 SavedMaxTiles = MaxTiles(Environment);
	if (!ReinitWithBounds(*this, Environment, SmallBounds()))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("saved maxTiles %d; after the generator's init with smaller bounds: maxTiles %d"), SavedMaxTiles,
		MaxTiles(Environment)));
	TestTrue(TEXT("A navmesh that is not World Partition should be recreated for its smaller bounds"), MaxTiles(Environment) < SavedMaxTiles);

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshTilePool_SameBoundsKeepsSavedNavMesh,
	"System.Navigation.NavMesh.TilePool.SameBoundsKeepsSavedNavMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshTilePool_SameBoundsKeepsSavedNavMesh::RunTest(const FString& Parameters)
{
	using namespace UE::Navigation::NavMeshTilePoolTest;
	FNavMeshTestEnvironment Environment;
	if (!SetupResizable(*this, Environment))
	{
		return false;
	}

	const int32 SavedMaxTiles = MaxTiles(Environment);
	const int32 SavedTiles = Environment.NavMesh->GetNumActiveTiles();
	const FVector Half = Environment.FloorHalfExtent;
	if (!ReinitWithBounds(*this, Environment, FBox(FVector(-Half.X, -Half.Y, -200.f), FVector(Half.X, Half.Y, 200.f))))
	{
		return false;
	}

	TestEqual(TEXT("The saved tile pool should be kept"), MaxTiles(Environment), SavedMaxTiles);
	TestEqual(TEXT("The saved tiles should be kept"), Environment.NavMesh->GetNumActiveTiles(), SavedTiles);
	TestTrue(TEXT("The origin should be on the navmesh"), Environment.IsPointOnNavMesh(Environment.NavMeshOrigin));

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshTilePool_LargerBoundsRecreateNavMesh,
	"System.Navigation.NavMesh.TilePool.LargerBoundsRecreateNavMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshTilePool_LargerBoundsRecreateNavMesh::RunTest(const FString& Parameters)
{
	using namespace UE::Navigation::NavMeshTilePoolTest;
	FNavMeshTestEnvironment Environment;
	if (!SetupResizable(*this, Environment))
	{
		return false;
	}

	const int32 SavedMaxTiles = MaxTiles(Environment);

	// Bounds that need more tile bits than the navmesh holds: it cannot hold them, so the generator recreates it bigger
	if (!ReinitWithBounds(*this, Environment, FBox(FVector(-10000.f, -10000.f, -200.f), FVector(10000.f, 10000.f, 200.f))))
	{
		return false;
	}

	AddInfo(FString::Printf(TEXT("saved maxTiles %d; after the generator's init with larger bounds: maxTiles %d"),
		SavedMaxTiles, MaxTiles(Environment)));
	TestTrue(TEXT("The navmesh should be recreated with a larger tile pool"), MaxTiles(Environment) > SavedMaxTiles);

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshTilePool_MoreTilesWithinBitWidthRecreateEmptyPool,
	"System.Navigation.NavMesh.TilePool.MoreTilesWithinBitWidthRecreateEmptyPool",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshTilePool_MoreTilesWithinBitWidthRecreateEmptyPool::RunTest(const FString& Parameters)
{
	using namespace UE::Navigation::NavMeshTilePoolTest;
	FNavMeshTestEnvironment Environment;
	if (!SetupResizable(*this, Environment))
	{
		return false;
	}

	const int32 SavedMaxTiles = MaxTiles(Environment);
	const int32 SavedTiles = Environment.NavMesh->GetNumActiveTiles();

	// Bounds one tile wider than the test floor's: they need more tiles than the saved pool holds, within its tile bits (90
	// against 75 at the default tile size)
	const FVector Half = Environment.FloorHalfExtent;
	const FVector::FReal TileSize = Environment.NavMesh->GetRecastMesh()->getParams()->tileWidth;
	const FBox WiderBounds(FVector(-Half.X, -Half.Y, -200.f), FVector(Half.X + TileSize, Half.Y, 200.f));

	// The generator constructed again while the pool holds tiles (in a level, tiles streamed chunks attached): recreating the
	// pool would drop them, so a count within its tile bits keeps it, as before
	if (!ReinitWithBounds(*this, Environment, WiderBounds))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("saved maxTiles %d with %d tiles; after the generator's init with bounds one tile wider: maxTiles %d, %d tiles"),
		SavedMaxTiles, SavedTiles, MaxTiles(Environment), Environment.NavMesh->GetNumActiveTiles()));
	TestEqual(TEXT("A pool that holds tiles should be kept for a count within its tile bits"), MaxTiles(Environment), SavedMaxTiles);
	TestEqual(TEXT("Its tiles should be kept"), Environment.NavMesh->GetNumActiveTiles(), SavedTiles);

	// The same pool without tiles, as a World Partition level loads it: the generator's init recreates it for the tiles the
	// bounds need, which drops nothing (a count within its tile bits kept it before, and the chunk tiles past its count could
	// not attach)
	if (!RemoveAllTiles(*this, Environment) || !ReinitWithBounds(*this, Environment, WiderBounds))
	{
		return false;
	}
	const int32 RecreatedMaxTiles = MaxTiles(Environment);
	AddInfo(FString::Printf(TEXT("the same pool without tiles, as a World Partition level loads it; after the generator's init with the same bounds: maxTiles %d"),
		RecreatedMaxTiles));
	TestTrue(TEXT("A pool without tiles should be recreated for bounds that need more tiles than it holds"), RecreatedMaxTiles > SavedMaxTiles);
	TestEqual(TEXT("The bounds should need more tiles within the saved pool's tile bits (the case this test covers)"),
		static_cast<int32>(FMath::CeilLogTwo(static_cast<uint32>(RecreatedMaxTiles))), static_cast<int32>(FMath::CeilLogTwo(static_cast<uint32>(SavedMaxTiles))));

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshTilePool_PoolAtTileLimitKeptOnBoundsUpdate,
	"System.Navigation.NavMesh.TilePool.PoolAtTileLimitKeptOnBoundsUpdate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshTilePool_PoolAtTileLimitKeptOnBoundsUpdate::RunTest(const FString& Parameters)
{
	using namespace UE::Navigation::NavMeshTilePoolTest;
	FNavMeshTestEnvironment Environment;
	// Built first as a navmesh that holds its own tiles: a World Partition navmesh's generator builds only its active tiles
	// (those of streamed chunks in a level), so a rebuild of the test floor as one would leave the pool empty
	if (!SetupResizable(*this, Environment, /*bWorldPartitioned*/ false))
	{
		return false;
	}

	// A tile hard limit below what the test floor's bounds need, so the pool is built at the limit, as for a level whose bounds
	// need more tiles than the limit (at the default limit of 2^20 tiles that takes bounds several kilometres across and a pool
	// of about 170 MiB). It is set one below a power of two, so the tile bits do not depend on float rounding at an exact power.
	const int32 FloorMaxTiles = MaxTiles(Environment);
	Environment.NavMesh->TileNumberHardLimit = static_cast<int32>(FMath::RoundUpToPowerOfTwo(static_cast<uint32>(FloorMaxTiles)) / 2) - 1;
	const int32 Limit = TileLimit(Environment);
	if (Limit >= FloorMaxTiles)
	{
		AddError(FString::Printf(TEXT("The tile limit (%d) should be below the test floor's saved pool (%d)"), Limit, FloorMaxTiles));
		return false;
	}

	// CalcNavMeshProperties logs this each time it sizes a pool for bounds over the limit
	AddExpectedErrorPlain(TEXT("Navmesh bounds are too large!"), EAutomationExpectedErrorFlags::Contains, 0);
	Environment.NavSys->Build();
	const int32 TilesAtLimit = Environment.NavMesh->GetNumActiveTiles();
	AddInfo(FString::Printf(TEXT("tile limit %d (TileNumberHardLimit %d), below the floor's saved pool of %d; after the rebuild: maxTiles %d, %d tiles"),
		Limit, Environment.NavMesh->TileNumberHardLimit, FloorMaxTiles, MaxTiles(Environment), TilesAtLimit));
	if (MaxTiles(Environment) != Limit || TilesAtLimit <= 0)
	{
		AddError(FString::Printf(TEXT("The rebuilt pool should be at the tile limit (%d) and hold tiles: maxTiles %d, %d tiles"),
			Limit, MaxTiles(Environment), TilesAtLimit));
		return false;
	}

	// Then made a World Partition navmesh, with its generator constructed again for it (the pool at the limit is kept)
	Environment.NavMesh->bIsWorldPartitioned = true;
	Environment.NavMesh->ConditionalConstructGenerator();
	if (MaxTiles(Environment) != Limit || Environment.NavMesh->GetNumActiveTiles() != TilesAtLimit)
	{
		AddError(FString::Printf(TEXT("The generator's init should keep the pool at the tile limit: maxTiles %d, %d tiles"),
			MaxTiles(Environment), Environment.NavMesh->GetNumActiveTiles()));
		return false;
	}

	// A later bounds update, with building unlocked, whose bounds still need more tiles than the limit: the pool at the limit
	// is kept with its tiles (the unclamped count never matched it before, so every bounds update freed the navmesh and
	// rebuilt it at the same size). The generator's version goes up each time it builds a new pool.
	const FRecastNavMeshGenerator* Generator = static_cast<const FRecastNavMeshGenerator*>(Environment.NavMesh->GetGenerator());
	if (!Generator)
	{
		AddError(TEXT("The test navmesh has no generator"));
		return false;
	}
	const uint32 PoolVersion = Generator->GetVersion();
	const FVector Half = Environment.FloorHalfExtent;
	if (!SetBounds(*this, Environment, FBox(FVector(-Half.X - 100.f, -Half.Y - 100.f, -200.f), FVector(Half.X + 100.f, Half.Y + 100.f, 200.f))))
	{
		return false;
	}
	AddInfo(FString::Printf(TEXT("after a later bounds update that still needs more tiles than the limit: maxTiles %d, %d tiles, pool version %u (was %u)"),
		MaxTiles(Environment), Environment.NavMesh->GetNumActiveTiles(), Generator->GetVersion(), PoolVersion));
	TestEqual(TEXT("The pool at the tile limit should not be built again"), static_cast<int64>(Generator->GetVersion()), static_cast<int64>(PoolVersion));
	TestEqual(TEXT("The pool at the tile limit should be kept"), MaxTiles(Environment), Limit);
	TestEqual(TEXT("Its tiles should be kept"), Environment.NavMesh->GetNumActiveTiles(), TilesAtLimit);
	TestTrue(TEXT("The origin should still be on the navmesh"), Environment.IsPointOnNavMesh(Environment.NavMeshOrigin));

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNavMeshTilePool_PoolMemory,
	"System.Navigation.NavMesh.TilePool.PoolMemory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNavMeshTilePool_PoolMemory::RunTest(const FString& Parameters)
{
	using namespace UE::Navigation::NavMeshTilePoolTest;
	// What keeping a saved tile pool costs before any tile is added (dtNavMesh::init), for pool sizes seen in a report
	// (303960 tiles saved for a World Partition level) and for the fixed pool recommended for such levels (4096)
	for (const int32 Tiles : { 36, 4096, 303960 })
	{
		AddInfo(FString::Printf(TEXT("tile pool of %d tiles: %lld bytes (%.1f MiB; sizeof(dtMeshTile) %d)"),
			Tiles, PoolBytes(Tiles), double(PoolBytes(Tiles)) / (1024.0 * 1024.0), int32(sizeof(dtMeshTile))));
	}
	TestTrue(TEXT("A larger pool costs more"), PoolBytes(303960) > PoolBytes(4096));
	return !HasAnyErrors();
}

#endif // WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
