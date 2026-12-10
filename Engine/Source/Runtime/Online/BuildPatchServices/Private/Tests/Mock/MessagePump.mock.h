// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Installer/MessagePump.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace BuildPatchServices
{
	class FMockMessagePump
		: public IMessagePump
	{
	public:
		virtual void SendMessage(FChunkSourceEvent Message) override
		{
		}

		virtual void SendMessage(FInstallationFileAction Message) override
		{
		}

		virtual void SendMessage(FGenericMessage Message) override
		{
		}

		virtual void PumpMessages(const TArray<FMessageHandler*>& Handlers) override
		{
		}
		virtual void PumpMessages() override
		{
		}
		virtual void SendRequest(FDeltaUriRequest Request, TFunction<void(FExpiratedUrisResponse)> OnResponse) override
		{
		}

		virtual bool SendRequest(FChunkUriRequest Request, TFunction<void(FChunkUriResponse)> OnResponse) override
		{
			return false;
		}

		virtual void RegisterMessageHandler(FMessageHandler* MessageHandler) override
		{
		}

		virtual void UnregisterMessageHandler(FMessageHandler* MessageHandler) override
		{
		}
	};
}

#endif //WITH_DEV_AUTOMATION_TESTS
