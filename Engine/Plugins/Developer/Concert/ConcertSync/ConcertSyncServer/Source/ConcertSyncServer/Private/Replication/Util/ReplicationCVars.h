// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/IConsoleManager.h"

namespace UE::ConcertSyncServer::Replication
{
/** Whether to log requests and responses to streams on the server. */
extern TAutoConsoleVariable<bool> CVarLogStreamRequestsAndResponsesOnServer;
	
/** Whether to log requests and responses to authority on the server. */
extern TAutoConsoleVariable<bool> CVarLogAuthorityRequestsAndResponsesOnServer;
}
