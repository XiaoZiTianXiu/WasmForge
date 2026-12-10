// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaCrypto.h"
#include "UbaEvent.h"
#include "UbaTimer.h"
#include "UbaNetworkBackend.h"
#include "UbaLogger.h"
#include "UbaTcpSocketInfo.h"
#include "UbaThread.h"
#include "UbaUnorderedMap.h"
#include "UbaWorkManager.h"

#define UBA_STALL_DIAGNOSTICS 0 // samples what busy workers are doing when messages stall waiting for a worker; whole feature compiles out at 0

namespace uba
{
	class Config;
	class Trace;
	struct BinaryReader;
	struct BinaryWriter;
	struct Bottleneck;

	struct ConnectionInfo
	{
		const Guid& GetUid() const;
		u32 GetId() const;
		bool GetName(StringBufferBase& out) const;
		u64 GetCryptoUserData() const;
		bool ShouldDisconnect() const;

		void SetStorageVersion(u32 version) const;
		u32 GetStorageVersion() const;

		void* internalData = nullptr;
	};

	struct NetworkServerCreateInfo
	{
		NetworkServerCreateInfo(LogWriter& w = g_consoleLogWriter) : logWriter(w) {}

		void Apply(Config& config, const tchar* tableName = TC("NetworkServer"));

		LogWriter& logWriter;
		u32 workerCount = 0; // Zero means it will use the number of logical cores as worker count
		u32 sendSize = SendDefaultSize;
		u32 receiveTimeoutSeconds = DefaultNetworkReceiveTimeoutSeconds;
		bool logConnections = true;
		bool useKeepAlive = false;
		bool useMessagePriority = false;
		bool useThreadedSend = false;
		u64 threadedSendHandoffMaxBytes = 0; // >0 (needs useThreadedSend): sends copy + return at enqueue, capped per connection - workers stop being pinned for the wire drain of large responses
		u64 threadedSendHandoffMaxTotalBytes = 0; // caps the sum of all connections' handoff queues; lets the per-connection cap be large enough to absorb bursts while total memory stays bounded. 0 = unlimited

		u32 recvBufferSize = 0;
		u32 sendBufferSize = 0;
	};

	struct MessageInfo
	{
		u32 connectionId;
		u16 messageId;
		u8 type;
	};

	class NetworkServer : public WorkManager
	{
	public:
		NetworkServer(bool& outCtorSuccess, const NetworkServerCreateInfo& info = {}, const tchar* name = TC("UbaServer"));
		virtual ~NetworkServer();

		bool StartListen(NetworkBackend& backend, u16 port = DefaultPort, const tchar* ip = TC("0.0.0.0"), bool requiresCrypto = false); // Start listen for new connections/clients
		void DisallowNewClients();	// Disallow new clients to connect but old clients can still create more connections
		void DisconnectClients();	// Disconnect all active connections
		void ShutdownActiveConnections(); // Signal each currently-active connection to disconnect (backend.Shutdown — sets shutdownCalled + wakes recv/send polls). Connections tear down via the normal recv-exit path; m_workersEnabled / m_allClientsDisconnected are NOT touched, so the server stays usable. Used by CacheServer maintenance to drain stuck clients without DisconnectClients' shutdown semantics.

		bool RegisterCryptoKey(const u8* cryptoKey128, u64 expirationTime = ~u64(0), u64 cryptoUserData = 0);
		void SetClientsConfig(const Config& config);
		void SetTrace(Trace* trace);

		bool AddClient(NetworkBackend& backend, const tchar* ip, u16 port = DefaultPort, const u8* cryptoKey128 = nullptr); // Adds a client that server will create one or more connections to (note this will return before we know if it was a success or not)
		bool HasConnectInProgress();

		void PrintSummary(Logger& logger);

		using TypeToNameFunction = StringView(u8 type);
		using WorkerFunction = Function<bool(const ConnectionInfo& connectionInfo, const WorkContext& workContext, MessageInfo& messageInfo, BinaryReader& reader, BinaryWriter& writer)>;
		void RegisterService(u8 serviceId, const WorkerFunction& function, TypeToNameFunction* typeToNameFunc = nullptr);
		void UnregisterService(u8 serviceId);

