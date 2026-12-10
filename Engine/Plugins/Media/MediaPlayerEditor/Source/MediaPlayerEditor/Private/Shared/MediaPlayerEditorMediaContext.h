// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Object.h"
#include "ToolMenus.h"

#include "MediaPlayerEditorMediaContext.generated.h"

class SMediaPlayerEditorMedia;

UCLASS(MinimalAPI, BlueprintType)
class UMediaPlayerEditorMediaContext : public UToolMenuContextBase
{
	GENERATED_BODY()

public:	

	void InitContext(UObject* InSelectedAsset, FName InStyleSetName = NAME_None)
	{
		SelectedAsset = InSelectedAsset;
		StyleSetName = InStyleSetName;
	}

	UPROPERTY(BlueprintReadWrite, Category = "Editor Menus")
	TObjectPtr<UObject> SelectedAsset;

	UPROPERTY(BlueprintReadWrite, Category = "Editor Menus")
	FName StyleSetName;

	TWeakPtr<SMediaPlayerEditorMedia> MediaPlayerEditorMedia;
};
