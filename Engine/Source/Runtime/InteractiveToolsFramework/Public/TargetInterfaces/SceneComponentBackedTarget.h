// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"

#include "SceneComponentBackedTarget.generated.h"

class USceneComponent;
class AActor;

struct FHitResult;

UINTERFACE(MinimalAPI)
class USceneComponentBackedTarget : public UInterface
{
	GENERATED_BODY()
};

class ISceneComponentBackedTarget
{
	GENERATED_BODY()

public:

	/** @return the ActorComponent this is a Source for */
	virtual USceneComponent* GetOwnerSceneComponent() const = 0;

	/** @return the Actor that owns this Component */
	virtual AActor* GetOwnerActor() const = 0;

	/**
	 * Set the visibility of the Component associated with this Source (ie to hide during Tool usage)
	 * @param bVisible desired visibility
	 */
	virtual void SetOwnerVisibility(bool bVisible) const = 0;

	/**
	 * @return the transform on this component
	 * @todo Do we need to return a list of transforms here?
	 */
	virtual FTransform GetWorldTransform() const = 0;
};

