// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Subsystems/GameInstanceSubsystem.h"

#include "AvaPlayableGroupSubsystem.generated.h"

class UAvaPlayableGroupManager;

UCLASS()
class UAvaPlayableGroupSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	//~ Begin UGameInstanceSubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End UGameInstanceSubsystem

	UPROPERTY()
	TObjectPtr<UAvaPlayableGroupManager> PlayableGroupManager;
};
