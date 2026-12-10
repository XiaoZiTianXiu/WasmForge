// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneInterface.h"
#include "RenderGraphBuilder.h"
#include "SceneTypes.h"
#include "SceneUtils.h"

static thread_local FSceneInterface::IPrimitiveTransformUpdater* PrimitiveTransformUpdaterInstanceTLS = nullptr;

FSceneInterface::IPrimitiveTransformUpdater* FSceneInterface::IPrimitiveTransformUpdater::SetInstanceTLS(IPrimitiveTransformUpdater* Instance)
{
	IPrimitiveTransformUpdater* PreviousInstance = PrimitiveTransformUpdaterInstanceTLS;
	PrimitiveTransformUpdaterInstanceTLS = Instance;
	return PreviousInstance;
}

FSceneInterface::IPrimitiveTransformUpdater* FSceneInterface::IPrimitiveTransformUpdater::GetInstanceTLS()
{
	return PrimitiveTransformUpdaterInstanceTLS;
}

FSceneInterface::FSceneInterface(ERHIFeatureLevel::Type InFeatureLevel)
	: FeatureLevel(InFeatureLevel)
	, ShaderPlatform(GShaderPlatformForFeatureLevel[InFeatureLevel])
{
}

void FSceneInterface::UpdateAllPrimitiveSceneInfos(FRHICommandListImmediate& RHICmdList)
{
	FRDGBuilder GraphBuilder(RHICmdList, FRDGEventName(TEXT("UpdateAllPrimitiveSceneInfos")));
	UpdateAllPrimitiveSceneInfos(GraphBuilder);
	GraphBuilder.Execute();
}


EShadingPath FSceneInterface::GetShadingPath(ERHIFeatureLevel::Type InFeatureLevel)
{
	return GetFeatureLevelShadingPath(InFeatureLevel);
}

void FSceneInterface::InitializeScenePrimitiveDataEngineImpl(const FScenePrimitiveDataEngine* InScenePrimitiveDataEngineImpl)
{
	check(ScenePrimitiveDataEngineImpl == nullptr);
	check(InScenePrimitiveDataEngineImpl != nullptr);
	ScenePrimitiveDataEngineImpl = InScenePrimitiveDataEngineImpl;
}