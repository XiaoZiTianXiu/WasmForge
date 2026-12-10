// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaBinaryReaderWriter.h"
#include "UbaPlatform.h"
#include "UbaNetworkClient.h"
#include "UbaNetworkServer.h"
#include "UbaNetworkMessage.h"
#include "UbaNetworkBackendTcp.h"
#include "UbaNetworkBackendMemory.h"
#include "UbaTest.h"

UBA_DEFINE_TEST_GROUP(Network, 60)

namespace uba
{
	UBA_TEST(Network, ListenStatus)
	{
		NetworkBackendTcp listener(logger.m_writer);
		NetworkBackendTcp peer(logger.m_writer);
		Event entered(EventResetType_Manual);
		Event release(EventResetType_Manual);
		constexpr u16 port = 1243;
		auto cleanup = MakeGuard([&]() { release.Set(); listener.StopListen(); });
		CHECK_TRUE(listener.StartListen(logger, port, TC("127.0.0.1"), [&](void*, const sockaddr&)
			{
				entered.Set();
				release.IsSet(); // Hold setup while another thread takes the diagnostic snapshot.
				return false;
			}));
		StringBuffer<2048> status;
		listener.AppendListenStatus(status, port);
		CHECK_TRUE(status.Contains(TC("accepted=0 callbacks=0")));
		CHECK_TRUE(peer.Connect(logger, TC("127.0.0.1"), [&](void* connection, const sockaddr&, bool*)
			{
				peer.SetDisconnectCallback(connection, nullptr, [](void*, const Guid&, void*) {});
				peer.SetRecvCallbacks(connection, nullptr, 1, [](void*, const Guid&, u8*, void*&, u8*&, u32&) { return false; }, nullptr, TC("ListenStatus"));
				peer.SetAutoDelete(connection);
				return true;
			}, port));
		CHECK_TRUE(entered.IsSet(3000));
		status.Clear();
		listener.AppendListenStatus(status, port);
		CHECK_TRUE(status.Contains(TC("stage=Callback")));
		CHECK_TRUE(status.Contains(TC("accepted=1 callbacks=1")));
		CHECK_TRUE(status.Contains(TC("last_peer=127.0.0.1:")));
		CHECK_TRUE(status.Contains(TC("stage_age=")));
		logger.Info(TC("%s"), status.data);
		release.Set();
		listener.StopListen();
		status.Clear();
		listener.AppendListenStatus(status, port);
		CHECK_TRUE(status.Contains(TC("no listener")));
		return true;
	}

	UBA_TEST(Network, Sockets)
	{
		static constexpr u16 port = 1346;
		Atomic<u8> result = 0;
		NetworkBackendTcp tcp(logger.m_writer);
		Thread t([&]()
			{
				logger.Info(TC("Starting to Listen"));
				if (!tcp.StartListen(logger, port, TC("127.0.0.1"), [&](void* connection, const sockaddr& remoteSocketAddr)
					{
						logger.Info(TC("Listen got connection"));
						tcp.SetDisconnectCallback(connection, nullptr, [](void*, const Guid&, void*) {});
						tcp.SetRecvCallbacks(connection, &result, 1,
							[](void* context, const Guid& connectionUid, u8* headerData, void*& outBodyContext, u8*& outBodyData, u32& outBodySize)
							{
								*(Atomic<u8>*)context = *headerData;
								//wprintf(TC("Listen got data from peer: %u\n"), *headerData);
								return true;
							},
							nullptr, TC(""));
						return true;
					}))
					logger.Error(TC("Failed to listen"));

				return 0;
			});

		Sleep(100);
		logger.Info(TC("Starting to Connect"));
		if (!tcp.Connect(logger, TC("127.0.0.1"), [&](void* connection, const sockaddr& remoteSocketAddr, bool* timedOut)
			{
				tcp.SetDisconnectCallback(connection, nullptr, [](void*, const Guid&, void*) {});
				tcp.SetRecvCallbacks(connection, &tcp, 1, [](void* context, const Guid& connectionUid, u8* headerData, void*& outBodyContext, u8*& outBodyData, u32& outBodySize) { return true; }, nullptr, TC(""));
				u8 b = 42;
				NetworkBackend::SendContext sc;
				if (!tcp.Send(logger, connection, &b, 1, sc, TC("")))
					logger.Error(TC("Failed to send"));
				return true;
			}, port))
			return logger.Error(TC("Failed to connect"));

		Sleep(200);
		t.Wait();

		CHECK_TRUEF(!(result != 42), TC("Failed to receive data"));

		return true;
	}

