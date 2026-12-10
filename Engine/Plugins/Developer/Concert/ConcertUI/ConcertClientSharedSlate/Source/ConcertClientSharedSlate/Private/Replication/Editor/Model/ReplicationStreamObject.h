// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Replication/Data/ObjectReplicationMap.h"
#include "UObject/Object.h"
#include "ReplicationStreamObject.generated.h"

/** UObject wrapper to allow transactions on FConcertObjectReplicationMap. */
UCLASS()
class UReplicationStreamObject : public UObject
{
	GENERATED_BODY()
public:
	
	UPROPERTY()
	FConcertObjectReplicationMap ReplicationMap;
};