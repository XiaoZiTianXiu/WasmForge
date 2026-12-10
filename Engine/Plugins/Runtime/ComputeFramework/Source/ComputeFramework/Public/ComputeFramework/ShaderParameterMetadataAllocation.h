// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ChunkedArray.h"

#define UE_API COMPUTEFRAMEWORK_API

class FShaderParametersMetadata;

/** 
 * When we build FShaderParametersMetadata at runtime it can require that we allocate
 * additional data referenced but not owned by the FShaderParametersMetadata.
 * This structure tracks the allocations, and should be released only after we are
 * done with the associated FShaderParametersMetadata.
 */
struct FShaderParametersMetadataAllocations
{
	/** Allocated metadata. Should include the parent metadata allocation. */
	TArray<FShaderParametersMetadata*> ShaderParameterMetadatas;
	/** Allocated name dictionary. */
	TChunkedArray<FString, 512> Names;

	FShaderParametersMetadataAllocations() = default;
	FShaderParametersMetadataAllocations(FShaderParametersMetadataAllocations& Other) = delete;
	UE_API ~FShaderParametersMetadataAllocations();
};

#undef UE_API
