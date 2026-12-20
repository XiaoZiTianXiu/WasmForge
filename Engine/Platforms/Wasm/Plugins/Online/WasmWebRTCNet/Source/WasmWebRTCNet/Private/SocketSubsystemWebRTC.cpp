// Copyright Epic Games, Inc. All Rights Reserved.

#include "SocketSubsystemWebRTC.h"
#include "WasmWebRTCNetLog.h"
#include "InternetAddrWebRTC.h"
#include "SocketWebRTC.h"

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/ScopeLock.h"

#if PLATFORM_WASM
#include <emscripten/threading.h>
#endif

namespace
{
	thread_local ESocketErrors GWebRTCSocketLastError = SE_NO_ERROR;
}

FSocketSubsystemWebRTC::~FSocketSubsystemWebRTC()
{
	Shutdown();
}

void FSocketSubsystemWebRTC::SetLastError(ESocketErrors Error)
{
	GWebRTCSocketLastError = Error;
}

bool FSocketSubsystemWebRTC::Init(FString& Error)
{
	SetLastError(SE_NO_ERROR);
	return true;
}

void FSocketSubsystemWebRTC::Shutdown()
{
	FScopeLock Lock(&PortsLock);
	BoundPorts.Empty();
}

FSocket* FSocketSubsystemWebRTC::CreateSocket(const FName& SocketType, const FString& SocketDescription, const FName& ProtocolName)
{
	if (SocketType != NAME_DGram)
	{
		SetLastError(SE_EPROTONOSUPPORT);
		return nullptr;
	}
	if (ProtocolName != NAME_None && ProtocolName != FInternetAddrWebRTC::GetWebRTCProtocolName() && ProtocolName != FNetworkProtocolTypes::IPv4)
	{
		SetLastError(SE_EPROTONOSUPPORT);
		return nullptr;
	}
	SetLastError(SE_NO_ERROR);
	return new FSocketWebRTC(*this, SocketDescription);
}

FResolveInfoCached* FSocketSubsystemWebRTC::CreateResolveInfoCached(TSharedPtr<FInternetAddr> Addr) const
{
	return ISocketSubsystem::CreateResolveInfoCached(Addr);
}

void FSocketSubsystemWebRTC::DestroySocket(FSocket* Socket)
{
	delete Socket;
}

FAddressInfoResult FSocketSubsystemWebRTC::GetAddressInfo(
	const TCHAR* HostName,
	const TCHAR* ServiceName,
	EAddressInfoFlags QueryFlags,
	const FName ProtocolTypeName,
	ESocketType SocketType)
{
	FAddressInfoResult Result(HostName ? HostName : TEXT(""), ServiceName ? ServiceName : TEXT(""));

	if (ProtocolTypeName != NAME_None &&
		ProtocolTypeName != FInternetAddrWebRTC::GetWebRTCProtocolName() &&
		ProtocolTypeName != FNetworkProtocolTypes::IPv4)
	{
		Result.ReturnCode = SE_EAFNOSUPPORT;
		return Result;
	}

	if (SocketType != SOCKTYPE_Unknown && SocketType != SOCKTYPE_Datagram)
	{
		Result.ReturnCode = SE_ESOCKTNOSUPPORT;
		return Result;
	}

	TSharedRef<FInternetAddrWebRTC> Addr = MakeShared<FInternetAddrWebRTC>();
	if (!HostName || !*HostName || EnumHasAnyFlags(QueryFlags, EAddressInfoFlags::BindableAddress))
	{
		Addr->SetAnyAddress();
	}
	else
	{
		bool bValid = false;
		Addr->SetIp(HostName, bValid);
		if (!bValid)
		{
			Result.ReturnCode = SE_HOST_NOT_FOUND;
			return Result;
		}
	}

	if (ServiceName && *ServiceName)
	{
		int32 Port = 0;
		for (const TCHAR* Digit = ServiceName; *Digit; ++Digit)
		{
			if (*Digit < TEXT('0') || *Digit > TEXT('9'))
			{
				Result.ReturnCode = SE_EINVAL;
				return Result;
			}
			Port = Port * 10 + (*Digit - TEXT('0'));
			if (Port > 65535)
			{
				Result.ReturnCode = SE_EINVAL;
				return Result;
			}
		}
		Addr->SetPort(Port);
	}

	Result.Results.Emplace(Addr, sizeof(uint32), FInternetAddrWebRTC::GetWebRTCProtocolName(), SOCKTYPE_Datagram);
	Result.ReturnCode = SE_NO_ERROR;
	return Result;
}

