// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaNetworkClient.h"
#include "UbaConfig.h"
#include "UbaCrypto.h"
#include "UbaBinaryReaderWriter.h"
#include "UbaEnvironment.h"
#include "UbaIoStallDetector.h"
#include "UbaNetworkBackendTcp.h"
#include "UbaNetworkMessage.h"
#include <stdlib.h>
#include <stdio.h>

namespace uba
{
	void NetworkClientCreateInfo::Apply(Config& config, const tchar* tableName)
	{
		const ConfigTable* tablePtr = config.GetTable(tableName);
		if (!tablePtr)
			return;
		const ConfigTable& table = *tablePtr;
		table.GetValueAsU32(recvBufferSize, TC("RecvBufferSize"));
		table.GetValueAsU32(sendBufferSize, TC("SendBufferSize"));
		table.GetValueAsBool(useThreadedSend, TC("UseThreadedSend"));
	}

	struct NetworkClient::Connection
	{
		Connection(NetworkClient& o) : owner(o), disconnectedEvent(EventResetType_Manual) {}
		NetworkClient& owner;
		void* backendConnection = nullptr;
		Atomic<u32> connected = 0;
		Event disconnectedEvent;
		NetworkBackend* backend = nullptr;
		Guid cryptoIV;

		#if UBA_TRACK_NETWORK_TIMES
		Atomic<u64> lastSendTime = 0;
		Atomic<u64> lastHeaderRecvTime = 0;
		Atomic<u64> lastBodyRecvTime = 0;
		#endif
	};

	// Outbound Connect keeps this on its stack. Accepted connections keep it in
	// m_handshakes until the receive/disconnect callback has finished with it.
	struct NetworkClient::Handshake
	{
		Handshake(NetworkClient& c, NetworkBackend& b, void* bc, bool async = false)
		: client(c), backend(b), backendConnection(bc), asynchronous(async) {}

		void Complete()
		{
			client.m_isOrWasConnected.Set();
			if (asynchronous && client.CheckHandshakeResult(*this, nullptr) && firstConnection)
				client.AddWork([c = &client](const WorkContext&) { c->NotifyConnected(); }, 1, TC("Connected"));
			done.Set(); // Last access: the owner may now release the handshake.
		}

		NetworkClient& client;
		NetworkBackend& backend;
		void* backendConnection;
		bool asynchronous;
		bool firstConnection = false;
		Atomic<u8> error = 255;
		Event done{EventResetType_Manual};
	};

	NetworkClient::NetworkClient(bool& outCtorSuccess, const NetworkClientCreateInfo& info, const tchar* name)
	: WorkManagerImpl(info.workerCount == ~0u ? GetLogicalProcessorCount() : info.workerCount, TC("UbaWrk/NetClnt"))
	,	m_logWriter(info.logWriter)
	,	m_logger(info.logWriter, SetGetPrefix(name))
	,	m_isConnected(EventResetType_Manual)
	,	m_isOrWasConnected(EventResetType_Manual)
	,	m_isOrWasConnecting(EventResetType_Manual)
	{
		outCtorSuccess = true;

		u32 fixedSendSize = Max(info.sendSize, (u32)(4*1024));
		fixedSendSize = Min(fixedSendSize, (u32)(SendMaxSize));
		if (info.sendSize != fixedSendSize)
			m_logger.Detail(TC("Adjusted msg size to %u to stay inside limits"), fixedSendSize);
		m_sendSize = fixedSendSize;
		m_receiveTimeoutSeconds = info.receiveTimeoutSeconds;
		m_useMessagePriority = info.useMessagePriority;
		m_useThreadedSend = info.useThreadedSend;
		m_recvBufferSize = info.recvBufferSize;
		m_sendBufferSize = info.sendBufferSize;

		m_connectionsIt = m_connections.end();

		if (info.cryptoKey128)
		{
			m_cryptoKey = Crypto::CreateKey(m_logger, info.cryptoKey128);
			if (m_cryptoKey == InvalidCryptoKey)
				outCtorSuccess = false;
		}

		#if UBA_TRACK_NETWORK_TIMES
		m_startTime = GetTime();
		#endif
	}

	NetworkClient::~NetworkClient()
	{
		UBA_ASSERTF(m_connections.empty(), TC("Client still has connections (%llu). %s"), m_connections.size(), m_isDisconnecting ? TC("") : TC("Disconnect has not been called"));

		if (m_cryptoKey)
			Crypto::DestroyKey(m_cryptoKey);
	}

	bool NetworkClient::Connect(NetworkBackend& backend, const tchar* ip, u16 port, bool* timedOut)
	{
		return backend.Connect(m_logger, ip, [&](void* connection, const sockaddr& remoteSocketAddr, bool* timedOut)
			{
				return AddConnection(backend, connection, timedOut);
			}, port, timedOut);
	}

	bool NetworkClient::AddConnection(NetworkBackend& backend, void* backendConnection, bool* timedOut)
	{
		Handshake handshake(*this, backend, backendConnection);
		if (!BeginHandshake(handshake))
			backend.Shutdown(backendConnection);
		if (!handshake.done.IsSet(20*1000)) // Normally the backend's 10-second receive timeout completes this first.
		{
			m_logger.Info(TC("Timed out after 20 seconds waiting for connection response from server."));
			backend.Shutdown(backendConnection);
			handshake.done.IsSet(); // Keep the callback context alive until shutdown has finished with it.
		}
		if (!CheckHandshakeResult(handshake, timedOut))
			return false;
		if (handshake.firstConnection)
			NotifyConnected();
		return true;
	}

