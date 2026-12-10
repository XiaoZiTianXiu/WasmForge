// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LevelVariantSetsFunctionDirector.generated.h"

#define UE_API VARIANTMANAGERCONTENT_API

class ULevelVariantSetsFunctionDirector;

DECLARE_MULTICAST_DELEGATE_OneParam(OnDirectorDestroyed, ULevelVariantSetsFunctionDirector*);

UCLASS(MinimalAPI, Blueprintable)
class ULevelVariantSetsFunctionDirector : public UObject
{
public:
	GENERATED_BODY()

	~ULevelVariantSetsFunctionDirector() = default;

	virtual void BeginDestroy() override
	{
		OnDestroy.Broadcast(this);
		Super::BeginDestroy();
	}

	OnDirectorDestroyed& GetOnDestroy()
	{
		return OnDestroy;
	}

	UE_API virtual UWorld* GetWorld() const override;

	// Called from our destructor
	// Mainly used by levelvariantsets to keep track of when a director becomes invalid and
	// we need to create a new one for that world
	OnDirectorDestroyed OnDestroy;
};

#undef UE_API