		using OnConnectionFunction = Function<bool(const Guid& clientUid, u32 clientId)>;
		void RegisterOnClientConnected(u8 id, const OnConnectionFunction& func);
		void UnregisterOnClientConnected(u8 id);

		using OnDisconnectFunction = Function<void(const Guid& clientUid, u32 clientId)>;
		void RegisterOnClientDisconnected(u8 id, const OnDisconnectFunction& func);
		void UnregisterOnClientDisconnected(u8 id);

		//using OnConnectionFunction = Function<void(const Guid& clientUid)>;
		//void RegisterOnConnection(u8 id, const OnConnectionFunction& func);
		//void UnregisterOnConnection(u8 id);

		virtual void AddWork(WorkFunction&& work, u32 count, const tchar* desc, const Color& color = ColorWork, WorkPriority priority = WorkPriority_Normal, Bottleneck* bottleneck = nullptr) override final;
		virtual void DoWork(u32 count = 1) override final;
		virtual u32 GetWorkerCount() override final;
		virtual bool FlushWork(u32 timeoutMs = 0) override final;

		struct ClientStats
		{
			u64 send = 0;
			u64 recv = 0;
			u32 connectionCount = 0;
			u32 peakConnectionCount = 0;
			TString disconnectReason; // root cause if server dropped the client (empty = client closed normally)
			u64 sendQueueBytes = 0; // bytes queued in the client's threaded-send handoff queues (only filled with includeTcpInfo)
			u64 sendQueuePeakBytes = 0; // worst single-connection handoff queue peak over the client's lifetime (live connections only with includeTcpInfo)
			TcpSocketInfo tcpInfo; // aggregated over the client's connections (stall times/retrans summed, rtt/windows worst-case)
		};

		MutableLogger& GetLogger();
		u64 GetTotalSentBytes();
		u64 GetTotalRecvBytes();
		Timer& GetTotalSentTimer();
		u32 GetClientCount();
		u32 GetActiveClientCount();
		u32 GetConnectionCount();
		void GetClientStats(ClientStats& out, u32 clientId, bool includeTcpInfo = false); // includeTcpInfo does one getsockopt per connection the client holds
		bool IsConnectedSlow(u32 clientId);
		bool DisconnectClient(u32 clientId, const tchar* reason = TC("Disconnected by server")); // returns true first call per client (reason was set); repeat calls return false
		void SetClientDisconnectReason(u32 clientId, const tchar* reason); // literals only; first set wins
		void SetClientName(u32 clientId, const tchar* name); // client-provided hint; set once at connect, stamped into warnings so they stay attributable after the client is gone
		u64 GetMessageCount() { return m_messageCount; }
		
		#if UBA_STALL_DIAGNOSTICS
		static const tchar* SetCurrentThreadWork(const tchar* desc); // tags the calling server worker for stall sampling (static literals only); returns previous tag - restore it when done. No-op on non-worker threads
		void EnableStallDiagnostics(u64 durationMs); // sample what busy workers are doing when messages stall waiting for a worker; keep calling to extend the window
		void TraverseStallWork(const Function<void(const tchar* desc, u64 count)>& func); // visits accumulated stall samples per work description
		u64 GetStallSampleCount() { return m_stallSampleCount; }
		#endif
		
		u64 GetWorkerStallCount() { return m_workerStallCount; }
		u32 GetWorkerStallDepth() { return m_workerStallDepth; }
		u32 GetWorkerStallDepthPeak() { return m_workerStallDepthPeak; }
		u64 GetMessageErrorCount() { return m_messageErrorCount; }
		u64 GetTimeoutCount() { return m_timeoutCount; }
		u64 GetCryptoMismatchCount() { return m_cryptoMismatchCount; }
		u32 GetPeakConnectionCount() { return m_maxActiveConnections; }
		void ResetTotalStats();