	bool NetworkClient::AcceptConnection(NetworkBackend& backend, void* backendConnection)
	{
		if (m_isDisconnecting)
			return false;

		// Keep ownership here until the send returns, even if its response arrives first.
		// Disconnect joins the listener before collecting pending handshakes.
		auto handshake = std::make_unique<Handshake>(*this, backend, backendConnection, true);
		if (!BeginHandshake(*handshake))
			backend.Shutdown(backendConnection);

		Handshakes completed;
		{
			SCOPED_FUTEX(m_handshakesLock, lock);
			for (auto it = m_handshakes.begin(); it != m_handshakes.end();)
			{
				if (!(*it)->done.IsSet(0))
				{
					++it;
					continue;
				}
				completed.emplace_back(std::move(*it));
				it = m_handshakes.erase(it);
			}
			m_handshakes.emplace_back(std::move(handshake));
		}
		// Successful handshakes transferred the backend connection to m_connections.
		// Deleting failed connections may join a receive thread, so do it outside the lock.
		for (auto& old : completed)
			if (old->error)
				old->backend.DeleteConnection(old->backendConnection);
		return true; // Client owns cleanup from here, including failed handshakes.
	}

	bool NetworkClient::BeginHandshake(Handshake& rc)
	{
		auto& backend = rc.backend;
		void* backendConnection = rc.backendConnection;
		m_isOrWasConnecting.Set();
		backend.SetRecvTimeout(backendConnection, 10*1000, nullptr, nullptr);
		if (IsWindows && !IsRunningWine())
		{
			if (m_recvBufferSize)
				backend.SetRecvBufferSize(backendConnection, m_recvBufferSize);
			if (m_sendBufferSize)
				backend.SetSendBufferSize(backendConnection, m_sendBufferSize);
		}

		if (m_useThreadedSend)
			backend.SetThreadedSend(backendConnection);

		backend.SetDisconnectCallback(backendConnection, &rc, [](void* context, const Guid& connectionUid, void* connection)
			{
				auto& rc = *(Handshake*)context;
				if (rc.error == 0)
					rc.error = 4;
				rc.Complete();
			});

		u32 recvSize = 1 + sizeof(Guid);
		if (m_cryptoKey !=InvalidCryptoKey)
			recvSize += sizeof(Guid);

		backend.SetRecvCallbacks(backendConnection, &rc, recvSize, [](void* context, const Guid& connectionUid, u8* headerData, void*& outBodyContext, u8*& outBodyData, u32& outBodySize)
			{
				auto& rc = *(Handshake*)context;
				NetworkClient& client = rc.client;

				rc.error = *headerData;
				Guid serverUid = *(Guid*)(headerData+1);
				Guid cryptoIV;
				
				CryptoKey key = client.m_cryptoKey;
				if (key != InvalidCryptoKey)
					cryptoIV = *(Guid*)(headerData+17);

				if (serverUid == Guid())
					rc.error = 5;

				if (!rc.error)
				{
					SCOPED_FUTEX(client.m_serverUidLock, lock);
					if (client.m_serverUid == Guid())
						client.m_serverUid = serverUid;
					else if (client.m_serverUid != serverUid) // Seems like two different servers tried to connect to this client.. keep the first one and ignore the others
						rc.error = 6;
				}

				if (!rc.error)
				{
					if (key != InvalidCryptoKey)
					{
						Guid initVector;
						if (!Crypto::Decrypt(client.m_logger, key, (u8*)&cryptoIV, sizeof(cryptoIV), initVector))
							return false;
					}

					if (!client.ConnectedCallback(rc.backend, rc.backendConnection, cryptoIV, rc.firstConnection))
						rc.error = 4;
				}

				if (rc.error != 0)
					return false;

				rc.Complete();
				return true;

			}, nullptr, TC("Connecting"));


		StackBinaryWriter<1024> handshakeData;
		if (m_cryptoKey != InvalidCryptoKey)
		{
			handshakeData.WriteByte(1);
			// If we have a crypto key we start by sending a predefined 128 bytes blob that is encrypted.
			// If server decrypt it to the same blob, we're good on that part
			u8* encryptedBuffer = handshakeData.AllocWrite(sizeof(EncryptionHandshakeString));//[1024];
			memcpy(encryptedBuffer, EncryptionHandshakeString, sizeof(EncryptionHandshakeString));
			Guid initVector;
			if (!Crypto::Encrypt(m_logger, m_cryptoKey, encryptedBuffer, sizeof(EncryptionHandshakeString), initVector))
				return false;
		}

		handshakeData.WriteU32(SystemNetworkVersion);
		handshakeData.WriteBytes(&m_uid, sizeof(m_uid));

		NetworkBackend::SendContext sendContext;
		return backend.Send(m_logger, backendConnection, handshakeData.GetData(), u32(handshakeData.GetPosition()), sendContext, TC("Handshake"));
	}

	bool NetworkClient::CheckHandshakeResult(Handshake& rc, bool* timedOut)
	{
		if (rc.error == 1) // Bad version
			return m_logger.Error(TC("Version mismatch with server"));

		if (rc.error == 2)
			return m_logger.Error(TC("Server failed to receive client uid"));

		if (rc.error == 3)
		{
			if (!timedOut)
				return m_logger.Error(TC("Server does not allow new clients"));
			*timedOut = true;
			Sleep(1000); // Kind of ugly, but we want the retry-clients to keep retrying so we pretend it is a timeout
			return false;
		}

		if (rc.error == 4)
		{
			if (m_isDisconnecting)
				return false;
			if (!timedOut)
				return m_logger.Error(TC("Server disconnected"));
			*timedOut = true;
			Sleep(1000); // Kind of ugly, but we want the retry-clients to keep retrying so we pretend it is a timeout
			return false;
		}

		if (rc.error == 5)
			return m_logger.Error(TC("A connection to a server with uid zero was requested."));

		if (rc.error == 6)
			return m_logger.Warning(TC("A connection to a server with different uid was requested. Ignore"));

		return rc.error == 0;
	}

