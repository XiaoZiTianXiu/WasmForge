// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/StringConv.h"
#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"

#include "AIAssistantAgentProcess.h"
#include "AIAssistantConfig.h"

namespace UE::AIAssistant
{
	// Test-controlled process without worker threads.
	struct FFakeAgentProcess : public IAgentProcess
	{
		// IAgentProcess.
		bool Write(TConstArrayView<uint8> Payload) override
		{
			if (!bRunning)
			{
				return false;
			}
			WrittenBytes.Append(Payload.GetData(), Payload.Num());
			return true;
		}

		TOptional<int32> ReadOutput(int32 MaxBytes, TArray<uint8>& OutBytes) override
		{
			const int32 NumBytes = FMath::Clamp(MaxBytes, 0, Output.Num());
			OutBytes.Append(Output.GetData(), NumBytes);
			Output.RemoveAt(0, NumBytes);
			// Like the real process, report the exit only once all output has been read.
			return Output.IsEmpty() ? ExitCode : TOptional<int32>();
		}

		FString GetStandardErrorTail() const override
		{
			return StandardErrorTail;
		}

		void Close() override
		{
			++NumCloseCalls;
			bRunning = false;
		}

		void PushOutput(TConstArrayView<uint8> Bytes)
		{
			Output.Append(Bytes.GetData(), Bytes.Num());
		}

		void PushOutputText(FStringView Text)
		{
			const auto TextUtf8 = StringCast<UTF8CHAR>(Text.GetData(), Text.Len());
			PushOutput(TConstArrayView<uint8>(
				reinterpret_cast<const uint8*>(TextUtf8.Get()), TextUtf8.Length()));
		}

		void PushExit(int32 ReturnCode)
		{
			bRunning = false;
			ExitCode = ReturnCode;
		}

		// Everything Write() was given, in order.
		TArray<uint8> WrittenBytes;
		int32 NumCloseCalls = 0;
		// What GetStandardErrorTail() returns.
		FString StandardErrorTail;

	private:
		TArray<uint8> Output;
		TOptional<int32> ExitCode;
		bool bRunning = true;
	};

	// The returned factory captures this object, which must outlive the host.
	struct FFakeAgentProcessFactory
	{
		FAgentProcessFactory Get()
		{
			return [this](const FAgentConfig& AgentConfig)
				-> TValueOrError<TSharedRef<IAgentProcess>, FString>
			{
				RequestedCommands.Add(AgentConfig.Command);
				if (LaunchError.IsSet())
				{
					return MakeError(LaunchError.GetValue());
				}
				const TSharedRef<FFakeAgentProcess> Process = MakeShared<FFakeAgentProcess>();
				LaunchedProcesses.Add(Process);
				return MakeValue(StaticCastSharedRef<IAgentProcess>(Process));
			};
		}

		FFakeAgentProcess& LastLaunched() const { return LaunchedProcesses.Last().Get(); }

		// When set, every launch returns this error.
		TOptional<FString> LaunchError;
		// Agents handed out, in order.
		TArray<TSharedRef<FFakeAgentProcess>> LaunchedProcesses;
		// Commands of the agents the host tried to start, in order.
		TArray<FString> RequestedCommands;
	};
}