		#if UBA_FIND_MEM_LEAK
		struct MemoryLeakStats
		{
			u32 workerCount = 0;
			u32 activeWorkerCount = 0;
			u32 availableWorkerCount = 0;
			u64 workerWriteBufferBytes = 0;
			u64 workerMessageBufferCapacityBytes = 0;
			u64 collectGeneration = 0;
			u32 collectRequestedWorkers = 0;
			u32 collectCompletedWorkers = 0;
			u64 collectStartTime = 0;
			u64 collectDuration = 0;
			NetworkBackend::MemoryLeakStats backend;
		};
		u64 RequestMemoryLeakCollection();
		void GetMemoryLeakStats(MemoryLeakStats& out);
		#endif

		bool DoAdditionalWork();

		bool SendResponse(const MessageInfo& info, const u8* body, u32 bodySize);
		bool SendResponse(const ConnectionInfo& connectionInfo, u16 messageId, const u8* body, u32 bodySize); // lock-free variant for handlers answering reserved batch ids; the executing handler pins the connection
		bool SendKeepAlive();

		void RemoveDisconnectedConnections();

		class Worker;
	private:
		struct WorkerContext;
		class Connection;
		friend ConnectionInfo;

		void RemoveDisconnectedConnectionsNoLock(List<Connection>& outRemoved);
		void DestroyRemovedConnections(List<Connection>& removed);

		bool SendResponse(Connection& connection, u16 messageId, const u8* body, u32 bodySize);
		Worker* PopWorker();
		Worker* PopWorkerNoLock();
		void PushWorker(Worker* worker);
		void PushWorkerNoLock(Worker* worker);
		void PopWorkersNoLock(u32 count);
		void FlushWorkers();
		
		#if UBA_STALL_DIAGNOSTICS
		void SampleStallWork();
		#endif

		bool HandleSystemMessage(const ConnectionInfo& connectionInfo, u8 messageType, BinaryReader& reader, BinaryWriter& writer);
		bool AddConnection(NetworkBackend& backend, void* backendConnection, const sockaddr& remoteSocketAddr, bool requiresCrypto, CryptoKey cryptoKey);

		MutableLogger m_logger;

		struct CryptoEntry
		{
			CryptoKey key;
			u64 expirationTime;
			u64 userData;
		};
		Futex m_cryptoKeysLock;
		List<CryptoEntry> m_cryptoKeys;

		Guid m_uid;
		bool m_allowNewClients = true;

		struct WorkerRec { WorkerFunction func; TypeToNameFunction* toString = nullptr; };
		static constexpr u32 MaxServiceCount = 4; // serviceId is 2 bits on the wire
		static constexpr u32 MaxMessageTypeCount = 64; // messageType is 6 bits on the wire
		WorkerRec m_workerFunctions[MaxServiceCount];
		OnConnectionFunction m_onConnectionFunction;
		
		struct OnDisconnectEntry { u8 id; OnDisconnectFunction function; };
		ReaderWriterLock m_onDisconnectFunctionsLock;
		List<OnDisconnectEntry> m_onDisconnectFunctions;

		u32 m_maxWorkerCount = 0;

		WorkQueue m_additionalWorkQueue;

		Futex m_availableWorkersLock;
		Worker* m_firstAvailableWorker = nullptr;
		Worker* m_firstActiveWorker = nullptr;

		struct PopWorkerRequest
		{
			EventSlim ev;
			PopWorkerRequest* next = nullptr;
			Worker* worker = nullptr;
		};
		PopWorkerRequest* m_firstRequest = nullptr;
		PopWorkerRequest* m_lastRequest = nullptr;

		u32 m_sendSize = 0;
		u32 m_receiveTimeoutMs = 0;
		u32 m_createdWorkerCount = 0;
		u32 m_maxCreatedWorkerCount = 0;
		u32 m_recvBufferSize;
		u32 m_sendBufferSize;
		bool m_workersEnabled = true;
		bool m_logConnections = true;
		bool m_useKeepAlive = false;
		bool m_useMessagePriority = false;
		bool m_useThreadedSend = false;
		bool m_logPopWorkerTimeout = true;
		u64 m_threadedSendHandoffMaxBytes = 0;
		u64 m_threadedSendHandoffMaxTotalBytes = 0;
		bool m_allClientsDisconnected = false;