	void NetworkClient::NotifyConnected()
	{
		// These callbacks may make synchronous requests, so never run on the receive thread.
		SCOPED_FUTEX(m_onConnectedFunctionsLock, lock);
		if (m_isDisconnecting || m_connectionFailure)
			return;

		for (auto& f : m_onConnectedFunctions)
			f();
		m_isConnected.Set();
		if (m_isDisconnecting || m_connectionFailure)
			m_isConnected.Reset();
	}

	constexpr u32 SendHeaderSize = 6;
	constexpr u32 ReceiveHeaderSize = 5;

	void NetworkClient::DisconnectCallback(void* context, const Guid& connectionUid, void* connection)
	{
		auto& c = *(Connection*)context;
		c.owner.OnDisconnected(c, 1);
		c.disconnectedEvent.Set();
	}

	bool NetworkClient::ConnectedCallback(NetworkBackend& backend, void* backendConnection, const Guid& cryptoIV, bool& firstConnection)
	{
		SCOPED_WRITE_LOCK(m_connectionsLock, lock);
		if (m_isDisconnecting || m_connectionFailure)
			return false;
		m_connections.emplace_back(*this);
		Connection* connection = &m_connections.back();
		connection->backendConnection = backendConnection;
		connection->connected = 1;
		connection->backend = &backend;
		connection->cryptoIV = cryptoIV;

		#if 0 // Haven't really seen any difference by setting priority on socket. Will need more testing
		if (m_useMessagePriority && m_connections.size() > 3)
		{
			auto& firstConnection = m_connections.front();
			firstConnection.backend->SetPriority(firstConnection.backendConnection);
		}
		#endif

		SCOPED_FUTEX(m_connectionsItLock, l); // Take this lock to make sure callbacks are set before connection is used
		m_connectionsIt = --m_connections.end();

		m_logger.Detail(TC("Connected to server... (0x%p)"), backendConnection);

		backend.SetRecvTimeout(backendConnection, m_receiveTimeoutSeconds*1000, nullptr, nullptr);

		// Publish the count before the regular disconnect callback can decrement it.
		firstConnection = m_connectionCount.fetch_add(1) == 0;
		backend.SetDisconnectCallback(backendConnection, connection, DisconnectCallback);
		backend.SetRecvCallbacks(backendConnection, connection, ReceiveHeaderSize, ReceiveResponseHeader, ReceiveResponseBody, TC("ReceiveMessageResponse"));
		return true;
	}

	bool NetworkClient::ReceiveResponseHeader(void* context, const Guid& connectionUid, u8* headerData, void*& outBodyContext, u8*& outBodyData, u32& outBodySize)
	{
		auto& connection = *(Connection*)context;
		auto& client = connection.owner;

		#if UBA_TRACK_NETWORK_TIMES
		connection.lastHeaderRecvTime = GetTime();
		#endif

		u16 messageId = u16(headerData[0] << 8) | u16((*(u32*)(headerData + 1) & 0xff000000) >> 24);
		u32 messageSize = *(u32*)(headerData + 1) & 0x00FFFFFF;

		if (messageSize == MessageKeepAliveSize) // Keep alive message
		{
			// Must not block here: this recv thread would stop reading while a worker's send on this connection waits for the server to read,
			// and the server can be waiting for us to read before it does
			u8 data[6] = { SystemMessageType_KeepAlive, 0, 1, 0, 0, 0 };
			NetworkBackend::SendContext sendContext(NetworkBackend::SendFlags_NoWait);
			return connection.backend->Send(client.m_logger, connection.backendConnection, data, sizeof(data), sendContext, TC("KeepAliveNoResponse"));
		}

		NetworkMessage* msg;
		{
			LOG_STALL_SCOPE(client.m_logger, 5, TC("Took more than %s to get message from id"));
			SCOPED_READ_LOCK(client.m_activeMessagesLock, lock);
			if (!connection.connected)
				return false;
			if (messageId >= client.m_activeMessages.size())
				return client.m_logger.Error(TC("Message id %u is higher than max %u"), messageId, u32(client.m_activeMessages.size()));
			msg = client.m_activeMessages[messageId];
			if (!msg)
				return false;
			msg->m_bodyRecvInFlight = true;  // From here until Done the recv thread owns the message; OnDisconnected must not Done it while its response buffer is being written
		}

		if (messageSize == MessageErrorSize || messageSize == MessageErrorSize - ReceiveHeaderSize)  // ReceiveHeaderSize is removed from size in server send
		{
			msg->m_error = 1;
			msg->Done();
			return true;
		}
		
		if (!messageSize)
		{
			++client.m_recvCount;
			msg->Done();
			return true;
		}

		if (messageSize > msg->m_responseCapacity)
		{
			const tchar* name = msg->m_sendWriter ? MessageToString(msg->GetServiceId(), msg->GetMessageType()).data : TC("BatchResponse"); // InitReceive slots have no send writer
			client.m_logger.Error(TC("Message size is %u but reader capacity is only %u (%s)"), messageSize, msg->m_responseCapacity, name);
			msg->m_error = 1;
			msg->Done();
			return false;
		}

		msg->m_responseSize = messageSize;

		outBodyContext = msg;
		outBodyData = (u8*)msg->m_response;
		outBodySize = messageSize;

		++client.m_recvCount;
		client.m_recvBytes += ReceiveHeaderSize + messageSize;


		return true;
	}