	UBA_TEST(Network, ClientServer)
	{
		auto& logWriter = logger.m_writer;
		NetworkBackendTcp networkBackend(logWriter);

		bool ctorSuccess = true;
		NetworkServer server(ctorSuccess, logWriter);
		NetworkClient client(ctorSuccess, logWriter);

		server.RegisterService(1, [&](const ConnectionInfo& connectionInfo, const WorkContext& workContext, MessageInfo& messageInfo, BinaryReader& reader, BinaryWriter& writer)
			{
				logger.Info(TC("Got ping!"));
				UBA_ASSERT(messageInfo.type == SessionMessageType_Ping);
				writer.WriteByte(42);
				return true;
			});

		auto ds = MakeGuard([&]() { networkBackend.StopListen(); server.DisconnectClients(); });
		CHECK_TRUEF(server.StartListen(networkBackend, 1234), TC("Failed to listen"));
		Sleep(100);
		auto dg = MakeGuard([&]() { client.Disconnect(); });
		CHECK_TRUEF(client.Connect(networkBackend, TC("127.0.0.1"), 1234), TC("Failed to connect"));


		StackBinaryWriter<128> writer;
		NetworkMessage msg(client, 1, SessionMessageType_Ping, writer);
		writer.WriteU32(32);
		StackBinaryReader<32> reader;
		CHECK_TRUEF(msg.Send(reader), TC("Failed to get message"));

		u8 value = reader.ReadByte();
		logger.Info(TC("Got value %u"), value);

		CHECK_TRUEF(server.SendKeepAlive(), TC("Failed to send keep alive"));
		Sleep(100);
		return true;
	}

	UBA_TEST(Network, ClientServerSendHandoff)
	{
		auto& logWriter = logger.m_writer;
		NetworkBackendTcp networkBackend(logWriter);

		bool ctorSuccess = true;
		NetworkServerCreateInfo nsci(logWriter);
		nsci.useThreadedSend = true;
		nsci.threadedSendHandoffMaxBytes = 1; // every response except one against an empty queue takes the budget-wait path
		NetworkServer server(ctorSuccess, nsci);
		NetworkClient client(ctorSuccess, logWriter);

		constexpr u32 BodySize = 4096;
		server.RegisterService(1, [&](const ConnectionInfo& connectionInfo, const WorkContext& workContext, MessageInfo& messageInfo, BinaryReader& reader, BinaryWriter& writer)
			{
				u32 value = reader.ReadU32();
				for (u32 i = 0; i != BodySize; ++i)
					writer.WriteByte(u8(value + i));
				return true;
			});

		auto ds = MakeGuard([&]() { networkBackend.StopListen(); server.DisconnectClients(); });
		CHECK_TRUEF(server.StartListen(networkBackend, 1234), TC("Failed to listen"));
		Sleep(100);
		auto dg = MakeGuard([&]() { client.Disconnect(); });
		CHECK_TRUEF(client.Connect(networkBackend, TC("127.0.0.1"), 1234), TC("Failed to connect"));

		for (u32 i = 0; i != 100; ++i)
		{
			StackBinaryWriter<128> writer;
			NetworkMessage msg(client, 1, SessionMessageType_Ping, writer);
			writer.WriteU32(i);
			StackBinaryReader<8192> reader;
			CHECK_TRUEF(msg.Send(reader), TC("Failed to get message %u"), i);
			CHECK_TRUEF(reader.GetLeft() == BodySize, TC("Wrong body size %llu for message %u"), reader.GetLeft(), i);
			for (u32 j = 0; j != BodySize; ++j)
				if (reader.ReadByte() != u8(i + j))
					return logger.Error(TC("Corrupt body at %u for message %u"), j, i);
		}
		return true;
	}

