// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "AudioModulationClassTemplates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioModulationClassTemplates)

USoundModulationClassTemplate::USoundModulationClassTemplate(const FObjectInitializer& ObjectInitializer)
	: UPluginClassTemplate(ObjectInitializer)
{
	PluginName = TEXT("AudioModulation");
}

USoundModulationGeneratorClassTemplate::USoundModulationGeneratorClassTemplate(const FObjectInitializer& ObjectInitializer)
	: USoundModulationClassTemplate(ObjectInitializer)
{
	SetGeneratedBaseClass(USoundModulationGenerator::StaticClass());
}