	bool NetworkClient::ReceiveResponseBody(void* context, bool recvError, u8* headerData, void* bodyContext, u8* bodyData, u32 bodySize)
	{
		auto& msg = *(NetworkMessage*)bodyContext;
		if (recvError)
		{
			// It could be that message already had done called and went out of scope when we get this since there can be tcp buffer with multiple messages in it
			auto& connection = *(Connection*)context;
			auto& client = connection.owner;
			bool found = false;
			SCOPED_WRITE_LOCK(client.m_activeMessagesLock, lock);
			for (auto m : client.m_activeMessages)
				found |= m == &msg;
			lock.Leave();
			if (!found)
			{
				u16 messageId = u16(headerData[0] << 8) | u16((*(u32*)(headerData + 1) & 0xff000000) >> 24);
				u32 messageSize = *(u32*)(headerData + 1) & 0x00FFFFFF;
				return client.m_logger.Warning(TC("NetworkClient got receive response body for message that does not exist (Id: %u, Size: %u)"), u32(messageId), messageSize);
			}
			msg.m_error = 2;
		}
		#if UBA_TRACK_NETWORK_TIMES
		if (msg.m_connection)
			msg.m_connection->lastBodyRecvTime = GetTime();
		#endif

		msg.Done();
		return true;
	}

	void NetworkClient::Disconnect(bool flushWork)
	{
		auto fg = MakeGuard([&]()
			{
				if (!flushWork)
					return;
				if (FlushWork(30*1000))
					return;
				m_logger.Error(TC("NetworkClient has waited 30 seconds for all work to finish... something is stuck"));
				PrintAllCallstacks(m_logger);
			});

		Vector<Connection*> connections;
		{
			SCOPED_WRITE_LOCK(m_connectionsLock, connectionsLock);
			if (m_isDisconnecting)
			{
				connectionsLock.Leave();
				m_disconnectFinished.IsSet();
				return;
			}

			m_isDisconnecting = true;
			for (auto& c : m_connections)
				connections.push_back(&c);
		}
		auto disconnected = MakeGuard([&]() { m_disconnectFinished.Set(); });

		// Stop starting handshakes before releasing their client-owned state.
		{
			SCOPED_FUTEX(m_listenersLock, lock);
			for (auto& listener : m_listeners)
				listener.backend->StopListen(listener.port);
			m_listeners.clear();
		}
		Handshakes handshakes;
		{
			SCOPED_FUTEX(m_handshakesLock, lock);
			handshakes = std::move(m_handshakes);
		}
		for (auto& handshake : handshakes)
			if (!handshake->done.IsSet(0))
				handshake->backend.Shutdown(handshake->backendConnection);
		for (auto& handshake : handshakes)
		{
			handshake->done.IsSet();
			if (handshake->error)
				handshake->backend.DeleteConnection(handshake->backendConnection);
		}
		handshakes.clear();

		// Do not hold m_connectionsLock while calling Shutdown: the backend may invoke
		// DisconnectCallback synchronously, and it needs to inspect the connection list.
		for (Connection* c : connections)
			if (c->connected)
				c->backend->Shutdown(c->backendConnection);

		for (Connection* c : connections)
			c->disconnectedEvent.IsSet(~0u);

		if (m_connectionCount != 0)
		{
			// I think this could happen if m_isDisconnecting is set while a connection is in progress.
			// it might early out in ConnectedCallback which will prevent connection->connected from being set to 1
			// which means that NetworkClient::OnDisconnected will not enter the code that decrement m_connectionCount
			m_logger.Info(TC("Should be zero connections here. %llu still active (was Disconnect called while a connect was being made?)"), m_connectionCount.load());

			SCOPED_READ_LOCK(m_onDisconnectedFunctionsLock, lock);
			for (auto& f : m_onDisconnectedFunctions)
				f();
		}

		{
			SCOPED_WRITE_LOCK(m_connectionsLock, lock2);
			for (auto& c : m_connections)
				c.backend->DeleteConnection(c.backendConnection);
			m_connections.clear();
			m_connectionsIt = m_connections.end();
		}
	}

	bool NetworkClient::StartListen(NetworkBackend& backend, u16 port, const tchar* ip)
	{
		SCOPED_FUTEX(m_listenersLock, lock);
		if (m_isDisconnecting)
			return false;
		if (!backend.StartListen(m_logger, port, ip, [&](void* connection, const sockaddr& remoteSockAddr)
			{
				return AcceptConnection(backend, connection);
			}))
			return false;
		m_listeners.push_back({&backend, port});
		return true;
	}

	bool NetworkClient::SetConnectionCount(u32 count)
	{
		StackBinaryWriter<64> writer;
		NetworkMessage msg(*this, SystemServiceId, SystemMessageType_SetConnectionCount, writer); // Connection count
		writer.WriteU32(count);
		return msg.Send();
	}

	bool NetworkClient::SendKeepAlive()
	{
		StackBinaryWriter<64> writer;
		NetworkMessage msg(*this, SystemServiceId, SystemMessageType_KeepAlive, writer);
		return msg.Send();
	}

	bool NetworkClient::FetchConfig(Config& config)
	{
		StackBinaryWriter<64> writer;
		NetworkMessage msg(*this, SystemServiceId, SystemMessageType_FetchConfig, writer);
		writer.WriteByte(0); // Need to have a body
		StackBinaryReader<SendMaxSize> reader;
		if (!msg.Send(reader))
			return false;
		u64 textLen = reader.Read7BitEncoded();
		return config.LoadFromText(m_logger, (const char*)reader.GetPositionData(), textLen);
	}

	bool NetworkClient::IsConnected(u32 waitTimeoutMs)
	{
		return m_isConnected.IsSet(waitTimeoutMs);
	}

	bool NetworkClient::IsOrWasConnected(u32 waitTimeoutMs)
	{
		return m_isOrWasConnected.IsSet(waitTimeoutMs);
	}

	bool NetworkClient::IsOrWasConnecting(u32 waitTimeoutMs)
	{
		return m_isOrWasConnecting.IsSet(waitTimeoutMs);
	}

