// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_AudioSynesthesiaDynamic.h"

#define LOCTEXT_NAMESPACE "AssetDefinition_AudioSynesthesiaDynamic"

FText UAssetDefinition_AudioSynesthesiaDynamic::GetAssetDisplayName() const
{
	if (SynesthesiaCDO)
	{
		return SynesthesiaCDO->GetAssetActionName();
	}
	return FText::FromString(TEXT("Audio Analyzer Asset Base"));
}

FLinearColor UAssetDefinition_AudioSynesthesiaDynamic::GetAssetColor() const
{
	if (SynesthesiaCDO)
	{
		return SynesthesiaCDO->GetTypeColor();
	}
	return FColor::White;
}

TSoftClassPtr<UObject> UAssetDefinition_AudioSynesthesiaDynamic::GetAssetClass() const
{
	if (SynesthesiaCDO)
	{
		if (UClass* SupportedClass = SynesthesiaCDO->GetSupportedClass())
		{
			return SupportedClass;
		}

		return SynesthesiaCDO->GetClass();
	}

	return UAudioAnalyzerAssetBase::StaticClass();
}

void UAssetDefinition_AudioSynesthesiaDynamic::Initialize(TSubclassOf<UAudioAnalyzerAssetBase> InClass)
{
	SynesthesiaCDO = TStrongObjectPtr(InClass->GetDefaultObject<UAudioAnalyzerAssetBase>());
}

#undef LOCTEXT_NAMESPACE
