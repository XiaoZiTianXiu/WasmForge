// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Framework/AvaSplineActor.h"
#include "Components/SplineComponent.h"

AAvaSplineActor::AAvaSplineActor()
{
	PrimaryActorTick.bCanEverTick = false;

	SplineComponent = CreateDefaultSubobject<USplineComponent>(TEXT("SplineComponent"));
	SetRootComponent(SplineComponent);

	// Update default points to appear in front of the camera in Y and Z
	SplineComponent->SetLocationAtSplinePoint(0, FVector(0, -100, 0), ESplineCoordinateSpace::Local, false);
	SplineComponent->SetLocationAtSplinePoint(1, FVector(0, 100, 0), ESplineCoordinateSpace::Local, true);
}