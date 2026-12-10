// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "RHIResources.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

struct FShaderFormatChunksDXBC
{
	bool bIsNative = false;
	
	/** SRT */
	FShaderResourceTable ResourceTable;
	
	/** Optional, raytracing headers */
	struct
	{
		FString RayEntryPoint;
		FString RayAnyHitEntryPoint;
		FString RayIntersectionEntryPoint;
		FString RayTracingExports;
		uint32 RayTracingPayloadType;
		uint32 RayTracingPayloadSize;
	} RaytracingHeader;

	/** Chunks */
	TConstArrayView<uint8> ShaderChunk;
	TConstArrayView<uint8> OptionalChunk;
};

static void DecomposeShaderChunksDXBC(TConstArrayView<uint8> Code, EShaderFrequency Frequency, FShaderFormatChunksDXBC& Out)
{
	const uint8* Base = Code.GetData();
	const uint8* End  = Base + Code.Num();

	// Native blob?
	if (*reinterpret_cast<const int32*>(Base) == 'CBXD')
	{
		Out.bIsNative = true;
		Out.ShaderChunk = Code;
		return;
	}

	// Trailing optional data size
	int32 OptionalSize = reinterpret_cast<const int32*>(End)[-1];

	// Parse SRT
	FMemoryReaderView ArIn(Code, false);
	ArIn << Out.ResourceTable;
	
	// Parse RT header
	if (IsRayTracingShaderFrequency(Frequency))
	{
		ArIn << Out.RaytracingHeader.RayEntryPoint;
		ArIn << Out.RaytracingHeader.RayAnyHitEntryPoint;
		ArIn << Out.RaytracingHeader.RayIntersectionEntryPoint;
		ArIn << Out.RaytracingHeader.RayTracingPayloadType;
		ArIn << Out.RaytracingHeader.RayTracingPayloadSize;
	}

	// Current code offset
	const uint8* CodeStart = Base + ArIn.Tell();

	// Chunks
	Out.ShaderChunk   = TConstArrayView<uint8>(CodeStart, End - CodeStart - OptionalSize);
	Out.OptionalChunk = TConstArrayView<uint8>(End - OptionalSize, OptionalSize);
}

template<typename A>
static void ComposeShaderChunksDXBC(FShaderFormatChunksDXBC& Chunks, EShaderFrequency Frequency, TArray<uint8, A>& Out)
{
	// Native?
	if (Chunks.bIsNative)
	{
		Out.Append(Chunks.ShaderChunk.GetData(), Chunks.ShaderChunk.Num());
		return;
	}

	// SRT
	FMemoryWriter ArOut(Out);
	ArOut << Chunks.ResourceTable;
	
	// RT header
	if (IsRayTracingShaderFrequency(Frequency))
	{
		ArOut << Chunks.RaytracingHeader.RayEntryPoint;
		ArOut << Chunks.RaytracingHeader.RayAnyHitEntryPoint;
		ArOut << Chunks.RaytracingHeader.RayIntersectionEntryPoint;
		ArOut << Chunks.RaytracingHeader.RayTracingPayloadType;
		ArOut << Chunks.RaytracingHeader.RayTracingPayloadSize;
	}

	// Shader code
	Out.Append(Chunks.ShaderChunk.GetData(), Chunks.ShaderChunk.Num());

	// Optional data + trailing size
	Out.Append(Chunks.OptionalChunk.GetData(), Chunks.OptionalChunk.Num());
}
