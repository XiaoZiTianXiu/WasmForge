// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ClientReplicationDataQueuer.h"

#include "Replication/IConcertClientReplicationBridge.h"

namespace UE::ConcertSyncClient::Replication
{
	TSharedRef<FClientReplicationDataQueuer> FClientReplicationDataQueuer::Make(
		IConcertClientReplicationBridge& ReplicationBridge,
		ConcertSyncCore::FObjectReplicationCache& InReplicationCache
		)
	{
		TSharedRef<FClientReplicationDataQueuer> Result = MakeShared<FClientReplicationDataQueuer>(ReplicationBridge);
		Result->BindToCache(InReplicationCache);
		return Result;
	}
	
	FClientReplicationDataQueuer::FClientReplicationDataQueuer(IConcertClientReplicationBridge& ReplicationBridge)
		: ReplicationBridge(ReplicationBridge)
	{}

	bool FClientReplicationDataQueuer::WantsToAcceptObject(const FConcertReplicatedObjectId& Object) const
	{
		// The server tries not to send objects to are unavailable but it could happen the object becomes unavailable while data is underway
		const bool bIsAvailable = ReplicationBridge.IsObjectAvailable(Object.Object);
		return bIsAvailable;
	}
}
