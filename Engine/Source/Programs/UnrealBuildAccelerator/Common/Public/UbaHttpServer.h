// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaLogger.h"
#include "UbaNetworkBackend.h"

namespace uba
{
	class HttpServer
	{
	public:
		HttpServer(LogWriter& logWriter, NetworkBackend& backend, const tchar* name = TC("UbaHttpServer"));

		struct Response
		{
			u32 statusCode = 200;
			char contentType[64] = "text/plain";
			Vector<char> body;

			void SetContentType(const char* type);
			void AppendBody(const char* data, u64 size);
			void SetBody(const char* text);
		};

		using RequestHandler = Function<void(const char* path, const char* query, Response& outResponse)>;
		void SetRequestHandler(const RequestHandler& handler);

		bool StartListen(u16 port);

	private:
		static bool ReceiveHeader(void* context, const Guid& connectionUid, u8* headerData, void*& outBodyContext, u8*& outBodyData, u32& outBodySize);
		static bool ReceiveBody(void* context, bool recvError, u8* headerData, void* bodyContext, u8* bodyData, u32 bodySize);

		struct Connection;
		MutableLogger m_logger;
		NetworkBackend& m_backend;
		RequestHandler m_handler;
	};
}
