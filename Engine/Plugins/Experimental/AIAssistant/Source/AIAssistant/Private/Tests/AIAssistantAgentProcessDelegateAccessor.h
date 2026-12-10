// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/UnrealString.h"

#include "AIAssistantAgentProcessDelegate.h"

namespace UE::AIAssistant
{
	// Test access to the protected methods called by the web page.
	class FAgentProcessDelegateAccessor
	{
	public:
		static void CallEnvironment(
			UAIAssistantAgentProcessDelegate& Delegate, const FString& RequestId)
		{
			Delegate.Environment(RequestId);
		}

		static void CallOpen(
			UAIAssistantAgentProcessDelegate& Delegate, const FString& RequestId)
		{
			Delegate.Open(RequestId);
		}

		static void CallWrite(
			UAIAssistantAgentProcessDelegate& Delegate,
			const FString& ChannelId, const FString& Payload)
		{
			Delegate.Write(ChannelId, Payload);
		}

		static void CallClose(UAIAssistantAgentProcessDelegate& Delegate, const FString& ChannelId)
		{
			Delegate.Close(ChannelId);
		}
	};
}
