// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tasks/CollisionQueryTaskData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CollisionQueryTaskData)

DEFINE_TARGETING_DATA_STORE(FCollisionQueryTaskData)

void FCollisionQueryTaskData::AddStructReferencedObjects(class FReferenceCollector& Collector)
{
	for (TObjectPtr<AActor>& ReferencedActor : IgnoredActors)
	{
		Collector.AddReferencedObject(ReferencedActor);
	}
}
