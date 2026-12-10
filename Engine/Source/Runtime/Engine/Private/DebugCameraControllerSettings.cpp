// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Engine/DebugCameraControllerSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DebugCameraControllerSettings)

UDebugCameraControllerSettings::UDebugCameraControllerSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SectionName = TEXT("Debug Camera Controller");

	CycleViewModes.Add(FDebugCameraControllerSettingsViewModeIndex(VMI_Lit));
	CycleViewModes.Add(FDebugCameraControllerSettingsViewModeIndex(VMI_Unlit));
	CycleViewModes.Add(FDebugCameraControllerSettingsViewModeIndex(VMI_Wireframe));
	CycleViewModes.Add(FDebugCameraControllerSettingsViewModeIndex(VMI_Lit_DetailLighting));
	CycleViewModes.Add(FDebugCameraControllerSettingsViewModeIndex(VMI_ReflectionOverride));
	CycleViewModes.Add(FDebugCameraControllerSettingsViewModeIndex(VMI_CollisionPawn));
	CycleViewModes.Add(FDebugCameraControllerSettingsViewModeIndex(VMI_CollisionVisibility));
}

TArray<EViewModeIndex> UDebugCameraControllerSettings::GetCycleViewModes()
{
	TArray<EViewModeIndex> ViewModes;

	for (FDebugCameraControllerSettingsViewModeIndex Mode : CycleViewModes)
	{
		ViewModes.Add(Mode.ViewModeIndex);
	}

	return ViewModes;
}

#if WITH_EDITOR

void UDebugCameraControllerSettings::PostLoad()
{
	Super::PostLoad();
	RemoveInvalidViewModes();
}

void UDebugCameraControllerSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RemoveInvalidViewModes();
}

void UDebugCameraControllerSettings::RemoveInvalidViewModes()
{
	UEnum* ViewModeIndexEnum = StaticEnum<EViewModeIndex>();

	for (int32 i = 0; i < CycleViewModes.Num(); i++)
	{
		FString ViewModeName = ViewModeIndexEnum->GetNameStringByIndex((int32)CycleViewModes[i].ViewModeIndex);
		if (ViewModeName.IsEmpty())
		{
			CycleViewModes.RemoveAt(i);
			i--;
		}
	}
}

#endif

