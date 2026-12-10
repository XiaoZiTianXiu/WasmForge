// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::Net
{

/** Replication conditions that can be set on replicated objects. */
enum class EReplicationCondition : uint32
{
	/**
	 * Similar to its ENetRole counterpart RoleAutonomous can only be set for a single connection. All other connections are assumed to have a "Simulated" object.
	 * @see UReplicationSystem::SetReplicationConditionConnectionFilter
	 */
	RoleAutonomous,
	/**
	 * ReplicatePhysics affects whether properties with a physics condition are replicated or not.
	 * It also affects which members of FReplicatedMovement are replicated. The condition is assumed to be false by default.
	 * @see UReplicationSystem::SetReplicationCondition
	 */ 
	ReplicatePhysics,
};

}
