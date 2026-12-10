// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition/AssetDefinition_MediaOutput.h"
#include "MediaOutput.h"

FLinearColor UAssetDefinition_MediaOutput::GetAssetColor() const
{
	return FColor::White;
}

TSoftClassPtr<UObject> UAssetDefinition_MediaOutput::GetAssetClass() const
{
	return UMediaOutput::StaticClass();
}

bool UAssetDefinition_MediaOutput::CanImport() const
{
	return false;
}
