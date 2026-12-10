// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UnrealCanvasSpatialAnnotationTypes.h"
#include "UnrealCanvasSpatialAnnotationActor.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UUnrealCanvasSpatialAnnotationComponent;

/** A placed annotation region. Never listed in the Scene Outliner. */
UCLASS(NotPlaceable, NotBlueprintable)
class UNREALCANVASANNOTATIONS_API AUnrealCanvasSpatialAnnotationActor : public AActor
{
	GENERATED_BODY()

public:
	AUnrealCanvasSpatialAnnotationActor();

	void SetColor(FLinearColor InColor);

	void SetShapeMesh(EUnrealCanvasAnnotationShape Shape);

	/** Swaps the proxy's mesh and rebuilds its material instance. Ignores a null mesh. */
	void SetProxyMesh(UStaticMesh* Mesh);

	UPROPERTY(VisibleAnywhere, Category = "Unreal Canvas Annotation")
	TObjectPtr<UUnrealCanvasSpatialAnnotationComponent> Annotation;

	UPROPERTY(VisibleAnywhere, Category = "Unreal Canvas Annotation")
	TObjectPtr<UStaticMeshComponent> ProxyMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ProxyMID;

	virtual void PostLoad() override;
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;

#if WITH_EDITOR
	virtual void PostEditImport() override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
	void EnsureMID();

	/** Replaces the material instance with a new one from the translucent base, in the annotation's color. */
	void RebuildMID();
};
