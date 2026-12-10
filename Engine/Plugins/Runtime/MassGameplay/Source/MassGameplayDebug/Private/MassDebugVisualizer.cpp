// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassDebugVisualizer.h"

#if WITH_EDITORONLY_DATA
#include "MassDebugVisualizationComponent.h"
#endif // WITH_EDITORONLY_DATA

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassDebugVisualizer)

AMassDebugVisualizer::AMassDebugVisualizer()
{
#if WITH_EDITORONLY_DATA
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("SceneComp"));
	DebugVisComponent = CreateDefaultSubobject<UMassDebugVisualizationComponent>(TEXT("VisualizerComponent"));
	bEditable = false;
	bListedInSceneOutliner = false;
#endif
}

