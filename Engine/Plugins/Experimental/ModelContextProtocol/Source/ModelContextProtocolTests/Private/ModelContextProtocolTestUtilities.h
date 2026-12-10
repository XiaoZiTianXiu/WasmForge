// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IModelContextProtocolModule.h"
#include "ModelContextProtocol.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolSettings.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HttpFwd.h"
#include "Interfaces/IHttpResponse.h"
#include "IPAddress.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "SocketSubsystem.h"
#include "Sockets.h"

namespace UE::ModelContextProtocol::Tests
{
	/**
	 * RAII helper that guarantees an MCP server is running for the duration of a test spec.
	 *
	 * If a server is already running (interactive editor with auto-start, or another spec left
	 * one up), the guard reuses it - no-op start, no-op stop. Live editor MCP sessions are
	 * preserved across test runs. If nothing is running (CI cold start), the guard calls
	 * Module->StartServer with the configured port and URL path
	 * (UE::ModelContextProtocol::GetServerPortNumber / GetServerUrlPath) and tears it down on
	 * destruction.
	 *
	 * The live server URL is captured at construction and exposed via GetUrl(), so consumers
	 * don't need a separate probe-and-cache step. Url is captured once - if a test toggles the
	 * server lifecycle mid-spec, the cached Url will go stale.
	 */
	class FModelContextProtocolServerGuard
	{
	public:
		FModelContextProtocolServerGuard()
		{
			IModelContextProtocolModule* Module = IModelContextProtocolModule::Get();
			if (!Module)
			{
				UE_LOGF(LogModelContextProtocol, Warning, "FModelContextProtocolServerGuard: IModelContextProtocolModule is not loaded; no URL captured.");
				return;
			}

			FModelContextProtocolServer* Server = Module->GetServer();
			if (Server && Server->IsRunning())
			{
				Url = Server->GetUrl();
				UE_LOGF(LogModelContextProtocol, Verbose, "FModelContextProtocolServerGuard: reusing live MCP server at %ls.", *Url);
				return;
			}

			Module->StartServer(UE::ModelContextProtocol::GetServerPortNumber(), UE::ModelContextProtocol::GetServerUrlPath());

			Server = Module->GetServer();
			if (Server && Server->IsRunning())
			{
				bStartedServer = true;
				Url = Server->GetUrl();
				UE_LOGF(LogModelContextProtocol, Display, "FModelContextProtocolServerGuard: cold-started MCP server at %ls.", *Url);
			}
			else
			{
				UE_LOGF(LogModelContextProtocol, Error, "FModelContextProtocolServerGuard: Module->StartServer returned but the server is not running; no URL captured.");
			}
		}

		~FModelContextProtocolServerGuard()
		{
			if (bStartedServer)
			{
				if (IModelContextProtocolModule* Module = IModelContextProtocolModule::Get())
				{
					Module->StopServer();
				}
			}
		}

		const FString& GetUrl() const { return Url; }

		FModelContextProtocolServerGuard(const FModelContextProtocolServerGuard&) = delete;
		FModelContextProtocolServerGuard& operator=(const FModelContextProtocolServerGuard&) = delete;

	private:
		bool bStartedServer = false;
		FString Url;
	};

