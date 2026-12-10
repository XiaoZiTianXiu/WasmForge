// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/CheatManager.h"

#include "SlateIMInGameWidgetCheatManager.generated.h"

UCLASS()
class USlateIMInGameWidgetCheatManager : public UCheatManagerExtension
{
	GENERATED_BODY()

public:
	USlateIMInGameWidgetCheatManager();

	UFUNCTION(Exec)
	void ToggleSlateIMInGameWidget(const FString& Path) const;

private:
	UFUNCTION(Exec)
	void EnableInGameWidgetFromClass(const FString& ClassPath, const bool bEnable) const;
};