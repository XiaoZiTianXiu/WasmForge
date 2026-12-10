// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/TokenizedMessage.h"

/** Class used to log messages from CO compilations and COI updates to the open editor. */
class IMutableEditorLogger
{
public:

	virtual ~IMutableEditorLogger() = default;

	/** Logs the Message */
	virtual bool LogMessage(TSharedRef<FTokenizedMessage> Message) = 0;

	/** Clears all the visible Logs */
	virtual void ClearLogMessageList() = 0;
};

