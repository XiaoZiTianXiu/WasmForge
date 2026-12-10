// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Restorability/ClassRestorationSkipper.h"

#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"

UE::LevelSnapshots::ISnapshotRestorabilityOverrider::ERestorabilityOverride UE::LevelSnapshots::FClassRestorationSkipper::IsActorDesirableForCapture(const AActor* Actor)
{
	const FSkippedClassList& SkippedClasses = GetSkippedClassListCallback.Execute();
	for (UClass* ActorClass = Actor->GetClass(); ActorClass; ActorClass = ActorClass->GetSuperClass())
	{
		if (SkippedClasses.SkippedClasses.Contains(ActorClass))
		{
			return ERestorabilityOverride::Disallow;
		}
	}
	
	return ERestorabilityOverride::DoNotCare;
}

UE::LevelSnapshots::ISnapshotRestorabilityOverrider::ERestorabilityOverride UE::LevelSnapshots::FClassRestorationSkipper::IsComponentDesirableForCapture(const UActorComponent* Component)
{
	const FSkippedClassList& SkippedClasses = GetSkippedClassListCallback.Execute();
	for (UClass* ComponentClass = Component->GetClass(); ComponentClass; ComponentClass = ComponentClass->GetSuperClass())
	{
		if (SkippedClasses.SkippedClasses.Contains(ComponentClass))
		{
			return ERestorabilityOverride::Disallow;
		}
	}
	
	return ERestorabilityOverride::DoNotCare;
}