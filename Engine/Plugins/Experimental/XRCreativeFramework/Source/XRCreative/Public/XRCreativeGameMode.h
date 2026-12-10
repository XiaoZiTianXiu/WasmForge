// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/GameModeBase.h"
#include "XRCreativeGameMode.generated.h"


class UXRCreativeToolset;


UCLASS()
class XRCREATIVE_API AXRCreativeGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	UXRCreativeToolset* GetToolset() const;

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="XR Creative")
	TSoftObjectPtr<UXRCreativeToolset> ToolsetClass;
};
