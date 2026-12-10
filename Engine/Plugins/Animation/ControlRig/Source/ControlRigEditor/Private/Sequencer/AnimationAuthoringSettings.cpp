// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sequencer/AnimationAuthoringSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimationAuthoringSettings)

UAnimationAuthoringSettings::UAnimationAuthoringSettings(const FObjectInitializer& ObjectInitializer)
	: UDeveloperSettings(ObjectInitializer)
{}

UAnimationAuthoringSettings::FOnUpdateSettings UAnimationAuthoringSettings::OnSettingsChange;

void UAnimationAuthoringSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	
	OnSettingsChange.Broadcast(this);
}