	UBA_TEST(Network, ClientServer2)
	{
		auto& logWriter = logger.m_writer;
		NetworkBackendTcp networkBackend(logWriter);

		bool ctorSuccess = true;
		NetworkServer server(ctorSuccess, logWriter);
		NetworkClient client(ctorSuccess, logWriter);

		server.RegisterService(1, [&](const ConnectionInfo& connectionInfo, const WorkContext& workContext, MessageInfo& messageInfo, BinaryReader& reader, BinaryWriter& writer)
			{
				logger.Info(TC("Got ping!"));
				UBA_ASSERT(messageInfo.type == SessionMessageType_Ping);
				writer.WriteByte(42);
				return true;
			});

		CHECK_TRUEF(client.StartListen(networkBackend, 1239), TC("Client failed to listen"));
		Sleep(100);
		auto ds = MakeGuard([&]() { networkBackend.StopListen(); server.DisconnectClients(); });
		auto dg = MakeGuard([&]() { client.Disconnect(); });
		CHECK_TRUEF(server.AddClient(networkBackend, TC("127.0.0.1"), 1239), TC("Server failed to connect"));
		CHECK_TRUEF(server.AddClient(networkBackend, TC("127.0.0.1"), 1239), TC("Server failed to connect second"));

		u64 time = GetTime();
		while (!client.GetConnectionCount())
		{
			CHECK_TRUEF(!(TimeToMs(GetTime() - time) > 4000), TC("Client failed to establish connection"));
			Sleep(100);
		}

		StackBinaryWriter<128> writer;
		NetworkMessage msg(client, 1, SessionMessageType_Ping, writer);
		writer.WriteU32(32);
		StackBinaryReader<32> reader;
		CHECK_TRUEF(msg.Send(reader), TC("Failed to get message"));

		u8 value = reader.ReadByte();
		logger.Info(TC("Got value %u"), value);
		return true;
	}

