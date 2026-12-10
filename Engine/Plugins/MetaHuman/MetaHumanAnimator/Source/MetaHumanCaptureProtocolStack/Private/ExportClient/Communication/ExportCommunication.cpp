// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExportClient/Communication/ExportCommunication.h"
#include "ExportClient/Definitions.h"
#include "Templates/UnrealTemplate.h"

FExportCommunication::FExportCommunication()
{
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
TProtocolResult<void> FExportCommunication::Init()
{
	return Client.Init();
}

TProtocolResult<void> FExportCommunication::Start(const FString& InServerIp, const uint16 InServerPort)
{
	return Client.Start(InServerIp + TEXT(":") + FString::FromInt(InServerPort));
}

TProtocolResult<void> FExportCommunication::Stop()
{
	return Client.Stop();
}

bool FExportCommunication::IsRunning() const
{
	return Client.IsRunning();
}

TProtocolResult<void> FExportCommunication::SendRequest(FExportHeader InHeader, FExportRequest InRequest)
{
	FExportRequestPacket Packet = { MoveTemp(InHeader) , MoveTemp(InRequest) };
	FTcpClientWriter Writer(Client);

	TProtocolResult<void> SerializeResult = FExportRequestPacket::Serialize(Packet, Writer);
	if (SerializeResult.IsError())
	{
		return SerializeResult.ClaimError();
	}

	return ResultOk;
}

TProtocolResult<FExportResponseHeader> FExportCommunication::ReceiveResponseHeader()
{
	FTcpClientReader Reader(Client);

	return FExportResponseHeader::Deserialize(Reader);
}

TProtocolResult<TArray<uint8>> FExportCommunication::ReceiveResponseData(const uint64 InSize)
{
	return Client.ReceiveMessage(InSize, InactivityTimeoutMs);
}

TProtocolResult<TStaticArray<uint8, 16>> FExportCommunication::ReceiveFileHash()
{
	FTcpClientReader Reader(Client);

	return FExportResponse::DeserializeHash(Reader);
}

TProtocolResult<void> FExportRequestPacket::Serialize(const FExportRequestPacket& InRequestPacket, ITcpSocketWriter& InWriter)
{
	CPS_CHECK_VOID_RESULT(FExportHeader::Serialize(InRequestPacket.Header, InWriter));
	CPS_CHECK_VOID_RESULT(FExportRequest::Serialize(InRequestPacket.Request, InWriter));

	return ResultOk;
}

TProtocolResult<FExportResponseHeader> FExportResponseHeader::Deserialize(ITcpSocketReader& InReader)
{
	TProtocolResult<FExportHeader> HeaderResult = FExportHeader::Deserialize(InReader);
	if (HeaderResult.IsError())
	{
		return HeaderResult.ClaimError();
	}

	TProtocolResult<FExportResponse> ResponseResult = FExportResponse::Deserialize(InReader);
	if (ResponseResult.IsError())
	{
		return ResponseResult.ClaimError();
	}

	FExportResponseHeader ResponseHeader = { HeaderResult.ClaimResult(), ResponseResult.ClaimResult() };
	return ResponseHeader;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS
