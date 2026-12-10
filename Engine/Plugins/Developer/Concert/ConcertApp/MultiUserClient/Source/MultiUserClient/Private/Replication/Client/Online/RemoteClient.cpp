// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RemoteClient.h"

#include "IConcertClient.h"
#include "Assets/MultiUserReplicationClientPreset.h"
#include "Replication/Authority/AuthoritySynchronizer_RemoteClient.h"
#include "Replication/Stream/StreamSynchronizer_RemoteClient.h"
#include "Replication/Submission/Remote/SubmissionWorkflow_RemoteClient.h"

namespace UE::MultiUserClient::Replication
{
	FRemoteClient::FRemoteClient(
		const FGuid& InConcertClientId,
		FReplicationDiscoveryContainer& InDiscoveryContainer,
		TSharedRef<IConcertClient> InClient,
		FGlobalAuthorityCache& InAuthorityCache,
		UMultiUserReplicationStream& InClientStreamContent,
		FStreamAndAuthorityQueryService& QueryService
		)
		: FOnlineClient(
			InConcertClientId,
			InDiscoveryContainer,
			InAuthorityCache,
			InClientStreamContent,
			MakeUnique<FStreamSynchronizer_RemoteClient>(InConcertClientId, QueryService),
			MakeUnique<FAuthoritySynchronizer_RemoteClient>(InConcertClientId,QueryService),
			MakeUnique<FSubmissionWorkflow_RemoteClient>(InClient->GetCurrentSession().ToSharedRef(), InConcertClientId))
	{}
}