	void NetworkClient::PrintSummary(Logger& logger)
	{
		SCOPED_READ_LOCK(m_connectionsLock, lock);
		u32 connectionsCount = u32(m_connections.size());
		lock.Leave();

		logger.Info(TC("  ----- Uba client stats summary ------"));
		logger.Info(TC("  SendTotal          %8u %9s"), m_sendTimer.count.load(), TimeToText(m_sendTimer.time).str);
		logger.Info(TC("     Bytes                    %9s"), BytesToText(m_sendBytes).str);
		logger.Info(TC("  RecvTotal          %8u %9s"), m_recvCount.load(), BytesToText(m_recvBytes).str);
		if (m_cryptoKey)
		{
			logger.Info(TC("  EncryptTotal       %8u %9s"), m_encryptTimer.count.load(), TimeToText(m_encryptTimer.time).str);
			logger.Info(TC("  DecryptTotal       %8u %9s"), m_decryptTimer.count.load(), TimeToText(m_decryptTimer.time).str);
		}
		logger.Info(TC("  MaxActiveMessages  %8u"), m_activeMessageIdMax);
		logger.Info(TC("  Connections        %8u"), connectionsCount);
		logger.Info(TC("  SendSize Set/Max  %9s %9s"), BytesToText(m_sendSize).str, BytesToText(SendMaxSize).str);
		logger.Info(TC(""));
	}

	void NetworkClient::ValidateNetwork(Logger& logger, bool full)
	{
		UnorderedMap<NetworkBackend*, Vector<void*>> backends;
		{
			LogStallScope lss(logger, LogEntryType_Info, 1, TC("  Connections lock took %s"));
			SCOPED_WRITE_LOCK(m_connectionsLock, lock);
			lss.Leave();

			u32 connectionIndex = 0;
			for (auto& c : m_connections)
			{
				if (full)
				{
					#if UBA_TRACK_NETWORK_TIMES
					logger.Info(TC("  Connection %u - LastSend %s, LastHeaderRecv: %s, LastBodyRecv: %s"), connectionIndex++, TimeToText(c.lastSendTime - m_startTime).str, TimeToText(c.lastHeaderRecvTime - m_startTime).str, TimeToText(c.lastBodyRecvTime - m_startTime).str);
					#else
					logger.Info(TC("  Connection %u"), connectionIndex++);
					#endif
				}
				backends[c.backend].push_back(c.backendConnection);
			}
		}

		{
			LogStallScope lss(logger, LogEntryType_Info, 1, TC("  ConnectionsIterator lock took %s"));
			SCOPED_FUTEX(m_connectionsItLock, lock);
		}

		if (full)
		{
			LogStallScope lss(logger, LogEntryType_Info, 1, TC("  ActiveMessages lock took %s"));
			SCOPED_WRITE_LOCK(m_activeMessagesLock, lock);
			lss.Leave();
			logger.Info(TC("  Active messages"));
			u64 now = GetTime();
			struct ActiveMessageSummary { u8 serviceId; u8 messageType; bool receiveOnly; u32 count; u64 longestWait; };
			Vector<ActiveMessageSummary> summaries;
			for (auto m : m_activeMessages)
				if (m)
				{
					u64 sendTime = 0;
					#if UBA_TRACK_NETWORK_TIMES
					sendTime = m->m_sendTime;
					#endif
					bool receiveOnly = !m->m_sendWriter; // InitReceive slots of a batch have no request of their own, so no service/type to decode
					auto serviceId = m->GetServiceId();
					auto messageType = m->GetMessageType();
					ActiveMessageSummary* summary = nullptr;
					for (auto& candidate : summaries)
						if (candidate.serviceId == serviceId && candidate.messageType == messageType && candidate.receiveOnly == receiveOnly)
						{
							summary = &candidate;
							break;
						}
					if (!summary)
					{
						summaries.push_back({serviceId, messageType, receiveOnly, 0, 0});
						summary = &summaries.back();
					}
					++summary->count;
					if (sendTime) // Zero when not sent yet or not tracked
						summary->longestWait = Max(summary->longestWait, now - sendTime);
				}
			for (const auto& summary : summaries)
			{
				const tchar* name = summary.receiveOnly ? TC("BatchResponse") : MessageToString(summary.serviceId, summary.messageType).data;
				logger.Info(TC("     %s x%u: %s"), name, summary.count, summary.longestWait ? TimeToText(summary.longestWait).str : TC("unknown"));
			}
		}

		for (auto& kv : backends)
			kv.first->Validate(logger, kv.second, full);
	}

	void NetworkClient::RegisterOnConnected(const OnConnectedFunction& function)
	{
		SCOPED_FUTEX(m_onConnectedFunctionsLock, lock);
		m_onConnectedFunctions.push_back(function);
		if (!m_isConnected.IsSet(0))
			return;
		lock.Leave();
		function();
	}

	void NetworkClient::RegisterOnDisconnected(const OnDisconnectedFunction& function)
	{
		SCOPED_WRITE_LOCK(m_onDisconnectedFunctionsLock, lock);
		m_onDisconnectedFunctions.push_back(function);
	}

	void NetworkClient::RegisterOnVersionMismatch(OnVersionMismatchFunction&& function)
	{
		m_versionMismatchFunction = std::move(function);
	}

	void NetworkClient::InvokeVersionMismatch(const CasKey& exeKey, const CasKey& dllKey)
	{
		if (m_versionMismatchFunction)
			m_versionMismatchFunction(exeKey, dllKey);
	}


	u64 NetworkClient::GetMessageHeaderSize()
	{
		return SendHeaderSize;
	}

	u64 NetworkClient::GetMessageReceiveHeaderSize()
	{
		return ReceiveHeaderSize;
	}

	u64 NetworkClient::GetMessageMaxSize()
	{
		return m_sendSize;
	}

	NetworkBackend* NetworkClient::GetFirstConnectionBackend()
	{
		SCOPED_READ_LOCK(m_connectionsLock, connectionLock);
		if (m_connections.empty())
			return nullptr;
		return m_connections.front().backend;
	}

