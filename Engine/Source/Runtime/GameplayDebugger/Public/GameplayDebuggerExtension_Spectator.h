// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GameplayDebuggerExtension.h"

class ADebugCameraController;

class FGameplayDebuggerExtension_Spectator : public FGameplayDebuggerExtension
{
public:

	FGameplayDebuggerExtension_Spectator();

	virtual void OnDeactivated() override;
	virtual FString GetDescription() const override;

	static TSharedRef<FGameplayDebuggerExtension> MakeInstance();

protected:

	void ToggleSpectatorMode();

	uint32 bHasInputBinding : 1;
	mutable uint32 bIsCachedDescriptionValid : 1;
	mutable FString CachedDescription;
	TWeakObjectPtr<ADebugCameraController> SpectatorController;
};
