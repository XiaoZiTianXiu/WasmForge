// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AuthoritySynchronizer_LocalClient.h"

#include "IConcertSyncClient.h"
#include "Replication/IConcertClientReplicationManager.h"

namespace UE::MultiUserClient::Replication
{
	FAuthoritySynchronizer_LocalClient::FAuthoritySynchronizer_LocalClient(TSharedRef<IConcertSyncClient> InClient)
		: Client(MoveTemp(InClient))
	{
		IConcertClientReplicationManager* ReplicationManager = Client->GetReplicationManager();
		if (ensure(ReplicationManager))
		{
			ReplicationManager->OnPostAuthorityChanged().AddRaw(this, &FAuthoritySynchronizer_LocalClient::OnAuthorityChanged);
		}
	}

	FAuthoritySynchronizer_LocalClient::~FAuthoritySynchronizer_LocalClient()
	{
		if (IConcertClientReplicationManager* ReplicationManager = Client->GetReplicationManager())
		{
			ReplicationManager->OnPostAuthorityChanged().RemoveAll(this);
		}
	}

	bool FAuthoritySynchronizer_LocalClient::HasAuthorityOver(const FSoftObjectPath& ObjectPath) const
	{
		const IConcertClientReplicationManager* ReplicationManager = Client->GetReplicationManager();
		return ensure(ReplicationManager) && !ReplicationManager->GetClientOwnedStreamsForObject(ObjectPath).IsEmpty();
	}

	bool FAuthoritySynchronizer_LocalClient::HasAnyAuthority() const
	{
		const IConcertClientReplicationManager* ReplicationManager = Client->GetReplicationManager();
		if (!ensure(ReplicationManager))
		{
			return false;
		}
		
		bool bReached = false;
		ReplicationManager->ForEachClientOwnedObject([&bReached](const FSoftObjectPath& Object, TSet<FGuid>&& OwningStreams)
		{
			bReached = true;
			return EBreakBehavior::Break;
		});
		return bReached;
	}

	void FAuthoritySynchronizer_LocalClient::OnAuthorityChanged() const
	{
		OnServerStateChangedDelegate.Broadcast();
	}
}
