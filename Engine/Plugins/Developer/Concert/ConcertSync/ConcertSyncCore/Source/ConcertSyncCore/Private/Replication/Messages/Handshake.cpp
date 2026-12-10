// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Replication/Messages/Handshake.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(Handshake)

namespace UE::ConcertSyncCore::Replication
{
	FString LexJoinErrorCode(EJoinReplicationErrorCode ErrorCode)
	{
		static_assert(static_cast<int32>(EJoinReplicationErrorCode::Max) == 8, "Update JoinErrorCodeToText when you change entries");

		switch (ErrorCode)
		{
		case EJoinReplicationErrorCode::Success: return TEXT("Success");
		case EJoinReplicationErrorCode::NetworkError: return TEXT("NetworkError");
		case EJoinReplicationErrorCode::Cancelled: return TEXT("Cancelled");
		case EJoinReplicationErrorCode::AlreadyInProgress: return TEXT("AlreadyInProgress");
		case EJoinReplicationErrorCode::NotInAnyConcertSession: return TEXT("NotInAnyConcertSession");
		case EJoinReplicationErrorCode::InvalidClass: return TEXT("InvalidClass");
		case EJoinReplicationErrorCode::AlreadyInSession: return TEXT("AlreadyInSession");
		case EJoinReplicationErrorCode::DuplicateStreamId: return TEXT("DuplicateStreamId");
		case EJoinReplicationErrorCode::FailedToUnpackStream: return TEXT("FailedToUnpackStream");
		default: 
			return FString();
		}
	}
}
