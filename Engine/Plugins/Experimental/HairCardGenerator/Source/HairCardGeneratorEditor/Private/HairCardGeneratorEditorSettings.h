// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "HairCardGeneratorEditorSettings.generated.h"

enum class EHairAtlasTextureType : uint8;


UCLASS(config = Editor)
class UHairCardGeneratorEditorSettings : public UObject
{
	GENERATED_BODY()

public:
	UHairCardGeneratorEditorSettings();

	UPROPERTY(Config)
	FString HairCardAssetNameFormat;

	UPROPERTY(Config)
	FString HairCardAssetPathFormat;
};