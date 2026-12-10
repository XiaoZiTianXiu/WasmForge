// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AllOfflineClientsSelectionModel.h"

#include "Replication/Client/Offline/OfflineClientManager.h"

namespace UE::MultiUserClient::Replication
{
	FAllOfflineClientsSelectionModel::FAllOfflineClientsSelectionModel(FOfflineClientManager& InClientManager)
		: ClientManager(InClientManager)
	{
		ClientManager.OnClientsChanged().AddRaw(this, &FAllOfflineClientsSelectionModel::OnClientsChanged);
	}

	FAllOfflineClientsSelectionModel::~FAllOfflineClientsSelectionModel()
	{
		ClientManager.OnClientsChanged().RemoveAll(this);
	}

	void FAllOfflineClientsSelectionModel::ForEachItem(TFunctionRef<EBreakBehavior(FOfflineClient&)> ProcessClient) const
	{
		ClientManager.ForEachClient([&ProcessClient](FOfflineClient& Client){ return ProcessClient(Client); });
	}

	void FAllOfflineClientsSelectionModel::OnClientsChanged()
	{
		OnSelectionChangedDelegate.Broadcast();
	}
}