	UBA_TEST(Network, ClientServerPendingHandshake)
	{
		Event versionReceived(EventResetType_Manual);
		Event disconnected(EventResetType_Manual);
		Atomic<bool> callbackSucceeded = false;
		Atomic<u32> callbackCount = 0;
		NetworkBackendTcp networkBackend(logger.m_writer);
		NetworkBackendTcp stalledPeer(logger.m_writer);
		bool ctorSuccess = true;
		NetworkServer server(ctorSuccess, logger.m_writer);
		NetworkClient client(ctorSuccess, logger.m_writer);
		auto cleanup = MakeGuard([&]() { client.Disconnect(); networkBackend.StopListen(); server.DisconnectClients(); });
		CHECK_TRUE(ctorSuccess);
		client.RegisterOnDisconnected([&]() { networkBackend.StopListen(); disconnected.Set(); });

		server.RegisterService(1, [](const ConnectionInfo&, const WorkContext&, MessageInfo&, BinaryReader&, BinaryWriter& writer)
			{
				writer.WriteByte(42);
				return true;
			});
		client.RegisterOnConnected([&]()
			{
				// OnConnected must run off the receive thread: it can make synchronous requests.
				++callbackCount;
				StackBinaryWriter<128> writer;
				NetworkMessage msg(client, 1, SessionMessageType_Ping, writer);
				writer.WriteByte(0);
				StackBinaryReader<32> reader;
				callbackSucceeded = msg.Send(reader) && reader.ReadByte() == 42;
			});

		constexpr u16 port = 1240;
		CHECK_TRUE(client.StartListen(networkBackend, port, TC("127.0.0.1")));
		CHECK_TRUE(stalledPeer.Connect(logger, TC("127.0.0.1"), [&](void* connection, const sockaddr&, bool*)
			{
				stalledPeer.SetDisconnectCallback(connection, nullptr, [](void*, const Guid&, void*) {});
				stalledPeer.SetRecvCallbacks(connection, &versionReceived, sizeof(u32) + sizeof(Guid),
					[](void* context, const Guid&, u8*, void*&, u8*&, u32&)
					{
						((Event*)context)->Set(); // Deliberately withhold the server's handshake reply.
						return true;
					}, nullptr, TC("TestReceiveVersion"));
				return true;
			}, port));
		CHECK_TRUE(versionReceived.IsSet(3000));
		CHECK_TRUE(client.GetConnectionCount() == 0);
		CHECK_TRUE(!client.IsOrWasConnected());

		CHECK_TRUE(server.AddClient(networkBackend, TC("127.0.0.1"), port));
		CHECK_TRUEF(client.IsConnected(3000), TC("Pending handshake blocked the next connection"));
		CHECK_TRUE(callbackSucceeded && callbackCount == 1);

		// The unanswered handshake must not contribute to the connected count.
		CHECK_TRUE(client.GetConnectionCount() == 1);
		StackBinaryWriter<128> writer;
		NetworkMessage msg(client, 1, SessionMessageType_Ping, writer);
		writer.WriteByte(0);
		StackBinaryReader<32> reader;
		CHECK_TRUE(msg.Send(reader) && reader.ReadByte() == 42);
		server.DisconnectClients();
		CHECK_TRUE(disconnected.IsSet(3000)); // The disconnect callback can stop listening with another handshake pending.
		client.Disconnect();
		CHECK_TRUE(client.GetConnectionCount() == 0);
		return true;
	}

	UBA_TEST(Network, ClientServerPendingHandshakeShutdown)
	{
		Event versionReceived(EventResetType_Manual);
		NetworkBackendTcp networkBackend(logger.m_writer);
		NetworkBackendTcp stalledPeers(logger.m_writer);
		bool ctorSuccess = true;
		NetworkClient client(ctorSuccess, logger.m_writer);
		auto cleanup = MakeGuard([&]() { client.Disconnect(); });
		CHECK_TRUE(ctorSuccess);
		constexpr u16 port = 1241;
		CHECK_TRUE(client.StartListen(networkBackend, port, TC("127.0.0.1")));
		// Leave a burst of handshake replies unanswered and cancel them together.
		for (u32 i = 0; i != 32; ++i)
		{
			versionReceived.Reset();
			CHECK_TRUE(stalledPeers.Connect(logger, TC("127.0.0.1"), [&](void* connection, const sockaddr&, bool*)
				{
					stalledPeers.SetDisconnectCallback(connection, nullptr, [](void*, const Guid&, void*) {});
					stalledPeers.SetRecvCallbacks(connection, &versionReceived, sizeof(u32) + sizeof(Guid),
						[](void* context, const Guid&, u8*, void*&, u8*&, u32&)
						{
							((Event*)context)->Set();
							return true;
						}, nullptr, TC("TestReceiveVersion"));
					return true;
				}, port));
			CHECK_TRUE(versionReceived.IsSet(3000));
		}
		u64 start = GetTime();
		Thread disconnectThread([&]() { client.Disconnect(); return 0; });
		client.Disconnect(); // Both callers must join/cancel setup, even with no established connections.
		disconnectThread.Wait();
		CHECK_TRUEF(TimeToMs(GetTime() - start) < 3000, TC("Shutdown waited for handshake timeouts"));
		CHECK_TRUE(client.GetConnectionCount() == 0);
		return true;
	}

