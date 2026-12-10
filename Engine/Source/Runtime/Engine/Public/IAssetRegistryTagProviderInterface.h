// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IAssetRegistryTagProviderInterface.generated.h"

/**
 * Interface to allow for CDO to add additional tags to generated class
 */
UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UAssetRegistryTagProviderInterface : public UInterface
{
	GENERATED_BODY()
};

class IAssetRegistryTagProviderInterface
{
	GENERATED_BODY()

public:

	/** By default calls 'GetAssetRegistryTags' on the CDO, to add the BP's tags to the BPGC. */
	virtual bool ShouldAddCDOTagsToBlueprintClass() const { return false; }
};
