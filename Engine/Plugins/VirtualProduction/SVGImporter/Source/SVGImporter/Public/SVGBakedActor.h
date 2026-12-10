// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Actor.h"
#include "SVGBakedActor.generated.h"

USTRUCT()
struct FSVGBakeElement
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "SVG Bake Element")
	TObjectPtr<UStaticMesh> Mesh = nullptr;

	UPROPERTY(VisibleAnywhere, Category = "SVG Bake Element")
	FTransform Transform;

	UPROPERTY(VisibleAnywhere, Category = "SVG Bake Element")
	FString Name;
};

UCLASS(MinimalAPI)
class ASVGBakedActor : public AActor
{
	GENERATED_BODY()

public:
	ASVGBakedActor();

	UPROPERTY(EditAnywhere, Category = "Baked SVG")
	TArray<FSVGBakeElement> SVGBakeElements;
};
