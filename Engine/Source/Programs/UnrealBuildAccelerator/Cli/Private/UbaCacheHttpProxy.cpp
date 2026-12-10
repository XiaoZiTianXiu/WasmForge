// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaCacheHttpProxy.h"
#include "UbaBinaryReaderWriter.h"
#include "UbaEvent.h"
#include "UbaHttpServer.h"
#include "UbaNetwork.h"
#include "UbaNetworkClient.h"
#include "UbaNetworkMessage.h"
#include "UbaSynchronization.h"

namespace uba
{
	bool RunCacheProxy(LogWriter& logWriter, NetworkBackend& backend, Event& exitEvent, StringView cacheHost, u16 cachePort, u16 httpPort, const u8* cryptoKey128)
	{
		LoggerWithWriter logger(logWriter, TC("UbaCacheProxy"));

		NetworkClientCreateInfo nci(logWriter);
		if (cryptoKey128)
			nci.cryptoKey128 = cryptoKey128;
		bool ctorSuccess = true;
		NetworkClient client(ctorSuccess, nci, TC("UbaCacheProxy"));
		if (!ctorSuccess)
			return false;
		auto disconnectGuard = MakeGuard([&]() { client.Disconnect(); });

		client.RegisterOnConnected([&]()
			{
				StackBinaryWriter<1024> writer;
				NetworkMessage msg(client, CacheServiceId, CacheMessageType_Connect, writer);
				writer.WriteU32(CacheNetworkVersion);
				writer.WriteString(TC("UbaCli cacheproxy"));
				writer.WriteBool(true); // observer - does not block maintenance and is not kicked by it
				StackBinaryReader<1024> reader;
				if (!msg.Send(reader))
				{
					logger.Error(TC("Failed to send connect message to cache server (error: %u)"), msg.GetError());
					return;
				}
				if (!reader.ReadBool())
				{
					TString reason = reader.ReadString();
					logger.Warning(TC("Cache server refused connection: %s"), reason.c_str()); // Web requests still work
				}
			});

		client.RegisterOnDisconnected([&]()
			{
				exitEvent.Set();
			});

		if (!client.Connect(backend, cacheHost.CheckTerminated(), cachePort))
			return logger.Error(TC("Failed to connect to cache server %s:%u"), cacheHost.data, cachePort);

		HttpServer http(logWriter, backend);
		Futex rpcLock;

		// Pure tunnel; the cache server owns all web content and routing
		http.SetRequestHandler([&](const char* path, const char* query, HttpServer::Response& response)
			{
				auto writeUnavailable = [&](const char* error)
					{
						const char* prefix = "{\"available\":false,\"error\":\"";
						response.SetContentType("application/json");
						response.body.clear();
						response.AppendBody(prefix, strlen(prefix));
						response.AppendBody(error, strlen(error));
						response.AppendBody("\"}", 2);
					};

				u64 pathLen = strlen(path);
				u64 queryLen = strlen(query);
				if (pathLen > 500 || queryLen > 8*1024) // query can carry hundreds of comma-separated bucket ids
				{
					response.statusCode = 400;
					response.SetBody("Request too long");
					return;
				}

				SCOPED_FUTEX(rpcLock, lock); // Handlers run on per-connection recv threads; serialize the rpc round-trip

				if (!client.IsConnected())
					return writeUnavailable("not connected to cache server");

				StackBinaryWriter<16*1024> writer;
				NetworkMessage msg(client, CacheServiceId, CacheMessageType_HttpRequest, writer);
				writer.Write7BitEncoded(pathLen);
				writer.WriteBytes(path, pathLen);
				writer.Write7BitEncoded(queryLen);
				writer.WriteBytes(query, queryLen);

				Vector<u8> responseBuffer(SendMaxSize);
				BinaryReader reader(responseBuffer.data(), 0, responseBuffer.size());
				if (!msg.Send(reader))
					return writeUnavailable("cache server did not answer (too old version or disconnected)");

				response.statusCode = reader.ReadU32();
				char contentType[64];
				u64 contentTypeLen = reader.Read7BitEncoded();
				if (contentTypeLen >= sizeof(contentType))
					return writeUnavailable("bad response from cache server");
				reader.ReadBytes(contentType, contentTypeLen);
				contentType[contentTypeLen] = 0;
				response.SetContentType(contentType);

				u64 bodyLen = reader.Read7BitEncoded();
				if (bodyLen > reader.GetLeft())
					return writeUnavailable("bad response from cache server");
				response.AppendBody((const char*)responseBuffer.data() + reader.GetPosition(), bodyLen);
			});

		if (!http.StartListen(httpPort))
			return logger.Error(TC("Failed to start http server on port %u"), httpPort);

		logger.Info(TC("Cache proxy connected to %s:%u. Browse to http://localhost:%u/ (ctrl-c to exit)"), cacheHost.data, cachePort, httpPort);

		while (!exitEvent.IsSet(5 * 1000) || !client.IsConnected())
			if (!client.SendKeepAlive())
				break;

		logger.Info(TC("Shutting down cache proxy..."));
		backend.StopListen();
		return true;
	}
}
