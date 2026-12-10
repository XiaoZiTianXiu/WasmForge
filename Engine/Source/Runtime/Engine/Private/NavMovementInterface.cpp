// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameFramework/NavMovementInterface.h"
#include "AI/Navigation/NavAgentInterface.h"
#include "AI/Navigation/PathFollowingAgentInterface.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NavMovementInterface)

void INavMovementInterface::StopActiveMovement()
{
	if (!GetNavMovementProperties()->bStopMovementAbortPaths)
	{
		return;
	}

	IPathFollowingAgentInterface* PFAgent = GetPathFollowingAgent();
	if (PFAgent)
	{
		PFAgent->OnUnableToMove(*Cast<UObject>(this));
	}
}

void INavMovementInterface::StopMovementKeepPathing()
{
	FNavMovementProperties* NavMovementProperties = GetNavMovementProperties();
	NavMovementProperties->bStopMovementAbortPaths = false;
	StopMovementImmediately();
	NavMovementProperties->bStopMovementAbortPaths = true;
}

FVector INavMovementInterface::GetNavLocation() const
{
	const INavAgentInterface* MyOwner = Cast<INavAgentInterface>(GetOwnerAsObject());
	return MyOwner ? MyOwner->GetNavAgentLocation() : FNavigationSystem::InvalidLocation; 
}

float INavMovementInterface::GetPathFollowingBrakingDistance(float MaxSpeed) const
{
	const FNavMovementProperties NavMovementProperties = GetNavMovementProperties();
	return NavMovementProperties.bUseFixedBrakingDistanceForPaths ? NavMovementProperties.FixedPathBrakingDistance : MaxSpeed;
}

void INavMovementInterface::SetFixedBrakingDistance(float DistanceToEndOfPath)
{
	if (DistanceToEndOfPath > UE_KINDA_SMALL_NUMBER)
	{
		FNavMovementProperties* NavMovementProperties = GetNavMovementProperties();
		NavMovementProperties->bUseFixedBrakingDistanceForPaths = true;
		NavMovementProperties->FixedPathBrakingDistance = DistanceToEndOfPath;
	}
}

bool INavMovementInterface::UseAccelerationForPathFollowing() const
{
	return GetNavMovementProperties().bUseAccelerationForPaths;
}
