// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AllOnlineClientsSelectionModel.h"

#include "Replication/Client/Online/OnlineClientManager.h"

namespace UE::MultiUserClient::Replication
{
	FAllOnlineClientsSelectionModel::FAllOnlineClientsSelectionModel(FOnlineClientManager& InClientManager)
		: ClientManager(InClientManager)
	{
		ClientManager.OnRemoteClientsChanged().AddRaw(this, &FAllOnlineClientsSelectionModel::OnRemoteClientsChanged);
	}

	FAllOnlineClientsSelectionModel::~FAllOnlineClientsSelectionModel()
	{
		ClientManager.OnRemoteClientsChanged().RemoveAll(this);
	}

	void FAllOnlineClientsSelectionModel::ForEachItem(TFunctionRef<EBreakBehavior(FOnlineClient&)> ProcessClient) const
	{
		ClientManager.ForEachClient(ProcessClient);
	}

	void FAllOnlineClientsSelectionModel::OnRemoteClientsChanged()
	{
		OnSelectionChangedDelegate.Broadcast();
	}
}
