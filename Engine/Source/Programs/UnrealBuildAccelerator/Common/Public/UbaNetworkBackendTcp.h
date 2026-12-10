// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaList.h"
#include "UbaLogger.h"
#include "UbaNetworkBackend.h"
#include "UbaThread.h"

namespace uba
{
	class Config;

	////////////////////////////////////////////////////////////////////////////////////////////////////

	struct NetworkBackendTcpCreateInfo
	{
		NetworkBackendTcpCreateInfo(LogWriter& w = g_consoleLogWriter) : logWriter(w) {}
		LogWriter& logWriter;
		u32 statusUpdateSeconds = 0; // Zero means never
		bool disableNagle = true;
		bool useOverlappedSend = true;
		u32 iocpWorkerCount = 0; // Iocp is turned off by default
		bool forceBlockingSockets = false; // Windows only, for tests. The socket mode arm64 Wine helpers use

		u32 recvBufferSize = 0; // 0 means default
		u32 sendBufferSize = 0; // 0 means default

		void Apply(const Config& config, const tchar* tableName = TC("NetworkBackendTcp"));
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////

	class NetworkBackendTcp final : public NetworkBackend
	{
	public:
		NetworkBackendTcp(const NetworkBackendTcpCreateInfo& info, const tchar* prefix = TC("NetworkBackendTcp"));
		virtual ~NetworkBackendTcp();
		virtual void Shutdown(void* connection) override;
		virtual bool Send(Logger& logger, void* connection, const void* data, u32 dataSize, SendContext& sendContext, const tchar* sendHint) override;
		virtual void SetRecvCallbacks(void* connection, void* context, u32 headerSize, RecvHeaderCallback* h, RecvBodyCallback* b, const tchar* recvHint) override;
		virtual void SetRecvTimeout(void* connection, u32 timeoutMs, void* context, RecvTimeoutCallback* callback) override;
		virtual void SetThreadedSend(void* connection) override;
		virtual void SetSendHandoff(void* connection, u64 maxQueuedBytes) override;
		virtual void WaitSendQueueBelow(void* connection, u64 bytes) override;
		virtual void SetSendHandoffTotalLimit(u64 bytes) override;
		virtual u64 GetSendQueueBytes(void* connection, u64& outPeakBytes) override;
		#if UBA_FIND_MEM_LEAK
		virtual void GetMemoryLeakStats(MemoryLeakStats& out) override;
		#endif
		virtual void SetDisconnectCallback(void* connection, void* context, DisconnectCallback* callback) override;
		virtual void SetAllowLessThanBodySize(void* connection, bool allow) override;
		virtual void SetAutoDelete(void* connection) override;
		virtual void SetPriority(void* connection) override;

		virtual bool StartListen(Logger& logger, u16 port, const tchar* ip, const ListenConnectedFunc& connectedFunc, bool linger = false) override;
		virtual void StopListen() override;
		virtual void StopListen(u16 port) override;
		virtual void AppendListenStatus(StringBufferBase& out, u16 port) override;
		virtual bool Connect(Logger& logger, const tchar* ip, const ConnectedFunc& connectedFunc, u16 port = DefaultPort, bool* timedOut = nullptr) override;
		virtual bool Connect(Logger& logger, const sockaddr& remoteSocketAddr, const ConnectedFunc& connectedFunc, bool* timedOut = nullptr, const tchar* nameHint = nullptr) override;
		virtual void DeleteConnection(void* connection) override;

		virtual void SetDataSentCallback(void* connection, void* context, DataSentCallback* callback) override;
		virtual void SetDataReceivedCallback(void* connection, void* context, DataReceivedCallback* callback) override;
		virtual void TraverseConnections(const Function<void(void*)>& func) override;

		virtual void SetSendBufferSize(void* connection, u32 bytes) override;
		virtual void SetRecvBufferSize(void* connection, u32 bytes) override;

		virtual void GetTotalSendAndRecv(u64& outSend, u64& outRecv) override;
		virtual void Validate(Logger& logger, const Vector<void*>& connections, bool full) override;
		virtual void AppendRemoteAddr(StringBufferBase& out, const sockaddr& remoteSocketAddr) override;
		virtual bool GetTcpSocketInfo(void* connection, TcpSocketInfo& out) override;

