// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

struct FConcertClientInfo;
struct FConcertBaseStreamInfo;
struct FGuid;

namespace UE::MultiUserClient
{
	/** Interface for querying information about an offline replication client. */
	class IOfflineReplicationClient
	{
	public:

		/** @return The client info this client had when they were last connected. */
		virtual const FConcertClientInfo& GetClientInfo() const = 0;
		/** @return The endpoint id this client had when they were last connected. */
		virtual const FGuid& GetLastAssociatedEndpoint() const = 0;
		/** @return The stream content that is expected to be reclaimed by this client when rejoining the session.  */
		virtual const FConcertBaseStreamInfo& GetPredictedStream() const = 0;

		virtual ~IOfflineReplicationClient() = default;
	};
}
