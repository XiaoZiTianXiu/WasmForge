// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GaussianSplatComponent.h"
#include "Modules/ModuleManager.h"

#include "GaussianSplatRenderer.h"

#include "Engine/World.h"
#include "Misc/App.h"
#include "SceneInterface.h"

#define LOCTEXT_NAMESPACE "GaussianSplatsActor"

UGaussianSplatComponent::UGaussianSplatComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, PointScaleFactor(1.0f)
	, OpacityScale(1.0f)
	, bInvertToneCurve(false)
	, InverseToneCurveStrength(1.0f)
	, bInvertExpandGamut(true)
{
}

bool UGaussianSplatComponent::HasValidSplatData() const
{
	return IsValid(Asset) && (Asset->GetNumSplats() > 0);
}

void UGaussianSplatComponent::OnRegister()
{
	Super::OnRegister();

	if (IsTemplate() || !FApp::CanEverRender())
	{
		return;
	}

	const UWorld* World = GetWorld();
	if (!World || !World->Scene)
	{
		return;
	}

	const EShaderPlatform Platform = World->Scene->GetShaderPlatform();
	ActiveRenderer = FGaussianSplatRendererRegistry::Get().SelectRenderer(Platform);
	if (ActiveRenderer)
	{
		ActiveRenderer->OnComponentRegistered(this);
	}
}

void UGaussianSplatComponent::OnUnregister()
{
	Super::OnUnregister();

	if (ActiveRenderer)
	{
		ActiveRenderer->OnComponentUnregistered(this);
		ActiveRenderer = nullptr;
	}
}

#undef LOCTEXT_NAMESPACE
