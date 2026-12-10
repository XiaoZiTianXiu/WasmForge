// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GaussianSplatSceneViewExtensionModule.h"

#include "GaussianSplatInverseToneCurveLUTCache.h"
#include "GaussianSplatRenderStats.h"
#include "GaussianSplatRenderer.h"
#include "GaussianSplatSceneViewExtensionRenderer.h"

static TUniquePtr<FGaussianSplatSceneViewExtensionRenderer> GSceneViewExtensionRenderer;

FGaussianSplatSceneViewExtensionModule::~FGaussianSplatSceneViewExtensionModule() = default;

void FGaussianSplatSceneViewExtensionModule::StartupModule()
{
	InverseToneCurveLUTCache = MakeShared<GaussianSplat::FInverseToneCurveLUTCache, ESPMode::ThreadSafe>();
	RenderStats = MakeUnique<GaussianSplat::FRenderStats>();

	GSceneViewExtensionRenderer = MakeUnique<FGaussianSplatSceneViewExtensionRenderer>();
	FGaussianSplatRendererRegistry::Get().Register(GSceneViewExtensionRenderer.Get());
}

void FGaussianSplatSceneViewExtensionModule::ShutdownModule()
{
	if (GSceneViewExtensionRenderer.IsValid())
	{
		FGaussianSplatRendererRegistry::Get().Unregister(GSceneViewExtensionRenderer.Get());
		GSceneViewExtensionRenderer.Reset();
	}

	InverseToneCurveLUTCache.Reset();

	RenderStats.Reset();
}

FRHITexture* FGaussianSplatSceneViewExtensionModule::GetInverseToneCurveLUTRHI_RenderThread(bool bInvertExpandGamut)
{
	return InverseToneCurveLUTCache ? InverseToneCurveLUTCache->GetRHI_RenderThread(bInvertExpandGamut) : nullptr;
}

IMPLEMENT_MODULE(FGaussianSplatSceneViewExtensionModule, GaussianSplatSceneViewExtension)
