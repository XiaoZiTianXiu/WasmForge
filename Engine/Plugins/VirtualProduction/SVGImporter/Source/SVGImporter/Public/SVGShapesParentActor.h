// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SVGDynamicMeshesContainerActor.h"
#include "GameFramework/Actor.h"
#include "SVGShapesParentActor.generated.h"

class USVGDynamicMeshComponent;

/**
 * This actor is used as a parent to organize SVG Shape Actors
 */
UCLASS(MinimalAPI)
class ASVGShapesParentActor : public ASVGDynamicMeshesContainerActor
{
	GENERATED_BODY()

public:
	/** Returns a map associating each dynamic mesh component shape to the actor they are attached to */
	SVGIMPORTER_API void GetShapes(TMap<TObjectPtr<AActor>, TObjectPtr<USVGDynamicMeshComponent>>& OutMap) const;

	void DestroyAttachedActorMeshes();

	//~ Begin ASVGDynamicMeshesOwnerActor
	virtual TArray<UDynamicMeshComponent*> GetSVGDynamicMeshes() override;
	//~ End ASVGDynamicMeshesOwnerActor
};
