// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "OnlineSubsystemTypes.h"
#include "IPAddress.h"
#include "OnlineSubsystemWasmPackage.h"

class FOnlineSubsystemWasm;

TEMP_UNIQUENETIDSTRING_SUBCLASS(FUniqueNetIdWasm, WASM_SUBSYSTEM);

/**
 * Browser session connection and signaling metadata for Wasm lobbies, WebRTC P2P rooms, and relay servers.
 */
class FOnlineSessionInfoWasm : public FOnlineSessionInfo
{
	FOnlineSessionInfoWasm(const FOnlineSessionInfoWasm&) = delete;
	FOnlineSessionInfoWasm& operator=(const FOnlineSessionInfoWasm&) = delete;

PACKAGE_SCOPE:
	FOnlineSessionInfoWasm()
		: SessionId(FUniqueNetIdWasm::EmptyId())
	{
	}

	explicit FOnlineSessionInfoWasm(const FString& InSessionIdStr, const FString& InConnectAddress = FString(), const FString& InSignalingUrl = FString())
		: SessionId(FUniqueNetIdWasm::Create(InSessionIdStr))
		, ConnectAddress(InConnectAddress)
		, SignalingUrl(InSignalingUrl)
		, RoomId(InSessionIdStr)
	{
		RefreshSerializedBytes();
	}

	void InitNewLocalSession(const FString& PreferredConnectPrefix = TEXT("webrtc://"))
	{
		const FString GeneratedId = FGuid::NewGuid().ToString(EGuidFormats::DigitsLower);
		SessionId = FUniqueNetIdWasm::Create(GeneratedId);
		RoomId = GeneratedId;
		if (ConnectAddress.IsEmpty())
		{
			ConnectAddress = PreferredConnectPrefix + GeneratedId;
		}
		RefreshSerializedBytes();
	}

	void SetSessionId(const FString& InSessionIdStr)
	{
		SessionId = FUniqueNetIdWasm::Create(InSessionIdStr);
		if (RoomId.IsEmpty())
		{
			RoomId = InSessionIdStr;
		}
		RefreshSerializedBytes();
	}

	void RefreshSerializedBytes()
	{
		FTCHARToUTF8 Utf8(*SessionId->ToString());
		SerializedBytes.Reset(Utf8.Length());
		if (Utf8.Length() > 0)
		{
			SerializedBytes.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		}
	}

	FUniqueNetIdWasmRef SessionId;
	FString ConnectAddress;
	FString SignalingUrl;
	FString RoomId;
	TSharedPtr<class FInternetAddr> HostAddr;
	TArray<uint8> SerializedBytes;

public:
	virtual ~FOnlineSessionInfoWasm() = default;

	bool operator==(const FOnlineSessionInfoWasm& Other) const
	{
		return *SessionId == *Other.SessionId;
	}

	virtual const uint8* GetBytes() const override
	{
		return SerializedBytes.Num() > 0 ? SerializedBytes.GetData() : nullptr;
	}

	virtual int32 GetSize() const override
	{
		return SerializedBytes.Num();
	}

	virtual bool IsValid() const override
	{
		return SessionId->IsValid() && (!ConnectAddress.IsEmpty() || (HostAddr.IsValid() && HostAddr->IsValid()));
	}

	virtual FString ToString() const override
	{
		return SessionId->ToString();
	}

	virtual FString ToDebugString() const override
	{
		return FString::Printf(TEXT("SessionId: %s Connect: %s"),
			*SessionId->ToDebugString(),
			ConnectAddress.IsEmpty() ? TEXT("NONE") : *ConnectAddress);
	}

	virtual const FUniqueNetId& GetSessionId() const override
	{
		return *SessionId;
	}
};

/**
 * Self-contained FIPS 180-4 / RFC 6234 SHA-256 & safe OPFS path helpers for cloud/title file integrity tracking.
 */
