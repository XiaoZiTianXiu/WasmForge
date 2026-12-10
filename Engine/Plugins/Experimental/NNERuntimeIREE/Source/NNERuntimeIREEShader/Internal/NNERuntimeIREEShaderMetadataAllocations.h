// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#ifdef WITH_NNE_RUNTIME_IREE_SHADER

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "ShaderParameterMetadata.h"
#include "Templates/UniquePtr.h"

struct NNERUNTIMEIREESHADER_API FNNERuntimeIREEShaderParametersMetadataAllocations
{
	/** Allocated metadata. Should include the parent metadata allocation. */
	TUniquePtr<FShaderParametersMetadata> ShaderParameterMetadatas;
	/** Allocated name dictionary. */
	TArray<FString> Names;

	FNNERuntimeIREEShaderParametersMetadataAllocations() = default;
	FNNERuntimeIREEShaderParametersMetadataAllocations(FNNERuntimeIREEShaderParametersMetadataAllocations& Other) = delete;

	~FNNERuntimeIREEShaderParametersMetadataAllocations();
};

#endif // WITH_NNE_RUNTIME_IREE_SHADER