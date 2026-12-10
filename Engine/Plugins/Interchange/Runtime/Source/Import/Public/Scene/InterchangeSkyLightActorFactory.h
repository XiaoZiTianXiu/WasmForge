// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Scene/InterchangeActorFactory.h"

#include "InterchangeSkyLightActorFactory.generated.h"

#define UE_API INTERCHANGEIMPORT_API

UCLASS(MinimalAPI, BlueprintType)
class UInterchangeSkyLightActorFactory : public UInterchangeActorFactory
{
	GENERATED_BODY()

public:
	UE_API virtual UClass* GetFactoryClass() const override;
	UE_API virtual void SetupObject_GameThread(const FSetupObjectParams& Arguments) override;

protected:
	UE_API virtual UObject* ProcessActor(
		class AActor& SpawnedActor,
		const UInterchangeActorFactoryNode& FactoryNode,
		const UInterchangeBaseNodeContainer& NodeContainer,
		const FImportSceneObjectsParams& Params
	) override;
};

#undef UE_API
