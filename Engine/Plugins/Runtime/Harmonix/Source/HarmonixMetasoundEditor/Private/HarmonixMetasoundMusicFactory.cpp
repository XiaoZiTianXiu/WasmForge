// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HarmonixMetasoundMusicFactory.h"
#include "HarmonixMetasound/DataTypes/HarmonixMetasoundMusicAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HarmonixMetasoundMusicFactory)

UHarmonixMetasoundMusicFactory::UHarmonixMetasoundMusicFactory()
{
	SupportedClass = UHarmonixMetasoundMusicAsset::StaticClass();
	bCreateNew = true;
}

FText UHarmonixMetasoundMusicFactory::GetDisplayName() const
{
	return NSLOCTEXT("Harmonix", "MetasoundMusicAssetDisplayName", "Harmonix MetaSound Music Asset");
}

UObject* UHarmonixMetasoundMusicFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UHarmonixMetasoundMusicAsset>(InParent, Class, Name, Flags, Context);
}
