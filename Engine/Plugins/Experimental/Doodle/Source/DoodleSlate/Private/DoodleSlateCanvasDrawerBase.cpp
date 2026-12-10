// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSlateCanvasDrawerBase.h"
#include "Containers/Map.h"
#include "Geometry/DoodleGeoScene.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

/** Returns true if the chunks of the scene hold its primitives one after the other, each chunk with the data of every primitive it holds */
bool AreChunksConsistent(const FGeometryScene& InGeometryScene)
{
	if (InGeometryScene.ChunkPrimitiveStarts.Num() != InGeometryScene.Chunks.Num())
	{
		return false;
	}

	int32 PrimitiveStart = 0;
	for (int32 ChunkIndex = 0; ChunkIndex < InGeometryScene.Chunks.Num(); ++ChunkIndex)
	{
		if (InGeometryScene.ChunkPrimitiveStarts[ChunkIndex] != PrimitiveStart)
		{
			return false;
		}

		const FGeometrySceneChunk& Chunk = *InGeometryScene.Chunks[ChunkIndex];
		const int32 PrimitiveCount = Chunk.Num();

		const bool bHasPrimitiveData = Chunk.PrimitiveColors.Num() == PrimitiveCount
			&& Chunk.PrimitiveVertexStarts.Num() == PrimitiveCount
			&& Chunk.PrimitiveFillVertexStarts.Num() == PrimitiveCount
			&& Chunk.PrimitiveTriangleStarts.Num() == PrimitiveCount;

		if (!bHasPrimitiveData)
		{
			return false;
		}

		PrimitiveStart += PrimitiveCount;
	}

	return PrimitiveStart == InGeometryScene.PrimitiveCount;
}

} // Anonymous namespace
} // Private

FSlateCanvasDrawerBase::FSlateCanvasDrawerBase()
	: GeometryScene(MakeShared<FGeometryScene>())
	, GeometryErase(MakeShared<FGeometrySceneErase>())
	, ChunkBuffers(MakeShared<TArray<FGeometryChunkBuffers>>())
{
}

void FSlateCanvasDrawerBase::SetGeometryErase_RenderThread(TSharedRef<const FGeometrySceneErase> InGeometryErase)
{
	if (!ensureMsgf(!bGeometrySceneGuard, TEXT("Tried to set GeometryErase while it is being processed by another function in this drawer")))
	{
		return;
	}

	GeometryErase = MoveTemp(InGeometryErase);
	GeometryEraseBuffers = FGeometryEraseBuffers();
	bGeometryEraseUploaded = false;
	++DrawChangeId;
}

void FSlateCanvasDrawerBase::SetDrawParams_RenderThread(FSlateSceneDrawParams InDrawParams)
{
	{
		// Avoid redrawing if only global opacity changed
		TGuardValue<float> GlobalOpacityGuard(InDrawParams.GlobalOpacity, DrawParams.GlobalOpacity);
		if (!InDrawParams.Equals(DrawParams))
		{
			++DrawChangeId;
		}
	}

	DrawParams = MoveTemp(InDrawParams);
}

void FSlateCanvasDrawerBase::SetGeometryScene_RenderThread(TSharedRef<const FGeometryScene> InGeometryScene, TArray<FTransform2f> InPrimitiveTransforms)
{
	// Guard against unexpected re-entry when using the GeometryScene. bGeometrySceneGuard is expected to always return false here.
	if (!ensureMsgf(!bGeometrySceneGuard, TEXT("Tried to set GeometryScene while it is being processed by another function in this drawer")))
	{
		return;
	}

	// Uploading and drawing a chunk read the data of each of its primitives and the transform at its place in the scene, which would be out of bounds otherwise
	if (!ensureMsgf(Private::AreChunksConsistent(*InGeometryScene)
		, TEXT("Tried to set a GeometryScene whose %d chunks don't hold its %d primitives one after the other, each with its data")
		, InGeometryScene->Chunks.Num()
		, InGeometryScene->PrimitiveCount))
	{
		return;
	}

	// Every vertex looks up the transform of its primitive, so fewer transforms than primitives would be read out of bounds
	if (!ensureMsgf(InPrimitiveTransforms.Num() == InGeometryScene->PrimitiveCount
		, TEXT("Tried to set a GeometryScene with %d primitives against %d primitive transforms")
		, InGeometryScene->PrimitiveCount
		, InPrimitiveTransforms.Num()))
	{
		return;
	}

	// The buffers of a chunk the new scene still has are kept, so only the new chunks are uploaded
	TMap<const FGeometrySceneChunk*, const FGeometryChunkBuffers*> KeptBuffers;
	KeptBuffers.Reserve(ChunkBuffers->Num());
	for (int32 ChunkIndex = 0; ChunkIndex < ChunkBuffers->Num() && GeometryScene->Chunks.IsValidIndex(ChunkIndex); ++ChunkIndex)
	{
		const FGeometryChunkBuffers& Buffers = (*ChunkBuffers)[ChunkIndex];
		if (Buffers.IsValid())
		{
			KeptBuffers.Add(&GeometryScene->Chunks[ChunkIndex].Get(), &Buffers);
		}
	}

	// Passes still to run can read the last array, so the kept buffers are copied into a new one
	const TSharedRef<TArray<FGeometryChunkBuffers>> NewChunkBuffers = MakeShared<TArray<FGeometryChunkBuffers>>();
	NewChunkBuffers->SetNum(InGeometryScene->Chunks.Num());
	for (int32 ChunkIndex = 0; ChunkIndex < NewChunkBuffers->Num(); ++ChunkIndex)
	{
		if (const FGeometryChunkBuffers* const* Buffers = KeptBuffers.Find(&InGeometryScene->Chunks[ChunkIndex].Get()))
		{
			(*NewChunkBuffers)[ChunkIndex] = **Buffers;
		}
	}

	GeometryScene = MoveTemp(InGeometryScene);
	ChunkBuffers = NewChunkBuffers;
	bChunkBuffersUploaded = false;

	PrimitiveTransforms = MoveTemp(InPrimitiveTransforms);
	PrimitiveTransformsBuffer.SafeRelease();
	++DrawChangeId;
}

