// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Actor.h"
#include "ImagePlate.generated.h"

#define UE_API IMAGEPLATE_API

class UImagePlateComponent;

UCLASS(MinimalAPI, ClassGroup=Rendering, hidecategories=(Object,Activation,Physics,Collision,Input,PhysicsVolume))
class AImagePlate : public AActor
{
public:
	GENERATED_BODY()

	UE_API AImagePlate(const FObjectInitializer& Init);

	UImagePlateComponent* GetImagePlateComponent() const
	{
		return ImagePlate;
	}

protected:

	UPROPERTY(Category=ImagePlate, VisibleAnywhere, BlueprintReadOnly, meta=(ExposeFunctionCategories="Mesh,Rendering,Physics,Components|StaticMesh"))
	TObjectPtr<UImagePlateComponent> ImagePlate;
};

#undef UE_API
