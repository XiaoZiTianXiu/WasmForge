// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Graph/Nodes/MovieGraphFileOutputNode.h"
#include "Graph/MovieGraphRenderDataIdentifier.h"
#include "ImagePixelData.h"

#include "UnrealCanvasBridgeMRGMemoryOutputNode.generated.h"


/**
 * Thread-safe capture buffer for MRG render pass data.
 * Created by UUnrealCanvasMRGNode and stored as a graph variable on the duplicated
 * MRG config. Memory output node instances retrieve it at runtime via the
 * pipeline's job config.
 */
UCLASS(MinimalAPI, Transient)
class UUnrealCanvasBridgeMRGCaptureBuffer : public UObject
{
	GENERATED_BODY()

public:
	/** Store captured pixel data for a render pass. Thread-safe. */
	void Add(const FMovieGraphRenderDataIdentifier& InIdentifier, TUniquePtr<FImagePixelData>&& InPixelData);

	/** Take ownership of all captured data. Clears the buffer. Thread-safe. */
	UNREALCANVASRENDER_API TMap<FMovieGraphRenderDataIdentifier, TUniquePtr<FImagePixelData>> TakeAll();

	/** Check if any data has been captured. Thread-safe. */
	bool HasData() const;

private:
	mutable UE::FMutex Mutex;
	TMap<FMovieGraphRenderDataIdentifier, TUniquePtr<FImagePixelData>> Data;
};

/**
 * MRG output node that captures rendered image data into an in-memory buffer
 * instead of writing to disk. Injected programmatically into MRG configs at
 * runtime by UUnrealCanvasMRGNode to intercept render pass outputs.
 *
 * Retrieves the shared UUnrealCanvasMRGCaptureBuffer from a graph variable on the
 * pipeline's job config.
 */
UCLASS(MinimalAPI, HideDropDown, NotBlueprintType)
class UUnrealCanvasBridgeMRGMemoryOutputNode : public UMovieGraphFileOutputNode
{
	GENERATED_BODY()

public:
	// UMovieGraphNode overrides
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override
	{
		return FText::FromString(TEXT("Memory Output (Unreal Canvas)"));
	}

	/** Well-known variable name used to store the capture buffer on the graph config. */
	static UNREALCANVASRENDER_API const FName CaptureBufferVariableName;

protected:
	// UMovieGraphFileOutputNode overrides
	virtual void OnReceiveImageDataImpl(UMovieGraphPipeline* InPipeline, UE::MovieGraph::FMovieGraphOutputMergerFrame* InRawFrameData, const TSet<FMovieGraphRenderDataIdentifier>& InMask) override;
	virtual bool IsFinishedWritingToDiskImpl() const override { return true; }

private:
	/** Resolve the capture buffer from the pipeline's graph config variable. */
	static UUnrealCanvasBridgeMRGCaptureBuffer* FindCaptureBuffer(UMovieGraphPipeline* InPipeline);
};
