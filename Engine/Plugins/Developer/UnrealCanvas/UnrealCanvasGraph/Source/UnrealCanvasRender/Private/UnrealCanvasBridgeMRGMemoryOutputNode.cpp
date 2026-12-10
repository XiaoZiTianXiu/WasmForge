// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBridgeMRGMemoryOutputNode.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphDataTypes.h"
#include "Graph/MovieGraphPipeline.h"
#include "MoviePipelineQueue.h"

// ---------------------------------------------------------------------------
// UUnrealCanvasBridgeMRGCaptureBuffer
// ---------------------------------------------------------------------------

void UUnrealCanvasBridgeMRGCaptureBuffer::Add(const FMovieGraphRenderDataIdentifier& InIdentifier, TUniquePtr<FImagePixelData>&& InPixelData)
{
	UE::TScopeLock<UE::FMutex> Lock(Mutex);
	Data.Add(InIdentifier, MoveTemp(InPixelData));
}

TMap<FMovieGraphRenderDataIdentifier, TUniquePtr<FImagePixelData>> UUnrealCanvasBridgeMRGCaptureBuffer::TakeAll()
{
	UE::TScopeLock<UE::FMutex> Lock(Mutex);
	TMap<FMovieGraphRenderDataIdentifier, TUniquePtr<FImagePixelData>> Result = MoveTemp(Data);
	Data.Reset();
	return Result;
}

bool UUnrealCanvasBridgeMRGCaptureBuffer::HasData() const
{
	UE::TScopeLock<UE::FMutex> Lock(Mutex);
	return Data.Num() > 0;
}

// ---------------------------------------------------------------------------
// UUnrealCanvasBridgeMRGMemoryOutputNode
// ---------------------------------------------------------------------------

const FName UUnrealCanvasBridgeMRGMemoryOutputNode::CaptureBufferVariableName(TEXT("UnrealCanvasCaptureBuffer"));

UUnrealCanvasBridgeMRGCaptureBuffer* UUnrealCanvasBridgeMRGMemoryOutputNode::FindCaptureBuffer(UMovieGraphPipeline* InPipeline)
{
	if (!InPipeline)
	{
		return nullptr;
	}

	UMoviePipelineExecutorJob* Job = InPipeline->GetCurrentJob();
	if (!Job)
	{
		return nullptr;
	}

	UMovieGraphConfig* Config = Job->GetGraphPreset();
	if (!Config)
	{
		return nullptr;
	}

	// Search graph variables for our well-known capture buffer variable
	const FString CaptureBufferVarString = CaptureBufferVariableName.ToString();
	for (UMovieGraphVariable* Var : Config->GetVariables(/* bIncludeGlobal */ true))
	{
		if (Var && Var->GetMemberName() == CaptureBufferVarString)
		{
			UObject* Value = nullptr;
			if (Var->GetValueObject(Value) && Value)
			{
				return Cast<UUnrealCanvasBridgeMRGCaptureBuffer>(Value);
			}
		}
	}

	return nullptr;
}

void UUnrealCanvasBridgeMRGMemoryOutputNode::OnReceiveImageDataImpl(
	UMovieGraphPipeline* InPipeline,
	UE::MovieGraph::FMovieGraphOutputMergerFrame* InRawFrameData,
	const TSet<FMovieGraphRenderDataIdentifier>& InMask)
{
	UUnrealCanvasBridgeMRGCaptureBuffer* Buffer = FindCaptureBuffer(InPipeline);
	if (!Buffer)
	{
		UE_LOGF(LogTemp, Warning, "[MRGMemoryOutput] Could not find CaptureBuffer via graph variable '%ls' — data will be lost.",
			*CaptureBufferVariableName.ToString());
		return;
	}

	for (TPair<FMovieGraphRenderDataIdentifier, TUniquePtr<FImagePixelData>>& RenderData : InRawFrameData->ImageOutputData)
	{
		if (!InMask.Contains(RenderData.Key))
		{
			continue;
		}

		if (RenderData.Value.IsValid())
		{
			UE_LOGF(LogTemp, Log, "[MRGMemoryOutput] Captured pass: %ls / %ls (%dx%d)",
				*RenderData.Key.LayerName,
				*RenderData.Key.SubResourceName,
				RenderData.Value->GetSize().X,
				RenderData.Value->GetSize().Y);

			Buffer->Add(RenderData.Key, RenderData.Value->CopyImageData());
		}
	}
}
