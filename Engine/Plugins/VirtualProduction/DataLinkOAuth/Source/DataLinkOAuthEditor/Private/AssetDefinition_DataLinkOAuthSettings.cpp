// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_DataLinkOAuthSettings.h"
#include "DataLinkOAuthSettings.h"

#define LOCTEXT_NAMESPACE "AssetDefinition_DataLinkOAuthSettings"

FText UAssetDefinition_DataLinkOAuthSettings::GetAssetDisplayName() const
{
	return LOCTEXT("AssetDisplayName", "Data Link OAuth Settings");
}

FLinearColor UAssetDefinition_DataLinkOAuthSettings::GetAssetColor() const
{
	return FLinearColor(FColor(30,144,255));
}

TSoftClassPtr<UObject> UAssetDefinition_DataLinkOAuthSettings::GetAssetClass() const
{
	return UDataLinkOAuthSettings::StaticClass();
}

#undef LOCTEXT_NAMESPACE
