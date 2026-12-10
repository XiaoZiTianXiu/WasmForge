// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/Nodes/DisplayClusterMovieGraphPathTracerPassNode.h"

#include "Graph/Nodes/DisplayClusterMovieGraphRenderPassNodeHelper.h"
#include "Graph/Renderers/DisplayClusterMovieGraphPass.h"
#include "UObject/ObjectSaveContext.h"


UDisplayClusterMovieGraphPathTracerRenderPassNode::UDisplayClusterMovieGraphPathTracerRenderPassNode()
{
	RendererName = TEXT("nDisplayPathTracer");
}

UDisplayClusterMovieGraphPathTracerRenderPassNode::~UDisplayClusterMovieGraphPathTracerRenderPassNode() = default;

void UDisplayClusterMovieGraphPathTracerRenderPassNode::PostLoad()
{
	Super::PostLoad();

	FDisplayClusterMovieGraphRenderPassNodeHelper::PostLoad(*this);
}

void UDisplayClusterMovieGraphPathTracerRenderPassNode::PreSave(FObjectPreSaveContext SaveContext)
{
	FDisplayClusterMovieGraphRenderPassNodeHelper::SyncRootActorClass(*this);

	Super::PreSave(SaveContext);
}

TSharedPtr<FMovieGraphRenderCameraSource> UDisplayClusterMovieGraphPathTracerRenderPassNode::CreateRenderCameraSourceImpl(
	const UMovieGraphPipeline* InMovieGraphPipeline,
	const UMovieGraphEvaluatedConfig* InEvaluatedConfig)
{
	return FDisplayClusterMovieGraphRenderPassNodeHelper::CreateRenderCameraSource(*this, InMovieGraphPipeline, InEvaluatedConfig);
}

TUniquePtr<UE::MovieGraph::Rendering::FMovieGraphImagePassBase> UDisplayClusterMovieGraphPathTracerRenderPassNode::CreateInstance() const
{
	return MakeUnique<UE::MovieGraph::Rendering::FDisplayClusterMovieGraphPathTracerPass>();
}

bool UDisplayClusterMovieGraphPathTracerRenderPassNode::GetAllowOCIO() const
{
	return FDisplayClusterMovieGraphRenderPassNodeHelper::GetAllowOCIO(*this) && Super::GetAllowOCIO();
}

#if WITH_EDITOR
FText UDisplayClusterMovieGraphPathTracerRenderPassNode::GetNodeTitle(const bool bGetDescriptive) const
{
	return NSLOCTEXT("DisplayClusterMoviePipeline", "PathTracerRenderPassNode_Title", "nDisplay PathTracer Renderer");
}

void UDisplayClusterMovieGraphPathTracerRenderPassNode::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	FDisplayClusterMovieGraphRenderPassNodeHelper::PostEditChangeProperty(*this, PropertyChangedEvent);

	Super::PostEditChangeProperty(PropertyChangedEvent);
}
#endif /* WITH_EDITOR */


void UDisplayClusterMovieGraphPathTracerRenderPassNode::GetFormatResolveArgs(FMovieGraphResolveArgs& OutMergedFormatArgs, const FMovieGraphRenderDataIdentifier& InRenderDataIdentifier) const
{
	Super::GetFormatResolveArgs(OutMergedFormatArgs, InRenderDataIdentifier);

	FDisplayClusterMovieGraphRenderPassNodeHelper::GetFormatResolveArgs(*this, OutMergedFormatArgs, InRenderDataIdentifier);
}

void UDisplayClusterMovieGraphPathTracerRenderPassNode::UpdateTelemetry(FMoviePipelineShotRenderTelemetry* InTelemetry) const
{
	Super::UpdateTelemetry(InTelemetry);

	FDisplayClusterMovieGraphRenderPassNodeHelper::UpdateTelemetry(InTelemetry);
}
