// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class IConcertClientPackageBridge;
class IConcertClientReplicationBridge;
class IConcertClientTransactionBridge;

namespace UE::ConcertSyncClient
{
	struct FConcertBridges
	{
		/** Package bridge used by sessions of this client */
		IConcertClientPackageBridge* PackageBridge;
		/** Transaction bridge used by sessions of this client */
		IConcertClientTransactionBridge* TransactionBridge;
		/** Replication bridge used by sessions of this client */
		IConcertClientReplicationBridge* ReplicationBridge;

		bool IsValid() const { return PackageBridge && TransactionBridge && ReplicationBridge; }
	};
}

