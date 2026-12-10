// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"
#include "AvaRCControllerId.generated.h"

class URCVirtualPropertyBase;
class URemoteControlPreset;

/** Struct describing data to identify/find a Controller in a given preset */
USTRUCT(BlueprintType, DisplayName="Motion Design RC Controller Id")
struct FAvaRCControllerId
{
	GENERATED_BODY()

	FAvaRCControllerId() = default;

	AVALANCHEREMOTECONTROL_API explicit FAvaRCControllerId(URCVirtualPropertyBase* InController); 

	AVALANCHEREMOTECONTROL_API URCVirtualPropertyBase* FindController(URemoteControlPreset* InPreset) const;

	AVALANCHEREMOTECONTROL_API FText ToText() const;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Design Remote Control")
	FName Name;
};
