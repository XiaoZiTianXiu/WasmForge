// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/StringConv.h"
#include "IPAddress.h"

/**
 * WebRTC logical endpoint address mapping a signaling PeerId/RoomId <-> deterministic virtual IPv4 10.x.y.z + port.
 * Supports parsing "webrtc://<RoomOrPeerId>[:Port]", "webrtc:<RoomOrPeerId>[:Port]", "10.x.y.z[:Port]", and raw room/peer IDs.
 */
class FInternetAddrWebRTC final : public FInternetAddr
{
public:
	static FName GetWebRTCProtocolName()
	{
		static const FName ProtocolName(TEXT("WEBRTC"));
		return ProtocolName;
	}

	static bool IsValidPeerId(const FString& InPeerId)
	{
		if (InPeerId.IsEmpty() || InPeerId.Len() > 128)
		{
			return false;
		}
		for (TCHAR Ch : InPeerId)
		{
			const bool bAllowed =
				(Ch >= TEXT('A') && Ch <= TEXT('Z')) ||
				(Ch >= TEXT('a') && Ch <= TEXT('z')) ||
				(Ch >= TEXT('0') && Ch <= TEXT('9')) ||
				Ch == TEXT('-') || Ch == TEXT('_') || Ch == TEXT('.');
			if (!bAllowed)
			{
				return false;
			}
		}
		return true;
	}

	/** Deterministic FNV-1a 32-bit hash mapping PeerId into RFC 1918 10.x.y.z (avoiding 10.0.0.0 and 10.255.255.255). */
	static uint32 HashPeerIdToVirtualIp(const FString& InPeerId)
	{
		uint32 Hash = 2166136261u;
		const FTCHARToUTF8 Utf8(*InPeerId, InPeerId.Len());
		for (int32 Index = 0; Index < Utf8.Length(); ++Index)
		{
			Hash ^= static_cast<uint8>(Utf8.Get()[Index]);
			Hash *= 16777619u;
		}
		uint32 Low24 = Hash & 0x00FFFFFFu;
		if (Low24 == 0u || Low24 == 0x00FFFFFFu)
		{
			Low24 = 1u;
		}
		return 0x0A000000u | Low24;
	}

	static bool TryParseVirtualIpString(const FString& InStr, uint32& OutIp)
	{
		uint32 Octets[4] = { 0, 0, 0, 0 };
		int32 Part = 0;
		bool bHasDigit = false;
		for (TCHAR Ch : InStr)
		{
			if (Ch == TEXT('.'))
			{
				if (!bHasDigit || Part >= 3)
				{
					return false;
				}
				++Part;
				bHasDigit = false;
			}
			else if (Ch >= TEXT('0') && Ch <= TEXT('9'))
			{
				bHasDigit = true;
				Octets[Part] = Octets[Part] * 10u + static_cast<uint32>(Ch - TEXT('0'));
				if (Octets[Part] > 255u)
				{
					return false;
				}
			}
			else
			{
				return false;
			}
		}
		if (!bHasDigit || Part != 3 || Octets[0] != 10u)
		{
			return false;
		}
		OutIp = (Octets[0] << 24) | (Octets[1] << 16) | (Octets[2] << 8) | Octets[3];
		return (OutIp & 0x00FFFFFFu) != 0u;
	}

	FInternetAddrWebRTC() = default;

	explicit FInternetAddrWebRTC(const FString& InPeerId, int32 InPort = 0)
	{
		SetPeerId(InPeerId);
		SetPort(InPort);
	}

	FInternetAddrWebRTC(const FString& InPeerId, uint32 InVirtualIp, int32 InPort)
		: PeerId(InPeerId)
		, VirtualIp(InVirtualIp != 0u ? InVirtualIp : (!InPeerId.IsEmpty() ? HashPeerIdToVirtualIp(InPeerId) : 0u))
		, Port(FMath::Clamp(InPort, 0, 65535))
	{
	}

	virtual ~FInternetAddrWebRTC() override = default;

	void SetPeerId(const FString& InPeerId)
	{
		PeerId = InPeerId;
		VirtualIp = PeerId.IsEmpty() ? 0u : HashPeerIdToVirtualIp(PeerId);
	}

	const FString& GetPeerId() const
	{
		return PeerId;
	}

	uint32 GetVirtualIp() const
	{
		return VirtualIp;
	}

	//~ Begin FInternetAddr Interface
	virtual bool CompareEndpoints(const FInternetAddr& InAddr) const override
	{
		return *this == InAddr;
	}

	virtual void SetIp(uint32 InAddr) override
	{
		VirtualIp = InAddr;
		PeerId.Reset();
	}

