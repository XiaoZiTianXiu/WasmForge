// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "SoundClassTemplates.h"

#include "Components/SynthComponent.h"
#include "Sound/SoundEffectSource.h"
#include "Sound/SoundEffectSubmix.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SoundClassTemplates)

USoundEffectSourcePresetClassTemplate::USoundEffectSourcePresetClassTemplate(const FObjectInitializer& ObjectInitializer)
	: UClassTemplate(ObjectInitializer)
{
	SetGeneratedBaseClass(USoundEffectSourcePreset::StaticClass());
}

USoundEffectSubmixPresetClassTemplate::USoundEffectSubmixPresetClassTemplate(const FObjectInitializer& ObjectInitializer)
	: UClassTemplate(ObjectInitializer)
{
	SetGeneratedBaseClass(USoundEffectSubmixPreset::StaticClass());
}

USynthComponentClassTemplate::USynthComponentClassTemplate(const FObjectInitializer& ObjectInitializer)
	: UClassTemplate(ObjectInitializer)
{
	SetGeneratedBaseClass(USynthComponent::StaticClass());
}
