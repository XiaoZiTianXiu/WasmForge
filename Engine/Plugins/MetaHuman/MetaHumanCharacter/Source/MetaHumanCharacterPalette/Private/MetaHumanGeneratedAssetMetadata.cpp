// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanGeneratedAssetMetadata.h"

FMetaHumanGeneratedAssetMetadata::FMetaHumanGeneratedAssetMetadata(TObjectPtr<UObject> InObject, const FString& InPreferredSubfolderPath, const FString& InPreferredName, bool bInSubfolderIsAbsolute)
	: Object(InObject)
	, PreferredSubfolderPath(InPreferredSubfolderPath)
	, bSubfolderIsAbsolute(bInSubfolderIsAbsolute)
	, PreferredName(InPreferredName)
{
}