	UBA_TEST(Network, ClientServerFailedHandshakeThenCrypto)
	{
		Event handshakeReceived(EventResetType_Manual);
		NetworkBackendTcp networkBackend(logger.m_writer);
		NetworkBackendTcp failedPeer(logger.m_writer);
		constexpr u8 crypto[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
		NetworkClientCreateInfo ci(logger.m_writer);
		ci.cryptoKey128 = crypto;
		ci.workerCount = 1;
		bool ctorSuccess = true;
		NetworkClient client(ctorSuccess, ci);
		NetworkServer server(ctorSuccess, logger.m_writer);
		auto cleanup = MakeGuard([&]() { client.Disconnect(); networkBackend.StopListen(); server.DisconnectClients(); });
		CHECK_TRUE(ctorSuccess);
		constexpr u16 port = 1242;
		CHECK_TRUE(client.StartListen(networkBackend, port, TC("127.0.0.1")));

		void* failedConnection = nullptr;
		CHECK_TRUE(failedPeer.Connect(logger, TC("127.0.0.1"), [&](void* connection, const sockaddr&, bool*)
			{
				failedConnection = connection;
				failedPeer.SetDisconnectCallback(connection, nullptr, [](void*, const Guid&, void*) {});
				failedPeer.SetRecvCallbacks(connection, &handshakeReceived, 1,
					[](void* context, const Guid&, u8*, void*&, u8*&, u32&)
					{
						((Event*)context)->Set();
						return true;
					}, nullptr, TC("TestHandshake"));
				return true;
			}, port));
		CHECK_TRUE(handshakeReceived.IsSet(3000));
		failedPeer.Shutdown(failedConnection); // Disconnect before replying to the handshake.
		CHECK_TRUE(client.IsOrWasConnected(3000));
		CHECK_TRUE(!client.IsConnected() && client.GetConnectionCount() == 0);

		server.RegisterService(1, [](const ConnectionInfo&, const WorkContext&, MessageInfo&, BinaryReader&, BinaryWriter& writer)
			{
				writer.WriteByte(42);
				return true;
			});
		CHECK_TRUE(server.AddClient(networkBackend, TC("127.0.0.1"), port, crypto));
		CHECK_TRUE(client.IsConnected(3000));
		CHECK_TRUE(client.GetConnectionCount() == 1);
		// Stopping acceptance leaves the established encrypted connection usable.
		networkBackend.StopListen(port);
		StackBinaryWriter<128> writer;
		NetworkMessage msg(client, 1, SessionMessageType_Ping, writer);
		writer.WriteByte(0);
		StackBinaryReader<32> reader;
		CHECK_TRUE(msg.Send(reader) && reader.ReadByte() == 42);
		return true;
	}

	UBA_TEST(Network, ClientServerMem)
	{
		auto& logWriter = logger.m_writer;
		NetworkBackendMemory networkBackend(logWriter);

		bool ctorSuccess = true;
		NetworkServer server(ctorSuccess, logWriter);
		NetworkClient client(ctorSuccess, logWriter);

		server.RegisterService(1, [&](const ConnectionInfo& connectionInfo, const WorkContext& workContext, MessageInfo& messageInfo, BinaryReader& reader, BinaryWriter& writer)
			{
				logger.Info(TC("Got ping!"));
				UBA_ASSERT(messageInfo.type == SessionMessageType_Ping);
				writer.WriteByte(42);
				return true;
			});

		auto ds = MakeGuard([&]() { server.DisconnectClients(); });
		CHECK_TRUEF(server.StartListen(networkBackend, 1234), TC("Failed to listen"));
		Sleep(100);
		auto dg = MakeGuard([&]() { client.Disconnect(); });
		CHECK_TRUEF(client.Connect(networkBackend, TC("127.0.0.1"), 1234), TC("Failed to connect"));


		StackBinaryWriter<128> writer;
		NetworkMessage msg(client, 1, SessionMessageType_Ping, writer);
		writer.WriteU32(32);
		StackBinaryReader<32> reader;
		CHECK_TRUEF(msg.Send(reader), TC("Failed to get message"));

		u8 value = reader.ReadByte();
		CHECK_TRUEF(!(value != 42), TC("Got wrong value %u, expected 42"), value);
		logger.Info(TC("Got value %u"), value);
		return true;
	}

	UBA_TEST(Network, ClientServerCrypto)
	{
		auto& logWriter = logger.m_writer;
		NetworkBackendTcp networkBackend(logWriter);

		constexpr u8 crypto[] = { 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f };

		NetworkClientCreateInfo ci(logWriter);
		ci.cryptoKey128 = crypto;

		bool ctorSuccess = true;
		NetworkServer server(ctorSuccess, logWriter);
		NetworkClient client(ctorSuccess, ci);

		server.RegisterCryptoKey(crypto);

		server.RegisterService(1, [&](const ConnectionInfo& connectionInfo, const WorkContext& workContext, MessageInfo& messageInfo, BinaryReader& reader, BinaryWriter& writer)
			{
				logger.Info(TC("Got ping!"));
				CHECK_TRUE(reader.ReadU32() == 32);
				UBA_ASSERT(messageInfo.type == SessionMessageType_Ping);
				writer.WriteByte(42);
				writer.WriteGuid({});
				return true;
			});

		auto ds = MakeGuard([&]() { networkBackend.StopListen(); server.DisconnectClients(); });
		CHECK_TRUEF(server.StartListen(networkBackend, 1234, TC("0.0.0.0"), true), TC("Failed to listen"));
		Sleep(100);
		auto dg = MakeGuard([&]() { client.Disconnect(); });
		CHECK_TRUEF(client.Connect(networkBackend, TC("127.0.0.1"), 1234), TC("Failed to connect"));


		{
			StackBinaryWriter<128> writer;
			NetworkMessage msg(client, 1, SessionMessageType_Ping, writer);
			writer.WriteU32(32);
			writer.WriteGuid({});
			StackBinaryReader<32> reader;
			CHECK_TRUEF(msg.Send(reader), TC("Failed to get message"));
			u8 value = reader.ReadByte();
			CHECK_TRUE(value == 42);
		}

		{
			StackBinaryWriter<128> writer;
			NetworkMessage msg(client, 1, SessionMessageType_Ping, writer);
			writer.WriteU32(32);
			StackBinaryReader<32> reader;
			Event ev(EventResetType_Manual);
			if (!msg.SendAsync(reader, [](bool error, void* userData) { ((Event*)userData)->Set(); }, &ev))
				return logger.Error(TC("Failed to get message"));
			ev.IsSet();
			CHECK_TRUE(msg.ProcessAsyncResults(reader));
			u8 value = reader.ReadByte();
			CHECK_TRUE(value == 42);
		}

		CHECK_TRUEF(server.SendKeepAlive(), TC("Failed to send keep alive"));
		Sleep(100);
		return true;
	}

	#if PLATFORM_WINDOWS
	UBA_TEST(Network, BlockedSendTeardown)
	{
		// A peer that accepts but never reads parks the sender inside a blocking send() holding sendLock. Shutdown has to
		// release it instead of waiting for a drain that never comes, with the status thread polling that lock meanwhile.
		constexpr u16 port = 1245;
		WSADATA wsaData;
		CHECK_TRUE(WSAStartup(MAKEWORD(2, 2), &wsaData) == 0);
		auto wsaCleanup = MakeGuard([]() { WSACleanup(); });
		SOCKET listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		CHECK_TRUE(listenSocket != INVALID_SOCKET);
		auto closeListen = MakeGuard([&]() { closesocket(listenSocket); });
		sockaddr_in addr = {};
		addr.sin_family = AF_INET;
		addr.sin_port = htons(port);
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		CHECK_TRUE(bind(listenSocket, (sockaddr*)&addr, sizeof(addr)) == 0);
		CHECK_TRUE(listen(listenSocket, 1) == 0);

		NetworkBackendTcpCreateInfo info(logger.m_writer);
		info.forceBlockingSockets = true;
		info.useOverlappedSend = false;
		info.statusUpdateSeconds = 1;
		Event disconnected(EventResetType_Manual); // Outlives client, whose destructor can still run the disconnect callback
		void* connection = nullptr;
		NetworkBackendTcp client(info);
		u64 clientCreateTime = GetTime();

		CHECK_TRUE(client.Connect(logger, TC("127.0.0.1"), [&](void* c, const sockaddr&, bool*)
			{
				client.SetDisconnectCallback(c, &disconnected, [](void* context, const Guid&, void*) { ((Event*)context)->Set(); });
				client.SetRecvCallbacks(c, nullptr, 1, [](void*, const Guid&, u8*, void*&, u8*&, u32&) { return true; }, nullptr, TC("BlockedSend"));
				connection = c;
				return true;
			}, port));

		SOCKET peer = accept(listenSocket, nullptr, nullptr);
		CHECK_TRUE(peer != INVALID_SOCKET);
		auto closePeer = MakeGuard([&]() { closesocket(peer); });
		int recvBufferSize = 64 * 1024;
		setsockopt(peer, SOL_SOCKET, SO_RCVBUF, (const char*)&recvBufferSize, sizeof(recvBufferSize));

		Event sendReturned(EventResetType_Manual);
		Atomic<u64> sendCount = 0;
		Thread sender([&]()
			{
				Vector<u8> data(32 * 1024 * 1024);
				while (true)
				{
					NetworkBackend::SendContext sendContext;
					if (!client.Send(logger, connection, data.data(), u32(data.size()), sendContext, TC("BlockedSend")))
						break;
					++sendCount;
				}
				sendReturned.Set();
				return 0;
			});

		u64 lastCount = ~0ull;
		u32 unchangedMs = 0;
		for (u32 waitedMs = 0; waitedMs < 5000 && unchangedMs < 300 && !sendReturned.IsSet(0); waitedMs += 50)
		{
			Sleep(50);
			u64 count = sendCount;
			unchangedMs = count == lastCount ? unchangedMs + 50 : 0;
			lastCount = count;
		}
		bool sendBlocked = unchangedMs >= 300 && !sendReturned.IsSet(0);

		// The status thread first ticks a second after creation, and has to find sendLock taken to cover its TryEnter
		while (TimeToMs(GetTime() - clientCreateTime) < 1200)
			Sleep(50);

		client.Shutdown(connection);
		bool sendReleased = sendReturned.IsSet(10000);
		bool disconnectCalled = disconnected.IsSet(10000);

		closePeer.Execute(); // A send that shutdown failed to release fails here instead of hanging the join
		sender.Wait();

		CHECK_TRUEF(sendBlocked, TC("Send never blocked, so a blocked send was not exercised"));
		CHECK_TRUEF(sendReleased, TC("Shutdown did not release the blocked send"));
		CHECK_TRUE(disconnectCalled);
		return true;
	}

	static bool RunNoWaitSendWhileBlocked(LoggerWithWriter& logger, u16 port, bool blockingSockets, bool threadedSend)
	{
		// A recv thread answering a keepalive must not wait behind another send that is stuck on a peer that stops
		// reading; the peer can be waiting for that recv thread to read before it reads again
		WSADATA wsaData;
		CHECK_TRUE(WSAStartup(MAKEWORD(2, 2), &wsaData) == 0);
		auto wsaCleanup = MakeGuard([]() { WSACleanup(); });
		SOCKET listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		CHECK_TRUE(listenSocket != INVALID_SOCKET);
		auto closeListen = MakeGuard([&]() { closesocket(listenSocket); });
		sockaddr_in addr = {};
		addr.sin_family = AF_INET;
		addr.sin_port = htons(port);
		addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		CHECK_TRUE(bind(listenSocket, (sockaddr*)&addr, sizeof(addr)) == 0);
		CHECK_TRUE(listen(listenSocket, 1) == 0);

		NetworkBackendTcpCreateInfo info(logger.m_writer);
		info.forceBlockingSockets = blockingSockets;
		info.useOverlappedSend = false;
		Event disconnected(EventResetType_Manual); // Outlives client, whose destructor can still run the disconnect callback
		void* connection = nullptr;
		NetworkBackendTcp client(info);

		CHECK_TRUE(client.Connect(logger, TC("127.0.0.1"), [&](void* c, const sockaddr&, bool*)
			{
				client.SetDisconnectCallback(c, &disconnected, [](void* context, const Guid&, void*) { ((Event*)context)->Set(); });
				client.SetRecvCallbacks(c, nullptr, 1, [](void*, const Guid&, u8*, void*&, u8*&, u32&) { return true; }, nullptr, TC("NoWaitSend"));
				if (threadedSend)
					client.SetThreadedSend(c);
				connection = c;
				return true;
			}, port));

		SOCKET peer = accept(listenSocket, nullptr, nullptr);
		CHECK_TRUE(peer != INVALID_SOCKET);
		auto closePeer = MakeGuard([&]() { closesocket(peer); });
		int recvBufferSize = 64 * 1024;
		setsockopt(peer, SOL_SOCKET, SO_RCVBUF, (const char*)&recvBufferSize, sizeof(recvBufferSize));

		Event sendReturned(EventResetType_Manual);
		Atomic<u64> sendCount = 0;
		Thread sender([&]()
			{
				Vector<u8> data(32 * 1024 * 1024);
				while (true)
				{
					NetworkBackend::SendContext sendContext;
					if (!client.Send(logger, connection, data.data(), u32(data.size()), sendContext, TC("BlockedSend")))
						break;
					++sendCount;
				}
				sendReturned.Set();
				return 0;
			});

		u64 lastCount = ~0ull;
		u32 unchangedMs = 0;
		for (u32 waitedMs = 0; waitedMs < 5000 && unchangedMs < 300 && !sendReturned.IsSet(0); waitedMs += 50)
		{
			Sleep(50);
			u64 count = sendCount;
			unchangedMs = count == lastCount ? unchangedMs + 50 : 0;
			lastCount = count;
		}
		bool sendBlocked = unchangedMs >= 300 && !sendReturned.IsSet(0);

		Event noWaitReturned(EventResetType_Manual);
		Atomic<bool> noWaitResult = false;
		Thread noWaitSender([&]()
			{
				u8 data[6] = { SystemMessageType_KeepAlive, 0, 1, 0, 0, 0 };
				NetworkBackend::SendContext sendContext(NetworkBackend::SendFlags_NoWait);
				noWaitResult = client.Send(logger, connection, data, sizeof(data), sendContext, TC("NoWaitSend"));
				noWaitReturned.Set();
				return 0;
			});
		bool noWaitReturnedInTime = noWaitReturned.IsSet(2000);

		client.Shutdown(connection);
		bool sendReleased = sendReturned.IsSet(10000);
		bool disconnectCalled = disconnected.IsSet(10000);

		closePeer.Execute(); // A send that shutdown failed to release fails here instead of hanging the join
		sender.Wait();
		noWaitSender.Wait();

		CHECK_TRUEF(sendBlocked, TC("Send never blocked, so a blocked send was not exercised"));
		CHECK_TRUEF(noWaitReturnedInTime, TC("NoWait send waited behind the blocked send"));
		CHECK_TRUE(noWaitResult);
		CHECK_TRUEF(sendReleased, TC("Shutdown did not release the blocked send"));
		CHECK_TRUE(disconnectCalled);
		return true;
	}

	UBA_TEST(Network, NoWaitSendWhileBlocked)
	{
		CHECK_TRUEF(RunNoWaitSendWhileBlocked(logger, 1246, true, false), TC("Blocking sockets"));
		CHECK_TRUEF(RunNoWaitSendWhileBlocked(logger, 1247, false, false), TC("Non-blocking sockets"));
		CHECK_TRUEF(RunNoWaitSendWhileBlocked(logger, 1248, false, true), TC("Threaded send"));
		return true;
	}
	#endif
}
