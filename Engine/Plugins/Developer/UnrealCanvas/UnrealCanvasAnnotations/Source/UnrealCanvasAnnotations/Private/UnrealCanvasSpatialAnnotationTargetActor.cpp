// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationTargetActor.h"
#include "UnrealCanvasSpatialAnnotationComponent.h"

AUnrealCanvasSpatialAnnotationTargetActor::AUnrealCanvasSpatialAnnotationTargetActor()
{
	PrimaryActorTick.bCanEverTick = false;
#if WITH_EDITORONLY_DATA
	bListedInSceneOutliner = false;
	bIsSpatiallyLoaded = false; // Always loaded, so the annotation can find its target whenever the target's cell loads.
#endif

	Annotation = CreateDefaultSubobject<UUnrealCanvasSpatialAnnotationComponent>(TEXT("Annotation"));
	Annotation->RenderPath = EUnrealCanvasAnnotationRenderPath::SceneStencil;
	RootComponent = Annotation;
}

void AUnrealCanvasSpatialAnnotationTargetActor::PostLoad()
{
	Super::PostLoad();
#if WITH_EDITORONLY_DATA
	bListedInSceneOutliner = false;
#endif
}

#if WITH_EDITOR
bool AUnrealCanvasSpatialAnnotationTargetActor::ShouldExport()
{
	// A copy would be a second annotation on the same target.
	return false;
}

bool AUnrealCanvasSpatialAnnotationTargetActor::ShouldImport(FStringView /*ActorPropString*/, bool /*IsMovingLevel*/)
{
	return false;
}

bool AUnrealCanvasSpatialAnnotationTargetActor::IsLockLocation() const
{
	return true;
}
#endif
