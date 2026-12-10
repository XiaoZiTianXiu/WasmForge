// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Box.h"
#include "Misc/Guid.h"
#include "Templates/SubclassOf.h"
#include "UObject/ObjectMacros.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/TopLevelAssetPath.h"

#include "WorldPartitionStreamingDescriptor.generated.h"

class AActor;
class FArchive;
struct FHierarchicalLogArchive;
class UWorld;
class UWorldPartition;

/** An actor a World Partition streaming cell streams. */
USTRUCT(MinimalAPI, BlueprintType)
struct FWorldPartitionStreamingDescriptorActor
{
	GENERATED_BODY()

	/** Blueprint class of the actor; empty when the actor's class is native, see NativeClass */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FTopLevelAssetPath BaseClass;

	/** Native class of the actor, or of its Blueprint class */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FTopLevelAssetPath NativeClass;

	/** Actor full path, in the level the actor is saved in, not in the cell's level */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FSoftObjectPath Path;

	/** Actor package on disk, which holds the actor and is loaded with the cell */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FName Package;

	/** Guid of the actor, or of the actor instance for actors of level instances */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FGuid ActorGuid;

#if WITH_EDITOR
	ENGINE_API void DumpStateLog(FHierarchicalLogArchive& Ar);
#endif
};

/** A World Partition streaming cell: a level the runtime streams in and out with its actors. */
USTRUCT(MinimalAPI, BlueprintType)
struct FWorldPartitionStreamingDescriptorCell
{
	GENERATED_BODY()

	/** The cell bounds, not necessarily the same size for all cells */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FBox Bounds = FBox(ForceInit);

	/** The bounds of the cell's actors, which can extend past the cell bounds; streaming sources load the cell when within the grid's LoadingRange of these bounds */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FBox ContentBounds = FBox(ForceInit);

	/** If this cell is always loaded or not */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	bool bIsAlwaysLoaded = false;

	/** If this cell is spatially loaded or not */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	bool bIsSpatiallyLoaded = false;

	/** If this cell is an HLOD cell */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	bool bIsHLOD = false;

	/** Content bundle this cell belongs to, if any (invalid if none) */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FGuid ContentBundleID;

	/** Short names of the cell's data layers; a name that doesn't resolve to a data layer instance is kept as is */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	TArray<FName> DataLayers;

	/** Whether this cell's data layers leave it initially loaded, combined per the world's DataLayersLogicOperator
	 *  over each layer's authored initial state. True if DataLayers is empty or none resolve. Doesn't account for
	 *  External Data Layer (EDL) runtime activation gating. */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	bool bDataLayersInitiallyLoaded = true;

	/** Actors in this cell */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	TArray<FWorldPartitionStreamingDescriptorActor> Actors;

	/** Package name of the cell's level, which identifies the cell */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FName CellPackage;

	/** Human-readable name for display; use CellPackage to identify cells */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FString DebugName;

#if WITH_EDITOR
	ENGINE_API void DumpStateLog(FHierarchicalLogArchive& Ar);
#endif
};

/** A World Partition runtime grid (runtime partition) and its streaming cells. */
USTRUCT(MinimalAPI, BlueprintType)
struct FWorldPartitionStreamingDescriptorGrid
{
	GENERATED_BODY()

	/** Name of this grid */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FName Name;

	/** Bounds of this grid */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	FBox Bounds = FBox(ForceInit);

	/** If set (over zero), represents the cell size of the grid, in centimeters.
	 *  Cells of the grid's higher levels, which hold larger actors, are bigger: a cell's Bounds give its own extent. */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	int32 CellSize = 0;

	/** If set (over zero), represents the default loading range of the grid, in centimeters */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	int32 LoadingRange = 0;

	/** Streaming cells of this grid */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	TArray<FWorldPartitionStreamingDescriptorCell> StreamingCells;

	/** Package paths of the external streaming objects, from content bundles and External Data Layers, that add cells to this grid */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	TArray<FString> ExternalStreamingObjects;

#if WITH_EDITOR
	ENGINE_API void DumpStateLog(FHierarchicalLogArchive& Ar);
#endif
};

/**
 * Streaming layout of a partitioned world: its runtime grids, their cells and the actors each cell streams, as a cook generates it.
 * Cooks export it as CSV, and tools such as memory estimators and spatial metrics read it; cells are identified by CellPackage.
 */
USTRUCT(MinimalAPI, BlueprintType)
struct FWorldPartitionStreamingDescriptor
{
	GENERATED_BODY()

	/** Streaming grids */
	UPROPERTY(BlueprintReadOnly, Category = "World Partition")
	TArray<FWorldPartitionStreamingDescriptorGrid> StreamingGrids;

#if WITH_EDITOR
	struct FStreamingDescriptorParams
	{
		TArray<TSubclassOf<AActor>> FilteredClasses;
	};

	ENGINE_API void DumpStateLog(FHierarchicalLogArchive& Ar);

	/** Simulates a cook session on InWorld to populate OutStreamingDescriptor.
	 *  @param InWorld Non-null world to simulate.
	 *  @param OutStreamingDescriptor Populated on success.
	 *  @param Params FilteredClasses excludes actor classes (and subclasses) from generation.
	 *  @return false if InWorld has no world partition, the cook simulation couldn't start or gather the packages to cook, or no runtime hash was available after simulation. */
	ENGINE_API static bool GenerateStreamingDescriptor(UWorld* InWorld, FWorldPartitionStreamingDescriptor& OutStreamingDescriptor, const FStreamingDescriptorParams& Params = FStreamingDescriptorParams());

	/** Populates OutStreamingDescriptor from an already-generated runtime hash.
	 *  @param WorldPartition Partition to extract from.
	 *  @param OutStreamingDescriptor Populated on success.
	 *  @return false if WorldPartition is null or has no runtime hash. */
	ENGINE_API static bool BuildFromRuntimeHash(UWorldPartition* WorldPartition, FWorldPartitionStreamingDescriptor& OutStreamingDescriptor);

	/** Serializes the descriptor as CSV, one row per cell.
	 *  @param Ar Archive written to. */
	ENGINE_API void WriteStreamingCellsCsv(FArchive& Ar) const;

	struct FGeneratedPackage
	{
		FName PackagePathName;
		bool bIsLevelPackage = false;

		bool operator==(const FGeneratedPackage&) const = default;
		FString ToString() { return PackagePathName.ToString(); }
	};

	/** Lists, per plugin, the packages a cook of InWorld would generate, from GenerateStreamingDescriptor.
	 *  @param InWorld Non-null world to simulate.
	 *  @param OutPluginPackages Populated on success.
	 *  @return false when GenerateStreamingDescriptor fails. */
	ENGINE_API static bool GenerateWorldPluginPackagesList(UWorld* InWorld, TMap<FName, TArray<FGeneratedPackage>>& OutPluginPackages);
#endif
};
