// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/ContainersFwd.h"

struct FConcertReplicationStream;
struct FConcertReplication_ChangeStream_Response;
struct FConcertReplication_ChangeStream_Request;

namespace UE::ConcertSyncServer::Replication
{
	class FAuthorityManager;
	class FConcertReplicationClient;

	/**
	 * Checks whether the stream change is valid to make and puts all errors into OutResponse.
	 * @return Whether the request is valid.
	 */
	bool ValidateStreamChangeRequest(
		const FGuid& ClientEndpointId,
		const TConstArrayView<FConcertReplicationStream>& Streams,
		const FAuthorityManager& AuthorityManager,
		const FConcertReplication_ChangeStream_Request& Request,
		FConcertReplication_ChangeStream_Response& OutResponse
		);
	
	/** @return Whether the request is valid. */
	bool ValidateStreamChangeRequest(
		const FGuid& ClientEndpointId,
		const TConstArrayView<FConcertReplicationStream>& Streams,
		const FAuthorityManager& AuthorityManager,
		const FConcertReplication_ChangeStream_Request& Request
		);
}


