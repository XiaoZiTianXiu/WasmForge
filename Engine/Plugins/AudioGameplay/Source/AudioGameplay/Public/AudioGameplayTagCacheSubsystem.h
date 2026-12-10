// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameplayTagContainer.h"
#include "MapAnyKey.h"
#include "Subsystems/WorldSubsystem.h"

#include "AudioGameplayTagCacheSubsystem.generated.h"

#define UE_API AUDIOGAMEPLAY_API

using FGameplayTagMap = UE::AudioGameplay::TMapAnyKey<FGameplayTag>;

/**
 * UAudioGameplayTagCacheSubsystem - Per world subsystem used to persist gameplay tags that are expensive to construct dynamically from parts
 */
UCLASS(MinimalAPI)
class UAudioGameplayTagCacheSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public: 

	UAudioGameplayTagCacheSubsystem() = default;
	virtual ~UAudioGameplayTagCacheSubsystem() = default;

	//~ Begin USubsystem interface
	UE_API virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	UE_API virtual void Deinitialize() override;
	//~ End USubsystem interface

	static UE_API UAudioGameplayTagCacheSubsystem* Get(const UWorld* WorldContext);

	FGameplayTagMap& GetTagCache()
	{
		return GameplayTagCache;
	}

protected:

	FGameplayTagMap GameplayTagCache;
};

#undef UE_API