	virtual void SetIp(const TCHAR* InAddr, bool& bIsValid) override
	{
		bIsValid = false;
		PeerId.Reset();
		VirtualIp = 0u;

		if (!InAddr || !*InAddr)
		{
			return;
		}

		FString Text(InAddr);
		Text.TrimStartAndEndInline();

		if (Text.StartsWith(TEXT("webrtc://"), ESearchCase::IgnoreCase))
		{
			Text.RightChopInline(9);
		}
		else if (Text.StartsWith(TEXT("webrtc:"), ESearchCase::IgnoreCase))
		{
			Text.RightChopInline(7);
		}

		// Strip any trailing path slash.
		int32 SlashIndex = INDEX_NONE;
		if (Text.FindChar(TEXT('/'), SlashIndex))
		{
			Text.LeftInline(SlashIndex);
		}

		// Optional :Port suffix.
		int32 ColonIndex = INDEX_NONE;
		if (Text.FindLastChar(TEXT(':'), ColonIndex))
		{
			const FString PortStr = Text.Mid(ColonIndex + 1);
			if (!PortStr.IsEmpty())
			{
				int32 ParsedPort = 0;
				bool bDigitsOnly = true;
				for (TCHAR Ch : PortStr)
				{
					if (Ch < TEXT('0') || Ch > TEXT('9'))
					{
						bDigitsOnly = false;
						break;
					}
					ParsedPort = ParsedPort * 10 + (Ch - TEXT('0'));
					if (ParsedPort > 65535)
					{
						bDigitsOnly = false;
						break;
					}
				}
				if (bDigitsOnly)
				{
					Port = ParsedPort;
					Text.LeftInline(ColonIndex);
				}
			}
		}

		uint32 ParsedVirtualIp = 0u;
		if (TryParseVirtualIpString(Text, ParsedVirtualIp))
		{
			VirtualIp = ParsedVirtualIp;
			bIsValid = true;
			return;
		}

		if (IsValidPeerId(Text))
		{
			PeerId = Text;
			VirtualIp = HashPeerIdToVirtualIp(PeerId);
			bIsValid = true;
		}
	}

	virtual void GetIp(uint32& OutAddr) const override
	{
		OutAddr = VirtualIp;
	}

	virtual bool IsPortValid(int32 InPort) const override
	{
		return InPort >= 0 && InPort <= 65535;
	}

	virtual void SetPort(int32 InPort) override
	{
		if (IsPortValid(InPort))
		{
			Port = InPort;
		}
	}

	virtual int32 GetPort() const override
	{
		return Port;
	}

	virtual void SetRawIp(const TArray<uint8>& RawAddr) override
	{
		if (RawAddr.Num() == 4)
		{
			VirtualIp =
				(static_cast<uint32>(RawAddr[0]) << 24) |
				(static_cast<uint32>(RawAddr[1]) << 16) |
				(static_cast<uint32>(RawAddr[2]) << 8) |
				static_cast<uint32>(RawAddr[3]);
			PeerId.Reset();
		}
		else if (RawAddr.Num() > 4)
		{
			const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(RawAddr.GetData()), RawAddr.Num());
			const FString AsStr = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
			bool bUnused = false;
			SetIp(*AsStr, bUnused);
		}
		else
		{
			VirtualIp = 0u;
			PeerId.Reset();
		}
	}

	virtual TArray<uint8> GetRawIp() const override
	{
		TArray<uint8> Bytes;
		Bytes.SetNumUninitialized(4);
		Bytes[0] = static_cast<uint8>((VirtualIp >> 24) & 0xFFu);
		Bytes[1] = static_cast<uint8>((VirtualIp >> 16) & 0xFFu);
		Bytes[2] = static_cast<uint8>((VirtualIp >> 8) & 0xFFu);
		Bytes[3] = static_cast<uint8>(VirtualIp & 0xFFu);
		return Bytes;
	}

	virtual void SetAnyAddress() override
	{
		PeerId = TEXT("local");
		VirtualIp = 0x0A000001u;
		Port = 0;
	}

	virtual void SetBroadcastAddress() override
	{
		PeerId.Reset();
		VirtualIp = 0x0AFFFFFFu;
	}

	virtual void SetLoopbackAddress() override
	{
		PeerId = TEXT("local");
		VirtualIp = 0x0A000001u;
	}

	virtual FString ToString(bool bAppendPort) const override
	{
		FString Base;
		if (!PeerId.IsEmpty())
		{
			Base = FString::Printf(TEXT("webrtc://%s"), *PeerId);
		}
		else
		{
			Base = FString::Printf(TEXT("%u.%u.%u.%u"),
				(VirtualIp >> 24) & 0xFFu,
				(VirtualIp >> 16) & 0xFFu,
				(VirtualIp >> 8) & 0xFFu,
				VirtualIp & 0xFFu);
		}
		if (bAppendPort && Port > 0)
		{
			return FString::Printf(TEXT("%s:%d"), *Base, Port);
		}
		return Base;
	}

	virtual bool operator==(const FInternetAddr& Other) const override
	{
		if (Other.GetProtocolType() != GetProtocolType())
		{
			return false;
		}
		const FInternetAddrWebRTC& OtherWebRTC = static_cast<const FInternetAddrWebRTC&>(Other);
		if (VirtualIp != OtherWebRTC.VirtualIp || Port != OtherWebRTC.Port)
		{
			return false;
		}
		if (!PeerId.IsEmpty() && !OtherWebRTC.PeerId.IsEmpty())
		{
			return PeerId == OtherWebRTC.PeerId;
		}
		return true;
	}

	virtual uint32 GetTypeHash() const override
	{
		return HashCombineFast(::GetTypeHash(VirtualIp), ::GetTypeHash(Port));
	}

	virtual bool IsValid() const override
	{
		return VirtualIp != 0u;
	}

	virtual TSharedRef<FInternetAddr> Clone() const override
	{
		return MakeShared<FInternetAddrWebRTC>(*this);
	}

	virtual FName GetProtocolType() const override
	{
		return GetWebRTCProtocolName();
	}
	//~ End FInternetAddr Interface

private:
	FString PeerId;
	uint32 VirtualIp = 0u;
	int32 Port = 0;
};
