// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaHttpServer.h"
#include "UbaStringBuffer.h"

namespace uba
{
	struct HttpServer::Connection
	{
		HttpServer& server;
		void* connection;
	};

	void HttpServer::Response::SetContentType(const char* type)
	{
		snprintf(contentType, sizeof(contentType), "%s", type); // portable truncation-safe copy (strncpy_s is msvc-only)
	}

	void HttpServer::Response::AppendBody(const char* data, u64 size)
	{
		body.reserve(body.size() + size);
		for (u64 i = 0; i != size; ++i)
			body.push_back(data[i]);
	}

	void HttpServer::Response::SetBody(const char* text)
	{
		body.clear();
		AppendBody(text, strlen(text));
	}

	HttpServer::HttpServer(LogWriter& logWriter, NetworkBackend& backend, const tchar* name)
	:	m_logger(logWriter, name)
	,	m_backend(backend)
	{
	}

	bool HttpServer::ReceiveHeader(void* context, const Guid& connectionUid, u8* headerData, void*& outBodyContext, u8*& outBodyData, u32& outBodySize)
	{
		outBodySize = 32*1024;
		outBodyData = new u8[outBodySize + 1]; // one extra byte for null termination in ReceiveBody
		return true;
	}

	bool HttpServer::ReceiveBody(void* context, bool recvError, u8* headerData, void* bodyContext, u8* bodyData, u32 bodySize)
	{
		auto& c = *(Connection*)context;
		auto bodyGuard = MakeGuard([&]() { delete[] bodyData; });

		if (recvError || !bodySize)
			return false;

		bodyData[bodySize] = 0;

		Response response;

		char* request = (char*)bodyData;
		if (strncmp(request, "GET ", 4) != 0)
		{
			response.statusCode = 405;
			response.SetBody("Only GET supported");
		}
		else if (char* pathEnd = strchr(request + 4, ' '))
		{
			*pathEnd = 0;
			char* path = request + 4;
			char* query = strchr(path, '?');
			if (query)
				*query++ = 0;
			else
				query = pathEnd; // empty string
			if (c.server.m_handler)
				c.server.m_handler(path, query, response);
			else
			{
				response.statusCode = 404;
				response.SetBody("No handler registered");
			}
		}
		else
		{
			response.statusCode = 400;
			response.SetBody("Malformed request line");
		}

		const char* statusText = "Error";
		switch (response.statusCode)
		{
		case 200: statusText = "OK"; break;
		case 400: statusText = "Bad Request"; break;
		case 404: statusText = "Not Found"; break;
		case 405: statusText = "Method Not Allowed"; break;
		}

		char header[256];
		int headerLen = snprintf(header, sizeof(header), "HTTP/1.1 %u %s\r\n""Content-Type: %s\r\n""Content-Length: %llu\r\n""Connection: close\r\n""Cache-Control: no-store\r\n""\r\n",
			response.statusCode, statusText, response.contentType, (unsigned long long)response.body.size());

		u64 totalSize = u64(headerLen) + response.body.size();
		char* buffer = new char[totalSize];
		memcpy(buffer, header, headerLen);
		if (!response.body.empty())
			memcpy(buffer + headerLen, response.body.data(), response.body.size());

		NetworkBackend::SendContext sendContext;
		c.server.m_backend.Send(c.server.m_logger, c.connection, buffer, u32(totalSize), sendContext, TC("HttpServer"));
		delete[] buffer;
		return false;
	}

	bool HttpServer::StartListen(u16 port)
	{
		bool linger = true;
		return m_backend.StartListen(m_logger, port, nullptr, [this](void* connection, const sockaddr& remoteSocketAddr)
		{
			m_backend.SetAllowLessThanBodySize(connection, true);
			m_backend.SetAutoDelete(connection); // one request per connection; without this every http request leaks a dead connection + thread stack until backend destruction
			auto c = new Connection{*this, connection};
			m_backend.SetDisconnectCallback(connection, c, [](void* context, const Guid& connectionUid, void* connection) { delete (Connection*)context; });
			m_backend.SetRecvCallbacks(connection, c, 0, ReceiveHeader, ReceiveBody, TC("Receive"));
			return true;
		}, linger);
	}

	void HttpServer::SetRequestHandler(const RequestHandler& handler)
	{
		m_handler = handler;
	}
}