	void NetworkClient::TraverseConnections(const Function<void(NetworkBackend&, void*)>& func)
	{
		SCOPED_WRITE_LOCK(m_connectionsLock, lock);
		for (auto& c : m_connections)
			func(*c.backend, c.backendConnection);
	}

	static const tchar* ToDisconnectReason(u32 reason)
	{
		switch (reason)
		{
		case 1: return TC("backend disconnect");
		case 4: return TC("response wait timed out");
		case 5: return TC("response decrypt failed");
		case 8: return TC("request encrypt failed");
		case 9: return TC("send failed");
		case 10: return TC("connection lost during send");
		case 13: return TC("event creation failed");
		default: return TC("unknown");
		}
	}

	void NetworkClient::OnDisconnected(Connection& connection, u32 reason)
	{
		bool disconnectRemaining = false;
		if (connection.connected.exchange(0) == 1)
		{
			m_logger.Detail(TC("Disconnected from server... (0x%p) (%u: %s)"), connection.backendConnection, reason, ToDisconnectReason(reason));

			connection.backend->Shutdown(connection.backendConnection);
			const bool connectionFailure = !m_isDisconnecting && !m_connectionFailure.exchange(true);

			if (m_connectionCount.fetch_sub(1) == 1)
			{
				m_isConnected.Reset();
				SCOPED_READ_LOCK(m_onDisconnectedFunctionsLock, lock);
				for (auto& f : m_onDisconnectedFunctions)
					f();
			}
			else if (connectionFailure)
			{
				// Connections make up one logical session. Once one is gone, requests on the
				// others cannot recover safely; close them so their active messages complete
				// immediately instead of waiting for independent receive timeouts.
				disconnectRemaining = true;
			}
		}

		SCOPED_WRITE_LOCK(m_activeMessagesLock, lock);
		for (auto m : m_activeMessages)
		{
			if (m && m->m_connection == &connection)
			{
				m->m_error = 3;
				// The recv thread is writing this message's response body into the caller's buffer right now;
				// it always reaches its body callback after the shutdown above and calls Done there. Doing it
				// here would return the caller (freeing the buffer) while the recv thread still writes into it
				if (m->m_bodyRecvInFlight)
					continue;
				m->Done(false);
			}
		}
		lock.Leave();

		if (disconnectRemaining)
		{
			Vector<Connection*> connections;
			{
				SCOPED_READ_LOCK(m_connectionsLock, connectionsLock);
				connections.reserve(m_connections.size());
				for (auto& other : m_connections)
					if (&other != &connection && other.connected)
						connections.push_back(&other);
			}
			// Do not hold m_connectionsLock while calling Shutdown: its disconnect callback
			// re-enters OnDisconnected for the peer connection.
			for (Connection* other : connections)
				other->backend->Shutdown(other->backendConnection);
		}
	}

	NetworkClient::Connection* NetworkClient::SelectConnection(MessagePriority priority, u32& outError)
	{
		SCOPED_READ_LOCK(m_connectionsLock, connectionLock);
		SCOPED_FUTEX(m_connectionsItLock, connectionItLock);
		if (m_connectionsIt == m_connections.end())
		{
			if (m_isDisconnecting)
				outError = 11;
			else if (!m_connections.empty())
				outError = 12; // should never happen
			else
				outError = 6;
			return nullptr;
		}

		// Skip connections that has disconnected
		Connection* connectionPtr = nullptr;

		if (m_useMessagePriority)
		{
			Connection* firstConnectionPtr = &m_connections.front();
			if (priority == HasPriority && firstConnectionPtr->connected)
			{
				connectionPtr = firstConnectionPtr;
			}
			else
			{
				connectionPtr = &*m_connectionsIt;
				u32 loopCount = u32(m_connections.size()) - 1;
				while (loopCount--)
				{
					++m_connectionsIt;
					if (m_connectionsIt == m_connections.end())
					{
						m_connectionsIt = m_connections.begin();
						++m_connectionsIt;
					}
					if (connectionPtr->connected)
						break;
					connectionPtr = &*m_connectionsIt;
				}
			}
		}
		else
		{
			connectionPtr = &*m_connectionsIt;
			Connection* connectionPtrStart = connectionPtr;
			while (true)
			{
				++m_connectionsIt;
				if (m_connectionsIt == m_connections.end())
					m_connectionsIt = m_connections.begin();
				if (connectionPtr->connected)
					break;
				connectionPtr = &*m_connectionsIt;
				if (connectionPtr == connectionPtrStart)
					break;
			}
		}
		return connectionPtr;
	}

	u16 NetworkClient::AllocMessageIdNoLock(NetworkMessage& message, bool& outSaturated)
	{
		outSaturated = false;
		u16 messageId;
		if (m_availableMessageIds.empty())
		{
			if (m_activeMessageIdMax == 65534)
			{
				outSaturated = true;
				return 0;
			}
			messageId = m_activeMessageIdMax++;
			if (m_activeMessages.size() < m_activeMessageIdMax)
				m_activeMessages.resize(size_t(m_activeMessageIdMax) + 1024);
		}
		else
		{
			messageId = m_availableMessageIds.back();
			m_availableMessageIds.pop_back();
		}
		UBA_ASSERT(!m_activeMessages[messageId]);
		m_activeMessages[messageId] = &message;
		message.m_id = messageId;
		return messageId;
	}

