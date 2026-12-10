// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"

enum class EConcertLogMessageAction : uint8;

namespace UE::MultiUserServer::MessageActionUtils
{
	/** Gets all message action names */
	TSet<FName> GetAllMessageActionNames();
	TSet<EConcertLogMessageAction> GetAllMessageActions();

	FName ConvertActionToName(EConcertLogMessageAction MessageAction);
	FString GetActionDisplayString(EConcertLogMessageAction MessageAction);
	FString GetActionDisplayString(FName MessageActionName);
};
