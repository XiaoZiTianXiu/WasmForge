// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/Nodes/DisplayClusterMovieGraphDeferredPassNode.h"

#include "Graph/Nodes/DisplayClusterMovieGraphRenderPassNodeHelper.h"
#include "Graph/Renderers/DisplayClusterMovieGraphPass.h"
#include "UObject/ObjectSaveContext.h"


UDisplayClusterMovieGraphDeferredRenderPassNode::UDisplayClusterMovieGraphDeferredRenderPassNode()
{
	RendererName = TEXT("nDisplayDeferred");
}

UDisplayClusterMovieGraphDeferredRenderPassNode::~UDisplayClusterMovieGraphDeferredRenderPassNode() = default;

void UDisplayClusterMovieGraphDeferredRenderPassNode::PostLoad()
{
	Super::PostLoad();

	FDisplayClusterMovieGraphRenderPassNodeHelper::PostLoad(*this);
}

void UDisplayClusterMovieGraphDeferredRenderPassNode::PreSave(FObjectPreSaveContext SaveContext)
{
	FDisplayClusterMovieGraphRenderPassNodeHelper::SyncRootActorClass(*this);

	Super::PreSave(SaveContext);
}

TSharedPtr<FMovieGraphRenderCameraSource> UDisplayClusterMovieGraphDeferredRenderPassNode::CreateRenderCameraSourceImpl(
	const UMovieGraphPipeline* InMovieGraphPipeline,
	const UMovieGraphEvaluatedConfig* InEvaluatedConfig)
{
	return FDisplayClusterMovieGraphRenderPassNodeHelper::CreateRenderCameraSource(*this, InMovieGraphPipeline, InEvaluatedConfig);
}

TUniquePtr<UE::MovieGraph::Rendering::FMovieGraphImagePassBase> UDisplayClusterMovieGraphDeferredRenderPassNode::CreateInstance() const
{
	return MakeUnique<UE::MovieGraph::Rendering::FDisplayClusterMovieGraphDeferredPass>();
}

bool UDisplayClusterMovieGraphDeferredRenderPassNode::GetAllowOCIO() const
{
	return FDisplayClusterMovieGraphRenderPassNodeHelper::GetAllowOCIO(*this) && Super::GetAllowOCIO();
}

#if WITH_EDITOR
FText UDisplayClusterMovieGraphDeferredRenderPassNode::GetNodeTitle(const bool bGetDescriptive) const
{
	return NSLOCTEXT("DisplayClusterMoviePipeline", "DeferredRenderPassNode_Title", "nDisplay Deferred Renderer");
}

void UDisplayClusterMovieGraphDeferredRenderPassNode::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	FDisplayClusterMovieGraphRenderPassNodeHelper::PostEditChangeProperty(*this, PropertyChangedEvent);

	Super::PostEditChangeProperty(PropertyChangedEvent);
}
#endif /* WITH_EDITOR */


void UDisplayClusterMovieGraphDeferredRenderPassNode::GetFormatResolveArgs(FMovieGraphResolveArgs& OutMergedFormatArgs, const FMovieGraphRenderDataIdentifier& InRenderDataIdentifier) const
{
	Super::GetFormatResolveArgs(OutMergedFormatArgs, InRenderDataIdentifier);

	FDisplayClusterMovieGraphRenderPassNodeHelper::GetFormatResolveArgs(*this, OutMergedFormatArgs, InRenderDataIdentifier);
}

void UDisplayClusterMovieGraphDeferredRenderPassNode::UpdateTelemetry(FMoviePipelineShotRenderTelemetry* InTelemetry) const
{
	Super::UpdateTelemetry(InTelemetry);

	FDisplayClusterMovieGraphRenderPassNodeHelper::UpdateTelemetry(InTelemetry);
}
