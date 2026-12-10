// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HLODStats.generated.h"


struct FWorldPartitionHLODStats
{
	// Input
	static ENGINE_API const FName InputActorCount;
	static ENGINE_API const FName InputTriangleCount;
	static ENGINE_API const FName InputVertexCount;

	// Mesh
	static ENGINE_API const FName MeshInstanceCount;
	static ENGINE_API const FName MeshNaniteTriangleCount;
	static ENGINE_API const FName MeshNaniteVertexCount;
	static ENGINE_API const FName MeshTriangleCount;
	static ENGINE_API const FName MeshVertexCount;
	static ENGINE_API const FName MeshUVChannelCount;

	// Material
	static ENGINE_API const FName MaterialBaseColorTextureSize;
	static ENGINE_API const FName MaterialNormalTextureSize;
	static ENGINE_API const FName MaterialEmissiveTextureSize;
	static ENGINE_API const FName MaterialMetallicTextureSize;
	static ENGINE_API const FName MaterialRoughnessTextureSize;
	static ENGINE_API const FName MaterialSpecularTextureSize;
	
	// Memory
	static ENGINE_API const FName MemoryMeshResourceSizeBytes;
	static ENGINE_API const FName MemoryTexturesResourceSizeBytes;
	static ENGINE_API const FName MemoryDiskSizeBytes;

	// Build
	static ENGINE_API const FName BuildTimeLoadMilliseconds;
	static ENGINE_API const FName BuildTimeBuildMilliseconds;
	static ENGINE_API const FName BuildTimeTotalMilliseconds;

	/** Returns every stat above, in the order wp.Editor.HLOD.DumpStats writes them. */
	static ENGINE_API TConstArrayView<FName> GetStatNames();
};

/** Build statistics of an HLOD actor, as written by wp.Editor.HLOD.DumpStats. */
USTRUCT(BlueprintType)
struct FWorldPartitionHLODStatsEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "HLOD")
	FGuid ActorGuid;

	/** Actor label */
	UPROPERTY(BlueprintReadOnly, Category = "HLOD")
	FString Name;

	/** Asset name of the HLOD layer the actor was built from */
	UPROPERTY(BlueprintReadOnly, Category = "HLOD")
	FString HLODLayer;

	UPROPERTY(BlueprintReadOnly, Category = "HLOD")
	bool bIsSpatiallyLoaded = false;

	/** Short names of the actor's data layers */
	UPROPERTY(BlueprintReadOnly, Category = "HLOD")
	TArray<FString> DataLayers;

	/**
	 * Statistics by name (InputActorCount, MeshTriangleCount, MemoryDiskSizeBytes, BuildTimeTotalMilliseconds...), see FWorldPartitionHLODStats.
	 * Sizes are in bytes and times in milliseconds. Stats a build didn't record are 0, except MemoryDiskSizeBytes, which isn't recorded:
	 * it's the current size of the actor's package on disk, or -1 when that package is missing.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "HLOD")
	TMap<FName, int64> Stats;
};
