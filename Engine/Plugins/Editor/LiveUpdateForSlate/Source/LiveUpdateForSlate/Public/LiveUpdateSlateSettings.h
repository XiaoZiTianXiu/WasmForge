// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "LiveUpdateSlateSettings.generated.h"

UCLASS(config = EditorPerProjectUserSettings)
class LIVEUPDATEFORSLATE_API ULiveUpdateSlateSettings : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category=Slate, meta=(ToolTip="Refreshes the editor's Slate layout when Live Coding patches are complete."))
	bool bEnableLiveUpdateForSlate = true;
};
