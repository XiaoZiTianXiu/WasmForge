// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConcertLogGlobal.h"
#include "HAL/IConsoleManager.h"
#include "JsonObjectConverter.h"

namespace UE::MultiUserClient::Replication
{
/** Whether to log FMultiUser_ChangeRemote_Request & FMultiUser_ChangeRemote_Response received from other MU clients. */
extern TAutoConsoleVariable<bool> CVarLogRemoteChangeRequestsAndResponses;

/** Logs a Concert network message, which is USTRUCT(). */
template<typename TMessage>
static void LogNetworkMessage(const TAutoConsoleVariable<bool>& ShouldLog, const TMessage& Message)
{
	if (ShouldLog.GetValueOnAnyThread())
	{
		FString JsonString;
		FJsonObjectConverter::UStructToJsonObjectString(TMessage::StaticStruct(), &Message, JsonString, 0, 0);
		UE_LOGF(LogConcert, Log, "%ls\n%ls", *TMessage::StaticStruct()->GetName(), *JsonString);
	}
}
}
