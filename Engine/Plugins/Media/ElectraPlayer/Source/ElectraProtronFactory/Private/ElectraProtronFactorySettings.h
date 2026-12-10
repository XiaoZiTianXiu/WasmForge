// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ElectraProtronFactorySettings.generated.h"

/**
 * Settings for the Electra Protron Factory module.
 */
UCLASS(config=Engine)
class UElectraProtronFactorySettings : public UObject
{
	GENERATED_BODY()
	
public:
	/** When the media source leaves the player selection to automatic, Protron will be used instead of Electra in editor. */
	UPROPERTY(config, EditAnywhere, Category=General)
	bool bPreferProtronInEditor = false;

	/** When the media source leaves the player selection to automatic, Protron will be used instead of Electra in game. */
	UPROPERTY(config, EditAnywhere, Category=General)
	bool bPreferProtronInGame = false;
};