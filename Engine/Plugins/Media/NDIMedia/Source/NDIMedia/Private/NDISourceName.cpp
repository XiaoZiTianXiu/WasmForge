// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NDISourceName.h"

#include "Containers/StringConv.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/Guid.h"
#include "Misc/ScopeLock.h"
#include "NDIMediaAPI.h"
#include "NDIMediaLog.h"
#include "NDIMediaModule.h"

namespace UE::NDIMedia::Private
{
	const TCHAR* const LocalMachineName = TEXT("localhost");

	/** Splits a name in the "MACHINE (Stream)" form at its first " (". Returns false for any other name. */
	bool SplitFullSourceName(const FString& InSourceName, FString& OutMachineName, FString& OutStreamName)
	{
		const int32 OpenIndex = InSourceName.Find(TEXT(" ("));
		if (OpenIndex < 1 || !InSourceName.EndsWith(TEXT(")")))
		{
			return false;
		}

		OutMachineName = InSourceName.Left(OpenIndex);
		OutStreamName = InSourceName.Mid(OpenIndex + 2, InSourceName.Len() - OpenIndex - 3);
		return true;
	}

	/** Seconds before a failed query of the machine name is tried again. */
	constexpr double MachineNameRetrySeconds = 5.0;

	/**
	 * Reads the machine part of the name the runtime gives a sender, or returns an empty string if that fails. The sender is in
	 * a group of its own, which receivers and source lists don't look at, and is destroyed right away.
	 */
	FString QueryLocalMachineName(const FNDIMediaRuntimeLibrary& InNdiLib)
	{
		const FString StreamName = FString::Printf(TEXT("UE NDIMedia Machine Name %s"), *FGuid::NewGuid().ToString());
		const FTCHARToUTF8 StreamNameUtf8(*StreamName);

		NDIlib_send_create_t SendSettings;
		SendSettings.p_ndi_name = StreamNameUtf8.Get();
		SendSettings.p_groups = "ue-ndimedia-machine-name";
		SendSettings.clock_video = false;
		SendSettings.clock_audio = false;

		NDIlib_send_instance_t Sender = InNdiLib.Lib->send_create(&SendSettings);
		if (!Sender)
		{
			return FString();
		}

		FString MachineName;
		if (const NDIlib_source_t* Source = InNdiLib.Lib->send_get_source_name(Sender))
		{
			const FString SenderName = UTF8_TO_TCHAR(Source->p_ndi_name);
			const FString StreamSuffix = FString::Printf(TEXT(" (%s)"), *StreamName);
			if (SenderName.EndsWith(StreamSuffix))
			{
				MachineName = SenderName.LeftChop(StreamSuffix.Len());
			}
		}
		InNdiLib.Lib->send_destroy(Sender);

		return MachineName;
	}
}

namespace UE::NDIMedia
{
	FString GetFullSourceName(const FString& InSourceName)
	{
		return GetFullSourceName(InSourceName, GetLocalMachineName());
	}

	FString GetFullSourceName(const FString& InSourceName, const FString& InMachineName)
	{
		if (InSourceName.IsEmpty())
		{
			return InSourceName;
		}

		// "localhost (Camera (B))" keeps the whole stream name, which the split below would cut at its first parenthesis.
		const FString LocalPrefix = FString::Printf(TEXT("%s ("), Private::LocalMachineName);
		if (InSourceName.StartsWith(LocalPrefix) && InSourceName.EndsWith(TEXT(")")) && InSourceName.Len() > LocalPrefix.Len() + 1)
		{
			return FString::Printf(TEXT("%s (%s)"), *InMachineName, *InSourceName.Mid(LocalPrefix.Len(), InSourceName.Len() - LocalPrefix.Len() - 1));
		}

		FString SourceMachineName;
		FString StreamName;
		if (Private::SplitFullSourceName(InSourceName, SourceMachineName, StreamName))
		{
			return InSourceName;
		}

		return FString::Printf(TEXT("%s (%s)"), *InMachineName, *InSourceName);
	}

	FString GetLocalSourceName(const FString& InFullSourceName)
	{
		return GetLocalSourceName(InFullSourceName, GetLocalMachineName());
	}

	FString GetLocalSourceName(const FString& InFullSourceName, const FString& InMachineName)
	{
		FString SourceMachineName;
		FString StreamName;
		if (Private::SplitFullSourceName(InFullSourceName, SourceMachineName, StreamName)
			&& SourceMachineName.Equals(InMachineName, ESearchCase::IgnoreCase))
		{
			return FString::Printf(TEXT("%s (%s)"), Private::LocalMachineName, *StreamName);
		}
		return FString();
	}

	FString GetLocalMachineName()
	{
		static FCriticalSection CriticalSection;
		static FString MachineName;
		static double LastFailureTime = 0.0;

		FScopeLock Lock(&CriticalSection);
		if (MachineName.IsEmpty() && (LastFailureTime == 0.0 || FPlatformTime::Seconds() - LastFailureTime >= Private::MachineNameRetrySeconds))
		{
			const TSharedPtr<FNDIMediaRuntimeLibrary> NdiLib = FNDIMediaModule::GetNDIRuntimeLibrary();
			if (NdiLib && NdiLib->IsLoaded())
			{
				MachineName = Private::QueryLocalMachineName(*NdiLib);
				LastFailureTime = MachineName.IsEmpty() ? FPlatformTime::Seconds() : 0.0;
				UE_CLOGF(MachineName.IsEmpty(), LogNDIMedia, Warning, "The NDI runtime didn't give this machine's name. Local source names use the computer name '%ls' until it does.", FPlatformProcess::ComputerName());
			}
		}
		return MachineName.IsEmpty() ? FString(FPlatformProcess::ComputerName()) : MachineName;
	}
}
