// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringFwd.h"
#include "GameFramework/Actor.h"
#include "UnrealCanvasSpatialAnnotationTargetActor.generated.h"

class UUnrealCanvasSpatialAnnotationComponent;

/**
 * Holds one annotation that marks an existing scene actor, which it references through its Target locator.
 * Lives in the target's level and is never listed in the Scene Outliner. The target itself is never changed on disk.
 */
UCLASS(NotPlaceable, NotBlueprintable)
class UNREALCANVASANNOTATIONS_API AUnrealCanvasSpatialAnnotationTargetActor : public AActor
{
	GENERATED_BODY()

public:
	AUnrealCanvasSpatialAnnotationTargetActor();

	/** The annotation this actor holds. */
	UPROPERTY(VisibleAnywhere, Category = "Unreal Canvas Annotation")
	TObjectPtr<UUnrealCanvasSpatialAnnotationComponent> Annotation;

	virtual void PostLoad() override;

#if WITH_EDITOR
	/** Returns false, so editor copy and duplicate skip this actor. A copy of the target gets its own annotation instead. */
	virtual bool ShouldExport() override;

	/** Returns false, so a paste skips this actor, also in text copied before ShouldExport returned false. */
	virtual bool ShouldImport(FStringView ActorPropString, bool IsMovingLevel) override;

	/** Returns true, so the editor's transform tools never move this actor or place their pivot on it. Its transform has no meaning. */
	virtual bool IsLockLocation() const override;
#endif
};
