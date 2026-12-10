// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/EBreakBehavior.h"
#include "Templates/Function.h"

struct FConcertReplicationStream;
struct FGuid;

namespace UE::ConcertSyncServer::Replication
{
	/** Iterates through all clients have registered to send any data. */
	class IClientEnumerator
	{
	public:

		/** Iterates through all clients have registered to send any data. */
		virtual void ForEachReplicationClient(TFunctionRef<EBreakBehavior(const FGuid& ClientEndpointId)> Callback) const = 0;
		
		virtual ~IClientEnumerator() = default;
	};
}