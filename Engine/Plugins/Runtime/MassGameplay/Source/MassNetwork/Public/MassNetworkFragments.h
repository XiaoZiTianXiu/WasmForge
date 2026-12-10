// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassCommonTypes.h"
#include "MassEntityTypes.h"
#include "MassNetworkFragments.generated.h"

/**
 * Per-entity FMassNetworkID storage; the canonical NetID slot for an entity.
 */
USTRUCT()
struct FMassNetworkIDFragment : public FMassFragment
{
	GENERATED_BODY()

	FMassNetworkID NetID;
};
