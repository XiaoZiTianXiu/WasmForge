// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AuthoritySynchronizer_RemoteClient.h"

#include "Replication/Misc/Query/StreamAndAuthorityQueryService.h"

namespace UE::MultiUserClient::Replication
{
	FAuthoritySynchronizer_RemoteClient::FAuthoritySynchronizer_RemoteClient(const FGuid& RemoteEndpointId, FStreamAndAuthorityQueryService& InQueryService)
		: QueryService(InQueryService)
		, QueryStreamHandle(
    		QueryService.RegisterAuthorityQuery(
    			RemoteEndpointId,
    			FAuthorityQueryDelegate::CreateRaw(this, &FAuthoritySynchronizer_RemoteClient::HandleAuthorityQuery)
    			)
    		)
	{}

	FAuthoritySynchronizer_RemoteClient::~FAuthoritySynchronizer_RemoteClient()
	{
		QueryService.UnregisterAuthorityQuery(QueryStreamHandle);
	}

	bool FAuthoritySynchronizer_RemoteClient::HasAnyAuthority() const
	{
		return !LastServerState.IsEmpty();
	}

	void FAuthoritySynchronizer_RemoteClient::HandleAuthorityQuery(const TArray<FConcertAuthorityClientInfo>& PerStreamAuthority)
	{
		TSet<FSoftObjectPath> OldServerState = MoveTemp(LastServerState);
		for (const FConcertAuthorityClientInfo& Info : PerStreamAuthority)
		{
			LastServerState.Append(Info.AuthoredObjects);
		}
		
		const bool bAreEqual = OldServerState.Num() == LastServerState.Num() && LastServerState.Includes(OldServerState);
		if (!bAreEqual)
		{
			OnServerStateChangedDelegate.Broadcast();
		}
	}
}
