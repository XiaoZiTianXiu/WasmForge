// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMessageBusTesterLogger.h"



/**
 *  
 */
class FMessageBusTesterLogger : public IMessageBusTesterLogger
{
public:


	//~Begin IMessageBusTesterLogger interface
	virtual void Log(const FName& TesterName, FString&& InLogMessage, EMessageSeverity::Type Verbosity /* = EMessageSeverity::Info */) override;
	virtual void ClearLog() override;
	virtual FOnMessageBusTesterNewLogReceived& OnMessageBusTesterNewLogReceived() override { return NewLogReceivedDelegate; }
	virtual FOnMessageBusTesterLogCleared& OnMessageBusTesterLogCleared() override { return LogClearedDelegate; }
	//~End IMessageBusTesterLogger


private:

	TArray<TSharedPtr<FMessageBusTesterLogEntry>> Entries;

	FOnMessageBusTesterNewLogReceived NewLogReceivedDelegate;
	FOnMessageBusTesterLogCleared LogClearedDelegate;
};
