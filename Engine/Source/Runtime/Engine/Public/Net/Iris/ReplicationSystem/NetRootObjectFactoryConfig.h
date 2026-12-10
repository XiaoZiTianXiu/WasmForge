// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Containers/ContainersFwd.h"

#include "NetRootObjectFactoryConfig.generated.h"

USTRUCT()
struct FNetRootObjectFactoryExtensionConfig
{
	GENERATED_BODY()

	/** The object class specified by its fully qualified name to use the interface specified. */
	UPROPERTY()
	FString ObjectClassName;

	/** The class specified by its fully qualified name implementing the INetRootObjectFactoryExtension interface to use for the object class. Note that the interface class also need to derive from UObject. UNetRootObjectFactory will try to instantiate the class.*/
	UPROPERTY()
	FString InterfaceClassName;

	/** Whether subclasses should cache this config to speed up lookups. Unless caching classes that have no explicit config all configs will be traversed to find the best match. */
	UPROPERTY()
	bool bCacheSubclasses = false;
};

UCLASS(transient, minimalapi, config=Engine)
class UNetRootObjectFactoryConfig : public UObject
{
	GENERATED_BODY()

public:
	ENGINE_API TConstArrayView<FNetRootObjectFactoryExtensionConfig> GetFactoryExtensionConfigs() const;

protected:
	/** Array of classes with an associated INetRootObjectFactoryExtension. Subclasses not implementing the interface will use the same configured interface unless explicitly configured differently. */
	UPROPERTY(Config)
	TArray<FNetRootObjectFactoryExtensionConfig> FactoryExtensionConfigs;
};