	bool NetworkClient::SealAndSend(NetworkMessage& message, Connection& connection, u16 messageId)
	{
		BinaryWriter& writer = *message.m_sendWriter;
		u32 sendSize = u32(writer.GetPosition());
		u8* data = writer.GetData();
		data[1] = messageId >> 8;
		u32 dataSize = sendSize - 6;
		UBA_ASSERTF(dataSize || data[0] == 1, TC("NetworkMessage must have data size of at least 1."));
		*(u32*)(data + 2) = dataSize | u32(messageId) << 24;

		u32 bodySize = sendSize - SendHeaderSize;
		if (m_cryptoKey && bodySize)
		{
			TimerScope ts(m_encryptTimer);
			Guid iv = connection.cryptoIV;
			if (!Crypto::Encrypt(m_logger, m_cryptoKey, data + SendHeaderSize, bodySize, iv))
			{
				message.m_error = 8;
				OnDisconnected(connection, 8);
				return false;
			}
		}

		m_sendBytes += sendSize;

		{
			TimerScope ts(m_sendTimer);
			#if UBA_TRACK_NETWORK_TIMES
			connection.lastSendTime = ts.start;
			message.m_sendTime = ts.start;
			#endif
			if (!connection.backend->Send(m_logger, connection.backendConnection, data, sendSize, message.m_sendContext, TC("Message")))
			{
				message.m_error = 9;
				OnDisconnected(connection, 9);
				return false;
			}
		}

		// Theory for long timeouts waiting for gotResponse..
		// There could have been a disconnect that happened just before the message above was added to m_activeMessages (thus calling Done on all active messages)
		// But still backend Send succeeded on same socket... this would mean that gotResponse is never set and we get the timeout
		// We need to explicitly check here so we are still connected and if not, call OnDisconnected
		if (!connection.connected)
		{
			message.m_error = 9;
			OnDisconnected(connection, 10);
			return false;
		}
		return true;
	}

	bool NetworkClient::SendBatch(NetworkMessage& message, NetworkMessage** responseMessages, u32 responseMessageCount)
	{
		u32 selectError = 0;
		Connection* connectionPtr = SelectConnection(message.m_priority, selectError);
		if (!connectionPtr)
		{
			message.m_error = selectError;
			for (u32 i = 0; i != responseMessageCount; ++i)
			{
				auto& rm = *responseMessages[i];
				rm.m_error = selectError;
				rm.m_doneFunc(true, rm.m_doneUserData);
			}
			return false;
		}
		Connection& connection = *connectionPtr;

		BinaryWriter& writer = *message.m_sendWriter;
		UBA_ASSERT(writer.GetCapacityLeft() >= responseMessageCount * 2u);

		{
			LOG_STALL_SCOPE(m_logger, 5, TC("Took more than %s to get batch message ids"));
			SCOPED_WRITE_LOCK(m_activeMessagesLock, lock);
			for (u32 i = 0; i != responseMessageCount;)
			{
				auto& rm = *responseMessages[i];
				if (m_availableMessageIds.empty() && !connection.connected)
				{
					// Registered messages are completed here; unregistered ones never got an id so Done would not fire their callback
					for (u32 j = 0; j != responseMessageCount; ++j)
					{
						auto& fm = *responseMessages[j];
						fm.m_error = 7;
						if (fm.m_id)
							fm.Done(false);
						else
							fm.m_doneFunc(true, fm.m_doneUserData);
					}
					message.m_error = 7;
					return false;
				}
				bool saturated;
				u16 id = AllocMessageIdNoLock(rm, saturated);
				if (saturated)
				{
					lock.Leave();
					m_logger.Info(TC("Reached max limit of active message ids (65534). Waiting 1 second"));
					Sleep(100u + u32(rand()) % 900u);
					lock.Enter();
					continue;
				}
				rm.m_connection = &connection;
				rm.m_cryptoIV = connection.cryptoIV;
				rm.m_sendContext.flags = NetworkBackend::SendFlags_ExternalWait;
				#if UBA_TRACK_NETWORK_TIMES
				rm.m_sendTime = GetTime(); // Waits from here like the batch request itself, so Validate can show its age
				#endif
				if (i)
					writer.WriteU16(id);
				++i;
			}
		}

		// The message is sealed with the FIRST response message's id, so its normal response (including error
		// responses on handler failure) completes responseMessages[0]; the payload ids cover the rest.
		// On failure OnDisconnected has already completed the registered response messages with an error
		return SealAndSend(message, connection, responseMessages[0]->m_id);
	}

	bool NetworkClient::Send(NetworkMessage& message, void* response, u32 responseCapacity, bool async)
	{
		u32 selectError = 0;
		Connection* connectionPtr = SelectConnection(message.m_priority, selectError);
		if (!connectionPtr)
		{
			message.m_error = selectError;
			if (async)
				message.m_doneFunc(true, message.m_doneUserData); // Message has no id so Done() would not call it
			return false;
		}
		Connection& connection = *connectionPtr;

		message.m_response = response;
		message.m_responseCapacity = responseCapacity;
		message.m_connection = &connection;
		message.m_cryptoIV = connection.cryptoIV;

		u16 messageId = 0;
		EventSlim gotResponse;


		if (response)
		{
			if (!async)
			{
				if (!gotResponse.Create(EventResetType_Manual))
				{
					m_logger.Error(TC("Failed to create event, this should not happen?!?"));
					message.m_error = 13;
					OnDisconnected(connection, 13);
					return false;
				}
			}

			LOG_STALL_SCOPE(m_logger, 5, TC("Took more than %s to get message id"));

			while (true)
			{
				SCOPED_WRITE_LOCK(m_activeMessagesLock, lock);
				if (m_availableMessageIds.empty() && !connection.connected)
				{
					message.m_error = 7;
					if (async)
						message.m_doneFunc(true, message.m_doneUserData); // Message has no id so Done() would not call it
					return false;
				}
				bool saturated;
				messageId = AllocMessageIdNoLock(message, saturated);
				if (!saturated)
				{
					message.m_sendContext.flags = NetworkBackend::SendFlags_ExternalWait;
					if (!async)
					{
						UBA_ASSERT(!message.m_doneFunc);
						message.m_doneUserData = &gotResponse;
						message.m_doneFunc = [](bool error, void* userData) { ((EventSlim*)userData)->Set(); };
					}
					break;
				}
				lock.Leave();
				m_logger.Info(TC("Reached max limit of active message ids (65534). Waiting 1 second"));
				Sleep(100u + u32(rand()) % 900u);
			}
		}

		UBA_ASSERT(messageId < 65535);

		if (!SealAndSend(message, connection, messageId))
			return false;

		if (async)
			return true;

		if (response)
		{
			u64 waitStart = GetTime();
			u32 timeoutMs = 10 * 60 * 1000;
			if (!gotResponse.IsSet(timeoutMs))
			{
				m_logger.Logf(IoStallLogType(LogEntryType_Warning), TC("Timed out after %s waiting for message response from server. (%s)%s"), TimeToText(GetTime() - waitStart, true).str, MessageToString(message.GetServiceId(), message.GetMessageType()).data, IoStallLogSuffix());
				message.m_error = 4;
				OnDisconnected(connection, 4);
			}
			else if (m_cryptoKey && !message.m_error && message.m_responseSize)
			{
				TimerScope ts(m_decryptTimer);
				Guid iv = connection.cryptoIV;
				if (!Crypto::Decrypt(m_logger, m_cryptoKey, (u8*)message.m_response, message.m_responseSize, iv))
				{
					message.m_error = 5;
					OnDisconnected(connection, 5);
				}
			}
		}
		return !message.m_error;
	}

