// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Iris/IrisConstants.h"

class UReplicationSystem;
class UObjectReplicationBridge;

// From UObjectGlobals.h
typedef int32 TAsyncLoadPriority;

// Forward declarations
namespace UE::Net
{
	class FNetTokenStoreState;
	class FStringTokenStore;
}

namespace UE::Net::Private
{
	class FNetExportContext;
	class FNetPendingBatches;
}

// Definitions
namespace UE::Net
{
	struct FNetObjectResolveContext
	{
		FNetTokenStoreState* RemoteNetTokenStoreState = nullptr;
		uint32 ConnectionId = InvalidConnectionId;
		TAsyncLoadPriority AsyncLoadingPriority = INDEX_NONE; // default to -1 to trap codepaths that are missing the assignment
		bool bForceSyncLoad = false;
		UReplicationSystem* ReplicationSystem = nullptr;
	};
}