void FSlateCanvasDrawerBase::SetPrimitiveTransforms_RenderThread(TArray<FTransform2f> InPrimitiveTransforms)
{
	if (!ensureMsgf(!bGeometrySceneGuard, TEXT("Tried to set PrimitiveTransforms while GeometryScene is being processed by another function in this drawer")))
	{
		return;
	}

	if (!ensureMsgf(InPrimitiveTransforms.Num() == GeometryScene->PrimitiveCount
		, TEXT("Tried to set %d primitive transforms against a GeometryScene with %d primitives")
		, InPrimitiveTransforms.Num()
		, GeometryScene->PrimitiveCount))
	{
		return;
	}

	PrimitiveTransforms = MoveTemp(InPrimitiveTransforms);
	PrimitiveTransformsBuffer.SafeRelease();
	++DrawChangeId;
}

TSharedRef<const TArray<FGeometryChunkBuffers>> FSlateCanvasDrawerBase::GetGeometrySceneBuffers_RenderThread(FRHICommandListBase& InRHICmdList)
{
	if (bChunkBuffersUploaded)
	{
		return ChunkBuffers;
	}
	bChunkBuffersUploaded = true;

	// No pass has read this array yet, so the new chunks are uploaded into it
	TArray<FGeometryChunkBuffers>& Buffers = *ChunkBuffers;

	TArray<int32> NewChunkIndices;
	TArray<const FGeometrySceneChunk*> NewChunks;
	NewChunkIndices.Reserve(Buffers.Num());
	NewChunks.Reserve(Buffers.Num());
	for (int32 ChunkIndex = 0; ChunkIndex < Buffers.Num(); ++ChunkIndex)
	{
		if (!Buffers[ChunkIndex].IsValid())
		{
			NewChunkIndices.Add(ChunkIndex);
			NewChunks.Add(&GeometryScene->Chunks[ChunkIndex].Get());
		}
	}

	TArray<FGeometryChunkBuffers> NewBuffers = CreateGeometryChunkBuffers(InRHICmdList, NewChunks);
	for (int32 NewIndex = 0; NewIndex < NewChunkIndices.Num(); ++NewIndex)
	{
		Buffers[NewChunkIndices[NewIndex]] = MoveTemp(NewBuffers[NewIndex]);
	}
	return ChunkBuffers;
}

const FGeometryEraseBuffers& FSlateCanvasDrawerBase::GetGeometryEraseBuffers_RenderThread(FRHICommandListBase& InRHICmdList)
{
	// Erase data that erases nothing stays without buffers, so it is only tried once
	if (!bGeometryEraseUploaded)
	{
		GeometryEraseBuffers = CreateGeometryEraseBuffers(InRHICmdList, GeometryErase.Get());
		bGeometryEraseUploaded = true;
	}
	return GeometryEraseBuffers;
}

const FShaderResourceViewRHIRef& FSlateCanvasDrawerBase::GetPrimitiveTransformsBuffer_RenderThread(FRHICommandListBase& InRHICmdList)
{
	if (!PrimitiveTransformsBuffer.IsValid())
	{
		PrimitiveTransformsBuffer = CreatePrimitiveTransformsBuffer(InRHICmdList, PrimitiveTransforms);
	}
	return PrimitiveTransformsBuffer;
}

} // UE::Doodle
