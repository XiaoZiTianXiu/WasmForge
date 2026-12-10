// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_DaySequenceCollectionAsset.h"

#include "DaySequenceCollectionAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_DaySequenceCollectionAsset)

#define LOCTEXT_NAMESPACE "AssetTypeActions"

TSoftClassPtr<UObject> UAssetDefinition_DaySequenceCollectionAsset::GetAssetClass() const
{
	return UDaySequenceCollectionAsset::StaticClass();
}

UDaySequenceCollectionAssetFactory::UDaySequenceCollectionAssetFactory(const class FObjectInitializer& Obj)
: Super(Obj)
{
	SupportedClass = UDaySequenceCollectionAsset::StaticClass();
	bEditAfterNew = true;
	bCreateNew = true;
}

UObject* UDaySequenceCollectionAssetFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UDaySequenceCollectionAsset>(InParent, Class, Name, Flags | RF_Transactional, Context);
}

#undef LOCTEXT_NAMESPACE
