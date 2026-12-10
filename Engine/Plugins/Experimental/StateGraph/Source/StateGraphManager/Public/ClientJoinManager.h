// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/**
 * State graph manager for a client when joining a server.
 */

#include "StateGraphManager.h"
#include "Subsystems/GameInstanceSubsystem.h"

#include "ClientJoinManager.generated.h"

namespace UE::ClientJoin::Name
{
STATEGRAPHMANAGER_API extern const FName StateGraph;
} // UE::ClientJoin::Name

/** Subsystem manager that other modules and subsystems can depend on to add ClientJoin state graph delegates with. */
UCLASS(MinimalAPI)
class UClientJoinManager : public UGameInstanceSubsystem, public UE::FStateGraphManagerTracked
{
	GENERATED_BODY()

public:
	virtual FName GetStateGraphName() const override
	{
		return UE::ClientJoin::Name::StateGraph;
	}
};
