// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Config/LocalFavoriteUserAssetTagsConfig.h"
#include "Engine/DeveloperSettings.h"
#include "ProjectUserAssetTagSettings.generated.h"

/**
 * 
 */
UCLASS(Config=Editor, DefaultConfig, DisplayName="User Asset Tags", MinimalAPI)
class UProjectUserAssetTagSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Config, Category="UserAssetTags")
	TMap<FSoftClassPath, FPerTypeFavoriteUserAssetTags> UserAssetTagsPerType;

	TSet<FName> GetProjectUserAssetTagsForClass(const UClass* Class) const;

	virtual FName GetCategoryName() const override;
};
