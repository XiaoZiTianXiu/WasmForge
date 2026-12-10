// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OfflineClient.h"

#include "Replication/ReplicationWidgetFactories.h"

namespace UE::MultiUserClient::Replication
{
	FOfflineClient::FOfflineClient(
		IConcertClientWorkspace& InWorkspace,
		FConcertClientInfo InClientInfo,
		const FGuid& LastAssociatedEndpoint
		)
		: ClientInfo(MoveTemp(InClientInfo))
		, LastAssociatedEndpoint(LastAssociatedEndpoint)
		, ContentPredictor(InWorkspace, ClientInfo)
		, StreamModel(
			ConcertSharedSlate::CreateReadOnlyStreamModel(
				TAttribute<const FConcertObjectReplicationMap*>::CreateLambda(
					[this]{ return &ContentPredictor.GetServerState(); }
					)
				)
			)
	{
		ContentPredictor.OnPredictionChanged().AddLambda([this]
		{
			OnStreamPredictionChangedDelegate.Broadcast();
		});
	}
}
