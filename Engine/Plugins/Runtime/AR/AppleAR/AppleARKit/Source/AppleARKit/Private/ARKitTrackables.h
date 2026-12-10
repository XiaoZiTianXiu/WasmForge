// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ARTrackable.h"

#include "ARKitTrackables.generated.h"

UCLASS(NotBlueprintType)
class UARKitMeshGeometry : public UARMeshGeometry
{
	GENERATED_BODY()
	
public:
	bool GetObjectClassificationAtLocation(const FVector& InWorldLocation, EARObjectClassification& OutClassification, FVector& OutClassificationLocation, float MaxLocationDiff = 10.f) override;
};
