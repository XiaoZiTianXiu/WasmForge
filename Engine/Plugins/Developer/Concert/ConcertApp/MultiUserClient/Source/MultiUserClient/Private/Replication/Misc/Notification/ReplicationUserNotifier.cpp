// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ReplicationUserNotifier.h"

namespace UE::MultiUserClient::Replication
{
	FReplicationUserNotifier::FReplicationUserNotifier(
		IConcertClient& InClient,
		FOnlineClientManager& InReplicationClientManager,
		FMuteStateManager& InMuteManager
		)
		: SubmissionNotifier(InReplicationClientManager)
		, MutingNotifier(InMuteManager)
		, DuplicateClientNameNotifier(InClient, InReplicationClientManager)
	{}
}
