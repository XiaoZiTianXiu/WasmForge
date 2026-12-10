// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Guid.h"
#include "Replication/Data/ConcertPropertySelection.h"
#include "Replication/Data/SequenceId.h"

namespace UE::ConcertSyncClient
{
struct FObjectInfo
{
	/** The replication stream producing this object's data */
	FGuid StreamId;
	/** The properties to replicate */
	FConcertPropertySelection SelectedProperties;
			
	/** Incremented every time replication data is sent out. Used for performance tracing. */
	ConcertSyncCore::FSequenceId ReplicationSequenceId = 0;
};
}