		struct TcpTuningInfo
		{
			char congestion[24] = { 0 };  // congestion control algorithm (e.g. "bbr", "cubic"). Empty if unknown
			bool hasCongestion = false;   // false on platforms where it can't be queried (windows native)
			bool hasAutoTuning = false;   // false if window auto-tuning limits couldn't be read
			int readMax = -1;             // tcp receive window auto-tuning max (bytes)
			int readDefault = -1;
			int writeMax = -1;            // tcp send window auto-tuning max (bytes)
			int writeDefault = -1;
		};
		static bool GetTcpTuningInfo(TcpTuningInfo& out); // Reads congestion algo + window auto-tuning limits for the local stack

		static bool CheckEnvironment(Logger& logger, bool printTips);
		static bool KillTcpHogs(Logger& logger, u16 port);

	private:
		bool EnsureInitialized(Logger& logger);

		struct Connection;
		struct ListenEntry;
		struct RecvCache;
		bool ThreadListen(Logger& logger, ListenEntry& entry);
		void ThreadRecv(Connection& connection);
		void ThreadSend(Connection& connection);
		bool HandleSendError(Connection& connection, Logger& logger, const tchar* hint);
		bool SendSocket(Connection& connection, Logger& logger, const void* b, u64 bufferLen, const tchar* hint, bool noWait);
		bool RecvSocket(Connection& connection, RecvCache& recvCache, void* b, u32& bufferLen, const tchar* hint, bool isFirstCall, bool allowLess);

		#if UBA_FIND_MEM_LEAK
		void MemoryLeakHandoffAllocated(u64 bytes);
		void MemoryLeakHandoffFreed(u64 bytes, bool sendThread);
		#endif

		void ThreadIocp();
		bool PostIocpRead(Connection& connection, u8* data, u32 dataSize);

		void ThreadStatus(u32 statusUpdateSeconds);
		void PrintTcpStatistics(Logger& logger, u32 statusUpdateSeconds, void* prevStats);

		LoggerWithWriter m_logger;
		Futex m_listenEntriesLock;
		List<ListenEntry> m_listenEntries;

		Futex m_connectionsLock;
		List<Connection> m_connections;

		Atomic<u64> m_totalSend = 0;
		Atomic<u64> m_totalRecv = 0;

		Atomic<u64> m_totalHandoffBytes = 0; // sum of all connections' handoff queues
		u64 m_maxTotalHandoffBytes = 0; // 0 = unlimited
		EventSlim m_totalHandoffDrainEvent;

		#if UBA_FIND_MEM_LEAK
		Atomic<u64> m_memoryLeakHandoffCurrentBytes = 0; // includes blocks allocated by workers that are still waiting for queue budget
		Atomic<u64> m_memoryLeakHandoffPeakBytes = 0;
		Atomic<u64> m_memoryLeakHandoffCurrentBlocks = 0;
		Atomic<u64> m_memoryLeakHandoffPeakBlocks = 0;
		Atomic<u64> m_memoryLeakHandoffTotalAllocatedBytes = 0;
		Atomic<u64> m_memoryLeakHandoffTotalAllocatedBlocks = 0;
		Atomic<u64> m_memoryLeakHandoffSendThreadFreedBytes = 0;
		Atomic<u64> m_memoryLeakHandoffSendThreadFreedBlocks = 0;
		Atomic<u64> m_memoryLeakHandoffProducerFreedBytes = 0;
		Atomic<u64> m_memoryLeakHandoffProducerFreedBlocks = 0;
		Atomic<u64> m_memoryLeakHandoffPeakQueuedBytes = 0;
		#endif

		bool m_disableNagle;
		bool m_useBlockingSockets = false;

		#if PLATFORM_WINDOWS
		Futex m_initLock;
		bool m_initDone = false;
		bool m_initSuccess = false;
		bool m_useOverlappedSend;
		u16 m_iocpWorkerCount;
		#endif

		u32 m_recvBufferSize;
		u32 m_sendBufferSize;

		List<Thread> m_iocpThreads;
		void* m_iocpHandle = nullptr;

		Event m_tcpStatusLoop;
		Thread m_tcpStatusThread;
	};

	////////////////////////////////////////////////////////////////////////////////////////////////////
};
