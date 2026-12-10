// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreTypes.h"
#include "Iris/ReplicationSystem/NetRefHandle.h"
#include "NetBlobHandlerDefinitions.generated.h"

namespace UE::Net::Private
{
	class FNetBlobHandlerManager;
}

USTRUCT()
struct FNetBlobHandlerDefinition
{
	GENERATED_BODY()

	/**
	 * UClass name of the UNetObjectHandler derived class.
	 * In order for a handler to be successfully registered via UReplicationSystem::RegisterNetBlobHandler
	 * the handler class must match one of the definitions.
	 */
	UPROPERTY()
	FName ClassName;
};

/** Configurable net blob handler definitions. */
UCLASS(MinimalAPI, transient, config=Engine)
class UNetBlobHandlerDefinitions : public UObject
{
	GENERATED_BODY()

protected:
	UNetBlobHandlerDefinitions();

private:
	friend UE::Net::Private::FNetBlobHandlerManager;

	UPROPERTY(Config)
	TArray<FNetBlobHandlerDefinition> NetBlobHandlerDefinitions;

#if WITH_AUTOMATION_WORKER
public:
	TArray<FNetBlobHandlerDefinition>& ReadWriteHandlerDefinitions() { return NetBlobHandlerDefinitions; }
#endif
};
