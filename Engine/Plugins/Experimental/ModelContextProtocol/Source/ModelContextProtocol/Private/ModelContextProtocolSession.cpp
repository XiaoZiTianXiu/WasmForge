// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolSession.h"
#include "ModelContextProtocolUtils.h"
#include "Containers/UnrealString.h"
#include "Dom/JsonValue.h"
#include "Hash/CityHash.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ModelContextProtocolSession)

namespace UE::ModelContextProtocol::Private
{
	bool TryGetRequestIdKey(const TSharedPtr<FJsonValue>& RequestId, FString& OutKey)
	{
		if (!RequestId.IsValid())
		{
			return false;
		}
		if (RequestId->Type == EJson::String)
		{
			OutKey = RequestId->AsString();
			return true;
		}
		if (RequestId->Type != EJson::Number)
		{
			return false;
		}
		if (RequestId->PreferStringRepresentation())
		{
			return TryGetIntegerKey(RequestId->AsString(), OutKey);
		}
		const double Number = RequestId->AsNumber();
		if (!FMath::IsFinite(Number) || FMath::FloorToDouble(Number) != Number)
		{
			return false;
		}
		return TryGetIntegerKey(FString::Printf(TEXT("%.0f"), Number), OutKey);
	}

	bool AreRequestIdStringsEqual(const FString& Left, const FString& Right)
	{
		return Left.Len() == Right.Len() && (Left.IsEmpty() || FMemory::Memcmp(*Left, *Right, SIZE_T(Left.Len()) * sizeof(TCHAR)) == 0);
	}

	uint32 HashRequestIdString(const FString& Value)
	{
		return CityHash32(reinterpret_cast<const char*>(*Value), SIZE_T(Value.Len()) * sizeof(TCHAR));
	}
}

FModelContextProtocolToolRequestId::FModelContextProtocolToolRequestId(const TSharedPtr<FJsonValue>& InRequestId, const FString& InSessionId, uint64 InInvocationSerial)
	: SessionId(InSessionId)
	, InvocationSerial(InInvocationSerial)
	, RequestId(InRequestId)
{
	InitializeRequestId();
}

FModelContextProtocolToolRequestId::FModelContextProtocolToolRequestId(const TSharedPtr<FJsonValue>& InRequestId, const FGuid& InInvocationId)
	: InvocationId(InInvocationId)
	, RequestId(InRequestId)
{
	InitializeRequestId();
}

void FModelContextProtocolToolRequestId::InitializeRequestId()
{
	using namespace UE::ModelContextProtocol::Private;
	RequestIdType = RequestId.IsValid() ? static_cast<uint8>(RequestId->Type) : 0;
	bRequestIdValid = TryGetRequestIdKey(RequestId, RequestIdKey);
	RequestIdHash = bRequestIdValid ? HashCombineFast(static_cast<uint32>(RequestIdType), HashRequestIdString(RequestIdKey)) : 0;
}

bool FModelContextProtocolToolRequestId::IsValid() const
{
	return bRequestIdValid;
}

bool FModelContextProtocolToolRequestId::operator==(const FModelContextProtocolToolRequestId& RHS) const
{
	using namespace UE::ModelContextProtocol::Private;
	if (InvocationSerial != RHS.InvocationSerial || InvocationId != RHS.InvocationId || !AreRequestIdStringsEqual(SessionId, RHS.SessionId))
	{
		return false;
	}
	if (RequestId == RHS.RequestId)
	{
		return true;
	}
	return bRequestIdValid && RHS.bRequestIdValid && RequestIdType == RHS.RequestIdType && AreRequestIdStringsEqual(RequestIdKey, RHS.RequestIdKey);
}

uint32 GetTypeHash(const FModelContextProtocolToolRequestId& InRequestId)
{
	using namespace UE::ModelContextProtocol::Private;
	if (!InRequestId.bRequestIdValid)
	{
		return 0;
	}
	return HashCombineFast(HashCombineFast(InRequestId.RequestIdHash, HashRequestIdString(InRequestId.SessionId)), HashCombineFast(GetTypeHash(InRequestId.InvocationSerial), GetTypeHash(InRequestId.InvocationId)));
}
