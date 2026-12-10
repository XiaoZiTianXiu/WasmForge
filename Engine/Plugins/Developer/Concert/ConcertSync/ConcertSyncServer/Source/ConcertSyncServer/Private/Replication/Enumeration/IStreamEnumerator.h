// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/EBreakBehavior.h"
#include "Templates/Function.h"

struct FConcertReplicationStream;
struct FGuid;

namespace UE::ConcertSyncServer::Replication
{
	/** Provides a way to extract all streams registered to a given client. */
	class IStreamEnumerator
	{
	public:

		/** Provides a way to extract all streams registered to a given client. */
		virtual void ForEachStream(const FGuid& ClientEndpointId, TFunctionRef<EBreakBehavior(const FConcertReplicationStream& Stream)> Callback) const = 0;

		virtual ~IStreamEnumerator() = default;
	};
}