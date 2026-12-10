// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "GameFramework/Actor.h"

#include "CameraShakeSourceActor.generated.h"


class UCameraShakeSourceComponent;
class USceneComponent;
class UWorld;


UCLASS(MinimalAPI)
class ACameraShakeSourceActor : public AActor
{
	GENERATED_BODY()

public:
	ENGINE_API ACameraShakeSourceActor(const FObjectInitializer& ObjectInitializer);

	UCameraShakeSourceComponent* GetCameraShakeSourceComponent() const { return CameraShakeSourceComponent; }

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = CameraShakeSourceActor, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCameraShakeSourceComponent> CameraShakeSourceComponent;
};
