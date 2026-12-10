// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperPreviewScene.h"

#include "CrossRig/RigMapperPreviewViewModel.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"

FRigMapperPreviewScene::FRigMapperPreviewScene(ConstructionValues CVS)
	: FAdvancedPreviewScene(CVS)
{
	// The target actor is offset from the source (see FRigMapperPreviewViewModel), outside the level's
	// usual bounds check for a small in-place scene.
	AWorldSettings* WorldSettings = GetWorld()->GetWorldSettings(true);
	WorldSettings->bEnableWorldBoundsChecks = false;
}

FRigMapperPreviewScene::~FRigMapperPreviewScene() = default;

void FRigMapperPreviewScene::Tick(float InDeltaTime)
{
	FAdvancedPreviewScene::Tick(InDeltaTime);

	GetWorld()->Tick(LEVELTICK_All, InDeltaTime);

	// Curves are only meaningful to read off the source component after its anim graph has evaluated.
	if (const TSharedPtr<FRigMapperPreviewViewModel> ViewModel = ViewModelPtr.Pin())
	{
		ViewModel->TickPostWorldUpdate(InDeltaTime);
	}
}
