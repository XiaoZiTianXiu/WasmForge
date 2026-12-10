// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Camera/CameraActor.h"
#include "AutomatedPerfTestStaticCamera.generated.h"

UCLASS(MinimalAPI, Blueprintable, BlueprintType, ClassGroup=Performance)
class AAutomatedPerfTestStaticCamera : public ACameraActor
{
	GENERATED_BODY()

public:
	AAutomatedPerfTestStaticCamera(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ProfileGo | Scenario", meta = (DefaultValue = "Default"))
	FString CollectionName;
};
