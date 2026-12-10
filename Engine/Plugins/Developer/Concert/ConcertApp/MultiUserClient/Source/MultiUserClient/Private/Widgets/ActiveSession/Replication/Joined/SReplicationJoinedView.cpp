// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SReplicationJoinedView.h"

#include "IConcertSyncClient.h"
#include "Replication/MultiUserReplicationManager.h"
#include "Widgets/ActiveSession/Replication/Client/Multi/SAllClientsView.h"

namespace UE::MultiUserClient::Replication
{
	void SReplicationJoinedView::Construct(
		const FArguments& InArgs,
		const TSharedRef<FMultiUserReplicationManager>& InReplicationManager,
		const TSharedRef<IConcertSyncClient>& InClient
		)
	{
		ChildSlot
		[
			SAssignNew(AllClientsView, SAllClientsView, InClient->GetConcertClient(), *InReplicationManager)
		];
	}
}