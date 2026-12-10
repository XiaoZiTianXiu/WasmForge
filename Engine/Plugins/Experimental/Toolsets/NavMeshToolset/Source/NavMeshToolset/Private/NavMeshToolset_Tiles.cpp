// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_RECAST

#include "NavMeshToolset.h"

#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavMeshToolsetResolver.h"

FNavMeshToolsetTileInfo UNavMeshToolset::GetTileInfo(
	const FVector Location, ANavigationData* const NavData, const FName AgentName, UWorld* const World)
{
	FNavMeshToolsetTileInfo Info;

	UNavigationSystemV1* const NavSys = NavMeshToolset::ResolveNavSystem(World);
	if (!NavSys)
	{
		return Info;
	}

	ARecastNavMesh* const Navmesh = NavMeshToolset::ResolveRecastNavMesh(*NavSys, NavData, AgentName);
	if (!Navmesh)
	{
		return Info;
	}

	int32 TileX = 0;
	int32 TileY = 0;
	if (!Navmesh->GetNavMeshTileXY(Location, TileX, TileY))
	{
		// bValid stays false: (0,0) is a real tile, so the defaults must not read as a report.
		return Info;
	}

	Info.bValid = true;
	Info.TileX = TileX;
	Info.TileY = TileY;
	const FIntPoint Coord(TileX, TileY);
	Info.CoordBounds = Navmesh->GetNavMeshTileBoundsFromCoord(Coord);
	Info.BuildState = NavMeshToolset::ConvertTileBuildState(Navmesh->GetTileBuildState(Coord));
	Info.bInActiveSet = Navmesh->GetActiveTileSet().Contains(Coord);

	TArray<FNavTileRef> TileRefs;
	Navmesh->GetNavMeshTilesAt(TileX, TileY, TileRefs);
	for (const FNavTileRef& TileRef : TileRefs)
	{
		FNavMeshToolsetTileLayerInfo& Layer = Info.Layers.AddDefaulted_GetRef();

		int32 RefX = 0;
		int32 RefY = 0;
		int32 RefLayer = 0;
		if (Navmesh->GetNavMeshTileXY(TileRef, RefX, RefY, RefLayer))
		{
			Layer.Layer = RefLayer;
		}

		TArray<FNavPoly> Polys;
		if (Navmesh->GetPolysInTile(TileRef, Polys))
		{
			Layer.PolyCount = Polys.Num();
		}

		Layer.Bounds = Navmesh->GetNavMeshTileBounds(TileRef);

		ENavigationDataResolution Resolution = ENavigationDataResolution::Default;
		if (Navmesh->GetNavmeshTileResolution(TileRef, Resolution))
		{
			Layer.Resolution = Resolution;
		}
	}

	return Info;
}

#endif
