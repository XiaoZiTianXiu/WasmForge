// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Assets/MultiUserReplicationStream.h"

#include "Replication/Data/ReplicationStream.h"

UMultiUserReplicationStream::UMultiUserReplicationStream()
{
	// To avoid issues with delta serialization the CDO is always 0
	StreamId = HasAnyFlags(RF_ClassDefaultObject)
		? FGuid{}
		: FGuid::NewGuid();
}

FConcertReplicationStream UMultiUserReplicationStream::GenerateDescription() const
{
	return { StreamId, ReplicationMap };
}
