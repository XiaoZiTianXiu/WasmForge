// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SoundControlBusFactory.h"

#include "AudioAnalytics.h"
#include "AudioModulationSettings.h"
#include "SoundControlBus.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SoundControlBusFactory)


USoundControlBusFactory::USoundControlBusFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = USoundControlBus::StaticClass();
	bCreateNew = true;
	bEditorImport = false;
	bEditAfterNew = true;
}

UObject* USoundControlBusFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	Audio::Analytics::RecordEvent_Usage(TEXT("AudioModulation.ControlBusCreated"));
	USoundControlBus* NewControlBus = NewObject<USoundControlBus>(InParent, Name, Flags);
	if (NewControlBus)
	{
		if (const UAudioModulationSettings* ModulationSettings = GetDefault<UAudioModulationSettings>())
		{
			NewControlBus->Parameter = ModulationSettings->GetModulationParameter("Volume");
		}
	}
	return NewControlBus;
}
