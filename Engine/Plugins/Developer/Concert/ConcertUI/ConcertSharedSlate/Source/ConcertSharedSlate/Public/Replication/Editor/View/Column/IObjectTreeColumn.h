// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IReplicationTreeColumn.h"
#include "ReplicationColumnInfo.h"
#include "Replication/Editor/Model/Data/ReplicatedObjectData.h"

namespace UE::ConcertSharedSlate
{
	/** Holds information relevant to a row. */
	struct FObjectTreeRowContext
	{
		/** The data that is stored in the row */
		FReplicatedObjectData RowData;
	};
	
	using IObjectTreeColumn = IReplicationTreeColumn<FObjectTreeRowContext>;
	using FObjectColumnEntry = TReplicationColumnEntry<FObjectTreeRowContext>;
}