namespace WasmOnlineStorageUtils
{
	inline FString ComputeSha256Hex(const uint8* Data, int64 Size)
	{
		static constexpr uint32 K[64] = {
			0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
			0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
			0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
			0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
			0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
			0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
			0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
			0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
		};

		auto Ror = [](uint32 V, uint32 N) -> uint32 { return (V >> N) | (V << (32u - N)); };

		uint32 H[8] = {
			0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
			0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
		};

		auto ProcessBlock = [&](const uint8 Block[64])
		{
			uint32 W[64];
			for (int32 i = 0; i < 16; ++i)
			{
				W[i] = (uint32(Block[i * 4]) << 24)
					| (uint32(Block[i * 4 + 1]) << 16)
					| (uint32(Block[i * 4 + 2]) << 8)
					| uint32(Block[i * 4 + 3]);
			}
			for (int32 i = 16; i < 64; ++i)
			{
				const uint32 S0 = Ror(W[i - 15], 7) ^ Ror(W[i - 15], 18) ^ (W[i - 15] >> 3);
				const uint32 S1 = Ror(W[i - 2], 17) ^ Ror(W[i - 2], 19) ^ (W[i - 2] >> 10);
				W[i] = W[i - 16] + S0 + W[i - 7] + S1;
			}

			uint32 a = H[0], b = H[1], c = H[2], d = H[3], e = H[4], f = H[5], g = H[6], h = H[7];
			for (int32 i = 0; i < 64; ++i)
			{
				const uint32 S1 = Ror(e, 6) ^ Ror(e, 11) ^ Ror(e, 25);
				const uint32 Ch = (e & f) ^ ((~e) & g);
				const uint32 Temp1 = h + S1 + Ch + K[i] + W[i];
				const uint32 S0 = Ror(a, 2) ^ Ror(a, 13) ^ Ror(a, 22);
				const uint32 Maj = (a & b) ^ (a & c) ^ (b & c);
				const uint32 Temp2 = S0 + Maj;

				h = g; g = f; f = e; e = d + Temp1;
				d = c; c = b; b = a; a = Temp1 + Temp2;
			}

			H[0] += a; H[1] += b; H[2] += c; H[3] += d;
			H[4] += e; H[5] += f; H[6] += g; H[7] += h;
		};

		const uint64 SafeSize = (Data != nullptr && Size > 0) ? uint64(Size) : 0ull;
		uint64 Offset = 0;
		while (Offset + 64 <= SafeSize)
		{
			ProcessBlock(Data + Offset);
			Offset += 64;
		}

		uint8 Tail[128];
		FMemory::Memzero(Tail, sizeof(Tail));
		const uint64 Remaining = SafeSize - Offset;
		if (Remaining > 0 && Data != nullptr)
		{
			FMemory::Memcpy(Tail, Data + Offset, SIZE_T(Remaining));
		}
		Tail[Remaining] = 0x80u;

		const uint64 TotalBlocks = (Remaining < 56) ? 1ull : 2ull;
		const uint64 BitLength = SafeSize * 8ull;
		const SIZE_T LenPos = SIZE_T(TotalBlocks * 64ull - 8ull);
		for (int32 i = 0; i < 8; ++i)
		{
			Tail[LenPos + i] = uint8((BitLength >> ((7 - i) * 8)) & 0xFFu);
		}
		ProcessBlock(Tail);
		if (TotalBlocks == 2ull)
		{
			ProcessBlock(Tail + 64);
		}

		FString OutHex;
		OutHex.Reserve(64);
		for (int32 i = 0; i < 8; ++i)
		{
			OutHex += FString::Printf(TEXT("%08x"), H[i]);
		}
		return OutHex;
	}

	inline bool SanitizeStorageFileName(const FString& RawName, FString& OutSanitized)
	{
		FString Trimmed = RawName.TrimStartAndEnd();
		Trimmed.ReplaceInline(TEXT("\\"), TEXT("/"));
		while (Trimmed.RemoveFromStart(TEXT("/"))) {}
		if (Trimmed.IsEmpty() || Trimmed.Contains(TEXT("..")) || Trimmed.Contains(TEXT(":")))
		{
			return false;
		}

		OutSanitized.Reset(Trimmed.Len());
		for (TCHAR Ch : Trimmed)
		{
			if (FChar::IsAlnum(Ch) || Ch == TEXT('_') || Ch == TEXT('-') || Ch == TEXT('.') || Ch == TEXT('/'))
			{
				OutSanitized.AppendChar(Ch);
			}
			else
			{
				OutSanitized.AppendChar(TEXT('_'));
			}
		}

		return !OutSanitized.IsEmpty() && !OutSanitized.EndsWith(TEXT(".meta.json"));
	}

	inline FString SanitizeBucketComponent(const FString& RawId)
	{
		FString Out;
		Out.Reserve(RawId.Len());
		for (TCHAR Ch : RawId)
		{
			if (FChar::IsAlnum(Ch) || Ch == TEXT('_') || Ch == TEXT('-') || Ch == TEXT('.'))
			{
				Out.AppendChar(Ch);
			}
			else
			{
				Out.AppendChar(TEXT('_'));
			}
		}
		return Out.IsEmpty() ? TEXT("anonymous") : Out;
	}
}