		#if UBA_FIND_MEM_LEAK
		Atomic<u64> m_memoryLeakCollectGeneration = 0;
		Atomic<u32> m_memoryLeakCollectRequestedWorkers = 0;
		Atomic<u32> m_memoryLeakCollectCompletedWorkers = 0;
		Atomic<u64> m_memoryLeakCollectStartTime = 0;
		Atomic<u64> m_memoryLeakCollectDuration = 0;
		#endif

		Futex m_addConnectionsLock;
		List<Thread> m_addConnections;

		ReaderWriterLock m_connectionsLock;
		List<Connection> m_connections;
		u32 m_connectionIdCounter = 1;
		u32 m_maxActiveConnections = 0;

		Vector<char> m_clientsConfig;

		struct Client;
		ReaderWriterLock m_clientsLock;
		UnorderedMap<u32, Client> m_clients;
		u32 m_clientCounter = 0;

		Timer m_sendTimer;
		Timer m_encryptTimer;
		Timer m_decryptTimer;
		Atomic<u64> m_sendBytes = 0;
		Atomic<u64> m_recvBytes = 0;
		Atomic<u64> m_messageCount = 0; // all messages handled by workers
		Atomic<u64> m_workerStallCount = 0; // times PopWorker had to wait for a free worker
		Atomic<u32> m_workerStallDepth = 0; // messages currently waiting for a free worker; stays high if workers are hung
		Atomic<u32> m_workerStallDepthPeak = 0;
		Atomic<u64> m_workerStallTimeTotal = 0; // summed wait time across all stalls; divided by the count this gives the average wait
		Atomic<u64> m_workerStallTimePeak = 0; // longest single wait. A wait long enough to hold a connection's receive window shut risks the peer's TCP_USER_TIMEOUT

		#if UBA_STALL_DIAGNOSTICS
		Atomic<u64> m_stallDiagnosticsDeadline = 0; // stall sampling active until this time; 0 = off (single relaxed load on the stall path)
		Atomic<u64> m_lastStallSampleTime = 0;
		Atomic<u64> m_stallSampleCount = 0;
		Futex m_stallWorkLock;
		UnorderedMap<const tchar*, u64> m_stallWork; // static literal -> times seen on a busy worker at a stall sample
		#endif

		Atomic<u64> m_messageErrorCount = 0; // failed/refused message handling incl crypto failures
		Atomic<u64> m_timeoutCount = 0; // connections dropped by recv/keepalive timeout
		Atomic<u64> m_cryptoMismatchCount = 0; // connections refused at handshake due to wrong/unregistered crypto key
		Atomic<u32> m_recvCount = 0;

		Trace* m_trace = nullptr;

		NetworkServer(const NetworkServer&) = delete;
		void operator=(const NetworkServer&) = delete;
	};

	// Scoped stall-sampling tag. Sprinkle over regions where a worker can block (locks, sends, page-faulting
	// copies, disk io) - the stall breakdown table on the cache web page shows which region holds the workers.
	// Compiles out entirely at UBA_STALL_DIAGNOSTICS 0, so tags can be left in place
	#if UBA_STALL_DIAGNOSTICS
	struct CurrentThreadWorkScope
	{
		CurrentThreadWorkScope(const tchar* desc) : prev(NetworkServer::SetCurrentThreadWork(desc)) {}
		~CurrentThreadWorkScope() { NetworkServer::SetCurrentThreadWork(prev); }
		const tchar* prev;
	};
	#define UBA_STALL_PASTE_INNER(a, b) a##b
	#define UBA_STALL_PASTE(a, b) UBA_STALL_PASTE_INNER(a, b)
	#define UBA_SET_CURRENT_THREAD_WORK(desc) uba::CurrentThreadWorkScope UBA_STALL_PASTE(ubaCtws, __LINE__)(TC(desc))
	#else
	#define UBA_SET_CURRENT_THREAD_WORK(desc) do {} while(0)
	#endif
}
