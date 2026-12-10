// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Replication/MultiUserReplicationCVars.h"

namespace UE::MultiUserClient::Replication
{
TAutoConsoleVariable<bool> CVarLogRemoteChangeRequestsAndResponses(
	TEXT("MultiUser.Replication.LogRemoteChangeRequestsAndResponses"),
	false,
	TEXT("Whether to log FMultiUser_ChangeRemote_Request & FMultiUser_ChangeRemote_Response received from other MU clients.")
	);
}
