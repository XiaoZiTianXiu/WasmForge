// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Annotations/ZoneGraphDisturbanceAnnotationBPLibrary.h"
#include "Annotations/ZoneGraphDisturbanceAnnotation.h"
#include "ZoneGraphAnnotationSubsystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ZoneGraphDisturbanceAnnotationBPLibrary)

void UZoneGraphDisturbanceAnnotationBPLibrary::TriggerDanger(UObject* WorldContextObject, const AActor* Instigator, const FVector Position, const float Radius, const float Duration)
{
	if (!WorldContextObject)
	{
		UE_LOGF(LogZoneGraphAnnotations, Error, "%ls: WorldContextObject not set.", ANSI_TO_TCHAR(__FUNCTION__));
		return;
	}
	
	UZoneGraphAnnotationSubsystem* ZoneGraphAnnotation = UWorld::GetSubsystem<UZoneGraphAnnotationSubsystem>(WorldContextObject->GetWorld());
	if (!ZoneGraphAnnotation)
	{
		UE_LOGF(LogZoneGraphAnnotations, Error, "%ls: Expecting ZoneGraphAnnotationSubsystem to be present.", ANSI_TO_TCHAR(__FUNCTION__));
		return;
	}

	// This is just for testing, will add later ability to add multiple tests ala ZoneGraphTesting actor.
	FZoneGraphDisturbanceArea Danger;
	Danger.Position = Position;
	Danger.Radius = Radius;
	Danger.Duration = Duration;
	Danger.InstigatorID = Instigator != nullptr ? PointerHash(Instigator) : 0;
	
	ZoneGraphAnnotation->SendEvent(Danger);
}
