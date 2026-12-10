// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Replication/Processing/ObjectReplicationProcessor.h"

#include "ConcertMessageData.h"
#include "Replication/Processing/IReplicationDataSource.h"

namespace UE::ConcertSyncCore
{
	FObjectReplicationProcessor::FObjectReplicationProcessor(
		IReplicationDataSource& DataSource
		)
		: DataSource(DataSource)
	{}

	void FObjectReplicationProcessor::ProcessObjects(const FProcessObjectsParams& Params)
	{
		// TODO UE-190714: Respect time budget and prioritize objects
		DataSource.ConsumePendingObjects([this](const FPendingObjectReplicationInfo& ObjectInfo, IReplicationDataItem& Item)
		{
			ProcessObject(FObjectProcessArgs(ObjectInfo, Item));
		});
	}
}