	inline FString JsonObjectToString(const TSharedRef<FJsonObject>& JsonObject)
	{
		FString OutputString;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutputString);
		FJsonSerializer::Serialize(JsonObject, Writer);
		return OutputString;
	}

	inline TSharedRef<FJsonObject> MakeJsonRpcRequest(const FString& Method, const TSharedPtr<FJsonValue>& RequestId = MakeShared<FJsonValueNumber>(1), const TSharedPtr<FJsonObject>& Params = nullptr)
	{
		TSharedRef<FJsonObject> Request = MakeShared<FJsonObject>();
		Request->SetStringField(TEXT("jsonrpc"), UE::ModelContextProtocol::JsonRpcVersion);
		Request->SetStringField(TEXT("method"), Method);
		if (RequestId.IsValid())
		{
			Request->SetField(TEXT("id"), RequestId);
		}
		if (Params.IsValid())
		{
			Request->SetObjectField(TEXT("params"), Params);
		}
		return Request;
	}

	inline TSharedRef<FJsonObject> MakeJsonRpcNotification(const FString& Method, const TSharedPtr<FJsonObject>& Params = nullptr)
	{
		TSharedRef<FJsonObject> Request = MakeShared<FJsonObject>();
		Request->SetStringField(TEXT("jsonrpc"), UE::ModelContextProtocol::JsonRpcVersion);
		Request->SetStringField(TEXT("method"), Method);
		if (Params.IsValid())
		{
			Request->SetObjectField(TEXT("params"), Params);
		}
		return Request;
	}

	/**
	 * Parse a JSON-RPC response body into a JSON object, accepting both shapes the server emits for
	 * tools/call: an SSE-framed "data: {json}\n\n" body (a streamed call) and a single
	 * application/json body (a call that isn't streamed). When no "data: " line is present the whole
	 * body is parsed as JSON, so the same helper works regardless of which path the call took.
	 */
	inline TSharedPtr<FJsonObject> ParseJsonRpcResponse(FHttpResponsePtr Response)
	{
		if (!Response.IsValid())
		{
			return nullptr;
		}
		FString Content = Response->GetContentAsString();
		// SSE format: "data: {json}\n\n" — extract only the first data line's payload
		// Ordinary JSON can contain the SSE prefix inside a tool description.
		const bool bEventStream = Response->GetContentType().StartsWith(UE::ModelContextProtocol::ContentTypeEventStream, ESearchCase::IgnoreCase);
		int32 DataIndex = bEventStream ? Content.Find(TEXT("data: ")) : INDEX_NONE;
		if (DataIndex == INDEX_NONE)
		{
			// Not SSE-framed: a single application/json response (a tools/call that isn't streamed, or any of
			// initialize/ping/tools/list). Parse the entire body as JSON.
			FString WholeBody = Content;
			WholeBody.TrimEndInline();
			TSharedPtr<FJsonObject> JsonObject;
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(WholeBody);
			if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid())
			{
				UE_LOGF(LogModelContextProtocol, Warning, "ParseJsonRpcResponse: Failed to parse JSON from response body: %ls", *WholeBody);
				return nullptr;
			}
			return JsonObject;
		}
		FString JsonStr = Content.Mid(DataIndex + 6);
		// Truncate at the first newline to isolate the single data line
		int32 NewlineIndex;
		if (JsonStr.FindChar(TEXT('\n'), NewlineIndex))
		{
			JsonStr.LeftInline(NewlineIndex);
		}
		JsonStr.TrimEndInline();
		TSharedPtr<FJsonObject> JsonObject;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
		if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid())
		{
			UE_LOGF(LogModelContextProtocol, Warning, "ParseJsonRpcResponse: Failed to parse JSON from SSE data line: %ls", *JsonStr);
			return nullptr;
		}
		return JsonObject;
	}

	/**
	 * Returns a loopback TCP port that was free during the call, or 0 when no port could be bound.
	 *
	 * The call releases the port before it returns, so another process can bind the port before the caller does.
	 */
	inline uint32 FindAvailablePort()
	{
		ISocketSubsystem* const SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		if (!SocketSubsystem)
		{
			return 0;
		}
		FSocket* const Socket = SocketSubsystem->CreateSocket(NAME_Stream, TEXT("ModelContextProtocolTestPort"), false);
		if (!Socket)
		{
			return 0;
		}
		ON_SCOPE_EXIT { SocketSubsystem->DestroySocket(Socket); };
		const TSharedRef<FInternetAddr> Address = SocketSubsystem->CreateInternetAddr();
		Address->SetIp(0x7F000001);
		Address->SetPort(0);
		if (!Socket->Bind(*Address))
		{
			return 0;
		}
		Socket->GetAddress(*Address);
		return static_cast<uint32>(Address->GetPort());
	}

	/**
	 * Tries PreferredPort when it is nonzero, then ports from FindAvailablePort(), and stops at the first port that Server starts on.
	 *
	 * @param Server The server to start.
	 * @param UrlPath The URL path that Server serves.
	 * @param PreferredPort The port to try first, or 0 to try only ports from FindAvailablePort().
	 * @return The port that Server started on, or 0 when ten attempts did not start Server.
	 */
	inline uint32 StartOnAvailablePort(FModelContextProtocolServer& Server, const FString& UrlPath, uint32 PreferredPort = 0)
	{
		for (int32 Attempt = 0; Attempt < 10; ++Attempt)
		{
			const uint32 Port = PreferredPort != 0 ? PreferredPort : FindAvailablePort();
			PreferredPort = 0;
			if (Port == 0)
			{
				continue;
			}
			Server.Start(Port, UrlPath);
			if (Server.IsRunning() && Server.GetPort() == Port)
			{
				return Port;
			}
		}
		return 0;
	}
}
