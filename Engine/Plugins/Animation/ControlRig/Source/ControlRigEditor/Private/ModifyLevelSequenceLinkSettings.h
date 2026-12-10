// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "LevelSequenceAnimSequenceLink.h"
#include "ModifyLevelSequenceLinkSettings.generated.h"

//Object to hold the LinkItem so we can modify it in asset details
UCLASS(Transient)
class UModifyLevelSequenceLinkSettings : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = Property, meta = (ShowOnlyInnerProperties))
	FLevelSequenceAnimSequenceLinkItem LinkItem;
};
