// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"
#include "AssetActionUtility.h"

#include "SubtitleAssetActionUtility.generated.h"

// Asset Action Utility class for any editor right-click actions relevant to subtitles.
UCLASS()
class USubtitleAssetActionUtility : public UAssetActionUtility
{
	GENERATED_BODY()

public:
	USubtitleAssetActionUtility();

	UFUNCTION(CallInEditor, Category="Subtitles")
	void ConvertBasicOverlaysToSubtitles();


};