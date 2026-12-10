// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassVisualizer.h"
#include "MassVisualizationComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassVisualizer)

AMassVisualizer::AMassVisualizer()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("SceneComp"));
	RootComponent->SetMobility(EComponentMobility::Static);
	VisComponent = CreateDefaultSubobject<UMassVisualizationComponent>(TEXT("VisualizerComponent"));

	// MassVisualizers are created by the subsystems and should not be exposed to users or allowed to be deleted.
#if WITH_EDITORONLY_DATA
	bListedInSceneOutliner = false;
#endif
}

