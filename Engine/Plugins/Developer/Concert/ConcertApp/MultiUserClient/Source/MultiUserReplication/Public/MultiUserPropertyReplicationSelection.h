// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "Replication/Data/ObjectReplicationMap.h"
#include "MultiUserPropertyReplicationSelection.generated.h"

/**
 * Holds the objects and properties to be replicated.
 *
 * Separate from UMultiUserReplicationStreamAsset so editor UI code editing it can be easily exist independently from
 * UMultiUserReplicationStreamAsset.
 */
UCLASS()
class MULTIUSERREPLICATION_API UMultiUserPropertyReplicationSelection : public UObject
{
	GENERATED_BODY()
public:

	UPROPERTY()
	FConcertObjectReplicationMap ReplicationMap;
};
