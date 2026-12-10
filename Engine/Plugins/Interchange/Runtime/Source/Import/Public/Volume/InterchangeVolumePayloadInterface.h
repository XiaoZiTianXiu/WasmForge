// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Volume/InterchangeVolumePayloadData.h"
#include "Volume/InterchangeVolumePayloadKey.h"

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "UObject/ObjectMacros.h"

#include "InterchangeVolumePayloadInterface.generated.h"

UINTERFACE(MinimalAPI)
class UInterchangeVolumePayloadInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * Payload interface for volume data (e.g. OpenVDB)
 */
class IInterchangeVolumePayloadInterface
{
	GENERATED_BODY()

public:
	virtual TOptional<UE::Interchange::FVolumePayloadData> GetVolumePayloadData(const UE::Interchange::FVolumePayloadKey& PayloadKey) const
	{
		return {};
	}
};

