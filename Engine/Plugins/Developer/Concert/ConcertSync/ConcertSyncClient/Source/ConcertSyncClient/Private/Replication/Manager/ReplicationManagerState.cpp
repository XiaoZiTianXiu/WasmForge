// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ReplicationManagerState.h"

#include "ReplicationManager.h"

namespace UE::ConcertSyncClient::Replication
{
	FReplicationManagerState::FReplicationManagerState(FReplicationManager& Owner)
		: Owner(Owner)
	{}

	void FReplicationManagerState::ChangeState(TSharedRef<FReplicationManagerState> NewState)
	{
		// OnChangeState destroys us
		TSharedPtr<FReplicationManagerState> Guard = SharedThis(this);
		Owner.OnChangeState(MoveTemp(NewState));
		Owner.CurrentState->OnEnterState();
	}
}
