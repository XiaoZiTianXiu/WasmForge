// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "SoundModulationPatchFactory.h"

#include "AudioAnalytics.h"
#include "SoundModulationPatch.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SoundModulationPatchFactory)


USoundModulationPatchFactory::USoundModulationPatchFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = USoundModulationPatch::StaticClass();
	bCreateNew = true;
	bEditorImport = false;
	bEditAfterNew = true;
}

UObject* USoundModulationPatchFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	Audio::Analytics::RecordEvent_Usage(TEXT("AudioModulation.ParameterPatchCreated"));
	USoundModulationPatch* NewPatch = NewObject<USoundModulationPatch>(InParent, Name, Flags);
	
	if (NewPatch)
	{
		NewPatch->PatchSettings.bBypass = false;
		
		FSoundControlModulationInput DefaultInput;

		DefaultInput.Transform.Curve = EWaveTableCurve::Custom;
		DefaultInput.Transform.CurveCustom.AddKey(0.0f, 0.0f);
		DefaultInput.Transform.CurveCustom.AddKey(1.0f, 1.0f);

		NewPatch->PatchSettings.Inputs.Add(DefaultInput);
	}
	
	return NewPatch;
}

