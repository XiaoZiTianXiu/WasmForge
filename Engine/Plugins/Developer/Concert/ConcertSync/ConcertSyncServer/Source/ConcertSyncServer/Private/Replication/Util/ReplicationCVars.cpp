// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ReplicationCVars.h"

namespace UE::ConcertSyncServer::Replication
{
TAutoConsoleVariable<bool> CVarLogStreamRequestsAndResponsesOnServer(
	TEXT("Concert.Replication.LogStreamRequestsAndResponsesOnServer"),
	false,
	TEXT("Whether to log changes to streams.")
	);
	
TAutoConsoleVariable<bool> CVarLogAuthorityRequestsAndResponsesOnServer(
	TEXT("Concert.Replication.LogAuthorityRequestsAndResponsesOnServer"),
	false,
	TEXT("Whether to log changes to authority.")
	);
}