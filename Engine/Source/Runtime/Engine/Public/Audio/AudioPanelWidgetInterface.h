// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Class.h"
#include "UObject/Interface.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"

#include "AudioPanelWidgetInterface.generated.h"


UINTERFACE(MinimalAPI)
class UAudioPanelWidgetInterface : public UInterface
{
	GENERATED_BODY()
};

class IAudioPanelWidgetInterface
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintImplementableEvent)
	ENGINE_API FText GetEditorName();

	UFUNCTION(BlueprintImplementableEvent)
	ENGINE_API FName GetIconBrushName();
};