	const tchar* NetworkClient::SetGetPrefix(const tchar* originalPrefix)
	{
		CreateGuid(m_uid);
		StringBuffer<512> b;
		b.Appendf(TC("%s (%s)"), originalPrefix, GuidToString(m_uid).str);
		m_prefix = b.data;
		return m_prefix.c_str();
	}

	NetworkMessage::NetworkMessage(NetworkClient& client, u8 serviceId, u8 messageType, BinaryWriter& sendWriter, MessagePriority priority)
	{
		Init(client, serviceId, messageType, sendWriter, priority);
	}

	NetworkMessage::~NetworkMessage()
	{
		UBA_ASSERT(!m_id);
	}

	void NetworkMessage::Init(NetworkClient& client, u8 serviceId, u8 messageType, BinaryWriter& sendWriter, MessagePriority priority)
	{
		m_client = &client;
		m_sendWriter = &sendWriter;
		m_priority = priority;

		// Header (SendHeaderSize):
		// 1 byte    - 2 bits for serviceid, 6 bits for messagetype
		// 2 byte    - message id
		// 3 byte    - message size
		UBA_ASSERT(sendWriter.GetPosition() == 0);
		UBA_ASSERT((serviceId & 0b11) == serviceId);
		UBA_ASSERT((messageType & 0b111111) == messageType);
		u8* data = sendWriter.AllocWrite(SendHeaderSize);
		data[0] = u8(serviceId << 6) | messageType;
	}

	void NetworkMessage::InitReceive(NetworkClient& client, BinaryReader& response, DoneFunc* func, void* userData)
	{
		UBA_ASSERT(!m_id && !m_doneFunc);
		m_client = &client;
		m_doneFunc = func;
		m_doneUserData = userData;
		m_response = (u8*)response.GetPositionData();
		m_responseCapacity = u32(response.GetLeft());
	}

	bool NetworkMessage::Send()
	{
		return m_client->Send(*this, nullptr, 0, false);
	}

	bool NetworkMessage::Send(Timer& outTimer)
	{
		TimerScope ts(outTimer);
		return Send();
	}

	bool NetworkMessage::SendBatch(NetworkMessage** responseMessages, u32 responseMessageCount)
	{
		return m_client->SendBatch(*this, responseMessages, responseMessageCount);
	}

	bool NetworkMessage::Send(BinaryReader& response)
	{
		if (!m_client->Send(*this, (u8*)response.GetPositionData(), u32(response.GetLeft()), false))
			return false;
		response.SetSize(response.GetPosition() + m_responseSize);
		return true;
	}

	bool NetworkMessage::Send(BinaryReader& response, Timer& outTimer)
	{
		TimerScope ts(outTimer);
		return Send(response);
	}

	bool NetworkMessage::SendAsync(BinaryReader& response, DoneFunc* func, void* userData)
	{
		UBA_ASSERT(!m_doneFunc);
		m_doneFunc = func;
		m_doneUserData = userData;
		return m_client->Send(*this, (u8*)response.GetPositionData(), u32(response.GetLeft()), true);
	}

	bool NetworkMessage::ProcessAsyncResults(BinaryReader& response)
	{
		if (m_error)
			return false;

		if (m_client->m_cryptoKey)
		{
			UBA_ASSERT(!response.GetPosition());
			TimerScope ts(m_client->m_decryptTimer);
			if (!Crypto::Decrypt(m_client->m_logger, m_client->m_cryptoKey, (u8*)m_response, m_responseSize, m_cryptoIV))
			{
				m_error = 10;
				return false;
			}
		}
		response.SetSize(response.GetPosition() + m_responseSize);
		return true;
	}

	u8 NetworkMessage::GetServiceId()
	{
		return m_sendWriter ? m_sendWriter->GetData()[0] >> 6 : 0;
	}

	u8 NetworkMessage::GetMessageType()
	{
		return m_sendWriter ? m_sendWriter->GetData()[0] & 63 : 0;
	}

	void NetworkMessage::Done(bool shouldLock)
	{
		bool hasId = false;
		auto returnId = [&]()
			{
				m_bodyRecvInFlight = false;
				if (m_id)
				{
					m_client->m_availableMessageIds.push_back(m_id);
					m_client->m_activeMessages[m_id] = nullptr;
					m_id = 0;
					hasId = true;
				}
			};

		if (shouldLock)
		{
			SCOPED_WRITE_LOCK(m_client->m_activeMessagesLock, lock);
			returnId();
		}
		else
		{
			returnId();
		}
		if (hasId)
			m_doneFunc(m_error != 0, m_doneUserData);
	}
}
