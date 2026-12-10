// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "GoogleARCoreServicesEditorSettings.generated.h"

/**
* Helper class used to expose GoogleARCoreServices setting in the Editor plugin settings.
*/
UCLASS(config = Engine, defaultconfig)
class GOOGLEARCORESERVICES_API UGoogleARCoreServicesEditorSettings : public UObject
{
	GENERATED_BODY()

public:
	/** The API key for GoogleARCoreServices on Android platform. */
	UPROPERTY(EditAnywhere, config, Category = "ARCore Services Plugin Settings", meta = (ShowOnlyInnerProperties))
	FString AndroidAPIKey;

	/** The API key for GoogleARCoreServices on iOS platform. */
	UPROPERTY(EditAnywhere, config, Category = "ARCore Services Plugin Settings", meta = (ShowOnlyInnerProperties))
	FString IOSAPIKey;
};