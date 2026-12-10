// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API FAB_API

class UFbxImportUI;
class UInterchangePipelineStackOverride;

class FFabGenericImporter
{
private:
	static UE_API UObject* GetImportOptions(const FString& SourceFile, UObject* const OptionsOuter);
	static UE_API void CleanImportOptions(UObject* const Options);

public:
	static UE_API void ImportAsset(const TArray<FString>& Sources, const FString& Destination, const TFunction<void(const TArray<UObject*>&)>& Callback);
};

#undef UE_API
