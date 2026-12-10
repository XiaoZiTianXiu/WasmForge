// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "EpicSynth1PresetBank.h"

#include "AudioAnalytics.h"
#include "SynthComponents/EpicSynth1Component.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EpicSynth1PresetBank)


#define LOCTEXT_NAMESPACE "AssetTypeActions"

UClass* FAssetTypeActions_ModularSynthPresetBank::GetSupportedClass() const
{
	return UModularSynthPresetBank::StaticClass();
}

const TArray<FText>& FAssetTypeActions_ModularSynthPresetBank::GetSubMenus() const
{
	static const TArray<FText> SubMenus
	{
		FText(LOCTEXT("AssetSoundSynthesisSubMenu", "Legacy"))
	};

	return SubMenus;
}

UModularSynthPresetBankFactory::UModularSynthPresetBankFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UModularSynthPresetBank::StaticClass();

	bCreateNew = true;
	bEditorImport = false;
	bEditAfterNew = true;
}

UObject* UModularSynthPresetBankFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UModularSynthPresetBank* NewPresetBank = NewObject<UModularSynthPresetBank>(InParent, InName, Flags);
	Audio::Analytics::RecordEvent_Usage(TEXT("SynthesisAndDSPEffects.ModularSynthPresetBankCreated"));
	return NewPresetBank;
}

#undef LOCTEXT_NAMESPACE