TSharedPtr<FInternetAddr> FSocketSubsystemWebRTC::GetAddressFromString(const FString& InAddress)
{
	TSharedRef<FInternetAddrWebRTC> Addr = MakeShared<FInternetAddrWebRTC>();
	bool bIsValid = false;
	Addr->SetIp(*InAddress, bIsValid);
	return bIsValid ? TSharedPtr<FInternetAddr>(Addr) : nullptr;
}

bool FSocketSubsystemWebRTC::RequiresChatDataBeSeparate()
{
	return false;
}

bool FSocketSubsystemWebRTC::RequiresEncryptedPackets()
{
	// WebRTC DataChannels are always DTLS-encrypted by the browser.
	return false;
}

bool FSocketSubsystemWebRTC::GetHostName(FString& HostName)
{
	HostName = TEXT("webrtc-local");
	return true;
}

TSharedRef<FInternetAddr> FSocketSubsystemWebRTC::CreateInternetAddr()
{
	return MakeShared<FInternetAddrWebRTC>();
}

TSharedRef<FInternetAddr> FSocketSubsystemWebRTC::CreateInternetAddr(const FName ProtocolType)
{
	return MakeShared<FInternetAddrWebRTC>();
}

bool FSocketSubsystemWebRTC::HasNetworkDevice()
{
	return true;
}

const TCHAR* FSocketSubsystemWebRTC::GetSocketAPIName() const
{
	return TEXT("WASM_WEBRTC");
}

ESocketErrors FSocketSubsystemWebRTC::GetLastErrorCode()
{
	return GWebRTCSocketLastError;
}

ESocketErrors FSocketSubsystemWebRTC::TranslateErrorCode(int32 Code)
{
	return static_cast<ESocketErrors>(Code);
}

bool FSocketSubsystemWebRTC::GetLocalAdapterAddresses(TArray<TSharedPtr<FInternetAddr>>& OutAddresses)
{
	TSharedRef<FInternetAddrWebRTC> LocalAddr = MakeShared<FInternetAddrWebRTC>();
	LocalAddr->SetAnyAddress();
	OutAddresses.Add(LocalAddr);
	return true;
}

TArray<TSharedRef<FInternetAddr>> FSocketSubsystemWebRTC::GetLocalBindAddresses()
{
	TSharedRef<FInternetAddrWebRTC> LocalAddr = MakeShared<FInternetAddrWebRTC>();
	LocalAddr->SetAnyAddress();
	return { LocalAddr };
}

TSharedRef<FInternetAddr> FSocketSubsystemWebRTC::GetLocalBindAddr(FOutputDevice& Out)
{
	return GetLocalBindAddresses()[0];
}

TSharedRef<FInternetAddr> FSocketSubsystemWebRTC::GetLocalHostAddr(FOutputDevice& Out, bool& bCanBindAll)
{
	bCanBindAll = true;
	return GetLocalBindAddresses()[0];
}

bool FSocketSubsystemWebRTC::ClaimPort(int32 Port)
{
	if (Port <= 0 || Port > 65535)
	{
		return false;
	}
	FScopeLock Lock(&PortsLock);
	if (BoundPorts.Contains(Port))
	{
		return false;
	}
	BoundPorts.Add(Port);
	return true;
}

