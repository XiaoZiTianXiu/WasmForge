// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MediaProfileSettingsCustomizationOptions.generated.h"

/**
 *
 */
USTRUCT()
struct FMediaProfileSettingsCustomizationOptions
{
	GENERATED_BODY()

public:
	FMediaProfileSettingsCustomizationOptions();

	/** The location where the proxies should be created. */
	UPROPERTY(EditAnywhere, Category="Options", meta=(ContentDir))
	FDirectoryPath ProxiesLocation;

	/** The number of input source Unreal may capture. */
	UPROPERTY(EditAnywhere, Category="Options", meta=(UIMin="0", UIMax="8"))
	int32 NumberOfSourceProxies;

	/** The number of output Unreal may generate. */
	UPROPERTY(EditAnywhere, Category="Options", meta=(UIMin="0", UIMax="8"))
	int32 NumberOfOutputProxies;

	/** Create 1 media bundle for every source proxy created. */
	UPROPERTY(EditAnywhere, Category="Options")
	bool bShouldCreateBundle;

	/** The location where the bundles should be created. */
	UPROPERTY(EditAnywhere, Category = "Options", meta = (ContentDir, EditCondition="bShouldCreateBundle"))
	FDirectoryPath BundlesLocation;

	bool IsValid() const;
};
