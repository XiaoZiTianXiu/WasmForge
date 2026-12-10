// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ReplicationServer.h"

#include "ReplicationClient.h"
#include "Replication/ReplicationTestInterface.h"

namespace UE::ConcertSyncTests::Replication
{
	FReplicationServer::FReplicationServer(
		FAutomationTestBase& TestContext,
		EConcertSyncSessionFlags InSessionFlags,
		TSharedRef<ConcertSyncServer::Replication::IReplicationWorkspace> InWorkspace
		)
		: SessionFlags(InSessionFlags)
		, TestContext(TestContext)
		, ServerSessionMock(MakeShared<FConcertServerSessionMock>())
		, ReplicationWorkspace(MoveTemp(InWorkspace))
		, ServerReplicationManager(ConcertSyncServer::TestInterface::CreateServerReplicationManager(ServerSessionMock, *ReplicationWorkspace, InSessionFlags))
	{}

	FReplicationClient& FReplicationServer::ConnectClient(FConcertClientInfo ClientInfo)
	{
		const int32 UniqueId = Clients.Num() + 1;
		const FGuid ClientEndpointId(0, 0, 0, UniqueId); // {0, 0, 0, 0} is used by the server.
		
		// For convenience, ConnectClient auto-generates IDs so the testing code is easier to read.
		// FConcertSyncSessionDatabaseStatements::Statement_SetEndpointData, often called by tests via FConcertSyncSessionDatabase::SetEndpoint, has 
		// a NOT NULL constraint on UserName, so we'll automatically generate that if not specified.
		if (ClientInfo.UserName.IsEmpty())
		{
			ClientInfo.UserName = FString::Printf(TEXT("AutoUniqueName_%d"), UniqueId);
		}
		
		Clients.Add(MakeUnique<FReplicationClient>(ClientEndpointId, SessionFlags, *ServerSessionMock, TestContext, MoveTemp(ClientInfo)));
		ServerSessionMock->ConnectClient(ClientEndpointId, *(Clients.Last()->GetClientSessionMock()));
		return *Clients.Last();
	}

	void FReplicationServer::TickServer(float FakeDeltaTime)
	{
		ServerSessionMock->OnTick().Broadcast(*ServerSessionMock, FakeDeltaTime);
	}
}