void FSocketSubsystemWebRTC::ReleasePort(int32 Port)
{
	if (Port <= 0)
	{
		return;
	}
	FScopeLock Lock(&PortsLock);
	BoundPorts.Remove(Port);
}

void FSocketSubsystemWebRTC::QuerySocketStateMany(TArrayView<FSocket*> Sockets, TArray<ESocketStateFlags>& InOutSocketStates, FTimespan WaitTime) const
{
	check(IsSocketWaitSupported());
	check(InOutSocketStates.Num() == Sockets.Num());

	if (Sockets.Num() == 0)
	{
		return;
	}

	TArray<uint8> Requested;
	Requested.SetNumUninitialized(Sockets.Num());
	for (int32 Index = 0; Index < Sockets.Num(); ++Index)
	{
		Requested[Index] = static_cast<uint8>(InOutSocketStates[Index]);
	}

	auto PollAll = [&]() -> bool
	{
		bool bAnyReady = false;
		for (int32 Index = 0; Index < Sockets.Num(); ++Index)
		{
			const uint8 Req = Requested[Index];
			uint8 Out = 0;
			FSocketWebRTC* Socket = static_cast<FSocketWebRTC*>(Sockets[Index]);
			if (!Socket || Socket->HasError())
			{
				Out |= static_cast<uint8>(ESocketStateFlags::Error);
				if (Req & static_cast<uint8>(ESocketStateFlags::Readable))
				{
					Out |= static_cast<uint8>(ESocketStateFlags::Readable);
				}
				if (Req & static_cast<uint8>(ESocketStateFlags::Writable))
				{
					Out |= static_cast<uint8>(ESocketStateFlags::Writable);
				}
			}
			else
			{
				if ((Req & static_cast<uint8>(ESocketStateFlags::Readable)) && Socket->IsReadable())
				{
					Out |= static_cast<uint8>(ESocketStateFlags::Readable);
				}
				if ((Req & static_cast<uint8>(ESocketStateFlags::Writable)) && Socket->IsWritable())
				{
					Out |= static_cast<uint8>(ESocketStateFlags::Writable);
				}
			}
			InOutSocketStates[Index] = static_cast<ESocketStateFlags>(Out);
			if (Out != 0)
			{
				bAnyReady = true;
			}
		}
		return bAnyReady;
	};

#if PLATFORM_WASM
	const bool bIsMainThread = emscripten_is_main_runtime_thread() != 0;
#else
	const bool bIsMainThread = false;
#endif

	if (PollAll() || WaitTime.IsZero() || bIsMainThread)
	{
		return;
	}

	if (Sockets.Num() == 1 && Sockets[0] != nullptr)
	{
		const uint8 Req = Requested[0];
		const bool bRead = (Req & static_cast<uint8>(ESocketStateFlags::Readable)) != 0;
		const bool bWrite = (Req & static_cast<uint8>(ESocketStateFlags::Writable)) != 0;
		if (bRead || bWrite)
		{
			const ESocketWaitConditions::Type Condition = (bRead && bWrite)
				? ESocketWaitConditions::WaitForReadOrWrite
				: (bRead ? ESocketWaitConditions::WaitForRead : ESocketWaitConditions::WaitForWrite);
			Sockets[0]->Wait(Condition, WaitTime);
		}
		PollAll();
		return;
	}

	const bool bInfinite = WaitTime.GetTicks() < 0;
	const double Deadline = bInfinite ? 0.0 : (FPlatformTime::Seconds() + WaitTime.GetTotalSeconds());
	for (;;)
	{
		if (PollAll())
		{
			return;
		}
		if (!bInfinite && FPlatformTime::Seconds() >= Deadline)
		{
			return;
		}
		const float SleepSec = bInfinite ? 0.002f : static_cast<float>(FMath::Min(0.002, FMath::Max(0.0, Deadline - FPlatformTime::Seconds())));
		if (SleepSec > 0.0f)
		{
			FPlatformProcess::SleepNoStats(SleepSec);
		}
	}
}
