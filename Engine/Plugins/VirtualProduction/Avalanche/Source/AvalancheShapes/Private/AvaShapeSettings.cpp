// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaShapeSettings.h"

UAvaShapeSettings::UAvaShapeSettings()
	: ForceDisableShapeCollision(true)
{
	CategoryName = TEXT("Motion Design");
	SectionName  = TEXT("Shapes");
}

bool UAvaShapeSettings::ShouldForceDisableShapeCollision() const
{
	return ForceDisableShapeCollision.load(std::memory_order_relaxed);
}

void UAvaShapeSettings::PostInitProperties()
{
	Super::PostInitProperties();
	ForceDisableShapeCollision.store(bForceDisableShapeCollision, std::memory_order_relaxed);
}

#if WITH_EDITOR
void UAvaShapeSettings::PostEditChangeProperty(FPropertyChangedEvent& InPropertyChangedEvent)
{
	Super::PostEditChangeProperty(InPropertyChangedEvent);
	ForceDisableShapeCollision.store(bForceDisableShapeCollision, std::memory_order_relaxed);
}
#endif
