// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Actors/SunMoonDaySequenceActor.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DaySequenceCollectionAsset.h"

#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SunMoonDaySequenceActor)

ASunMoonDaySequenceActor::ASunMoonDaySequenceActor(const FObjectInitializer& Init)
: Super(Init)
{
	MoonComponent = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Moon"));
	MoonComponent->SetupAttachment(SunRootComponent);

	// Give Sun forward shading priority.
	SunComponent->SetForwardShadingPriority(1);
	MoonComponent->SetForwardShadingPriority(0);

	// Configure other Moon defaults.
	MoonComponent->SetAtmosphereSunLightIndex(1);	// Make Moon the secondary directional light that contributes to the sky atmosphere.
	MoonComponent->SetIntensity(0.05f);
	MoonComponent->SetUseTemperature(true);
	MoonComponent->SetTemperature(9000.f);
	MoonComponent->SetWorldRotation(FRotator(-45.f, 0.f, 0.f));
	
	// Override the sky sphere material.
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> SkySphereDefaultMaterial(TEXT("/DaySequence/MI_24hrSky.MI_24hrSky"));
	SkySphereComponent->SetMaterial(0, SkySphereDefaultMaterial.Object.Get());

	// Override the default collection (which animates the moon and sky material)
	static ConstructorHelpers::FObjectFinder<UDaySequenceCollectionAsset> DefaultCollection(TEXT("/DaySequence/DSCA_24hr.DSCA_24hr"));
	DaySequenceCollections.Add(DefaultCollection.Object.Get());
}
