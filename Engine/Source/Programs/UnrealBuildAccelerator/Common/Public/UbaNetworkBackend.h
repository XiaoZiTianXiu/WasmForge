// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaFunctional.h"
#include "UbaNetwork.h"
#include "UbaVector.h"

#if PLATFORM_WINDOWS
typedef struct sockaddr SOCKADDR;
#else
struct sockaddr;
#endif

namespace uba
{
	class Logger;
	class StringBufferBase;
	struct TcpSocketInfo;

	void TraverseNetworkAddresses(Logger& logger, const Function<bool(const StringBufferBase& addr)>& func);
	bool TraverseRemoteAddresses(Logger& logger, const tchar* addr, u16 port, const Function<bool(const sockaddr& remoteSockaddr)>& func);

	class NetworkBackend
	{
	public:
		virtual ~NetworkBackend() {}

		// Shutdown the connection (stops/finishes traffic)
		// External code should wait for disconnect callback before assuming that no more recv callbacks can happen
		virtual void Shutdown(void* connection) = 0;

		enum : u8
		{
			SendFlags_Async = 1 << 0, 	// Data is sent async and call is returned before data has been transmitted. (can be used inside recv callbacks). Will make copy of data
			SendFlags_ExternalWait = 1 << 1,	// Same as async but will not do any copies of context or data. Assumes something outside is handling the waiting
			SendFlags_NoWait = 1 << 2,	// Never blocks: the data is copied into the send thread's queue, or dropped (returning true) when another send holds the socket or the socket buffer is full. Only for liveness messages sent from recv callbacks, where bytes already going out prove the same thing. Overlapped (windows) sends still wait for completion
		};
		struct SendContext;

		// Send data to connection. If sendContext is set it means that backend expects sendContext to stay around in memory until send is done (or rather, response is received)
		virtual bool Send(Logger& logger, void* connection, const void* data, u32 dataSize, SendContext& sendContext, const tchar* sendHint) = 0;

		// Recv data from connection. This is callback based so header callback is called first after headerSize bytes have been read
		// If header callback sets a value in outBodySize, body callback will be called once body size bytes are received.
		using RecvHeaderCallback = bool(void* context, const Guid& connectionUid, u8* headerData, void*& outBodyContext, u8*& outBodyData, u32& outBodySize);
		using RecvBodyCallback = bool(void* context, bool recvError, u8* headerData, void* bodyContext, u8* bodyData, u32 bodySize);
		virtual void SetRecvCallbacks(void* connection, void* context, u32 headerSize, RecvHeaderCallback* h, RecvBodyCallback* b, const tchar* recvHint) = 0;

		using RecvTimeoutCallback = bool(void* context, u32 timeoutMs, const tchar* recvHint, const tchar* hint); // timeoutMs 0 = the tcp layer gave up retransmitting (kernel ETIMEDOUT), not the idle recv timeout; connection is going down regardless of return value
		virtual void SetRecvTimeout(void* connection, u32 timeoutMs, void* context, RecvTimeoutCallback* callback) = 0;

		// Callbacks to be able to track stats
		using DataSentCallback = void(void* context, u32 bytes);
		using DataReceivedCallback = void(void* context, u32 bytes);
		virtual void SetDataSentCallback(void* connection, void* context, DataSentCallback* callback) {}
		virtual void SetDataReceivedCallback(void* connection, void* context, DataReceivedCallback* callback) {}
		virtual void TraverseConnections(const Function<void(void*)>& func) {}

		// Change so send is handled in a separate thread instead of directly on calling thread
		virtual void SetThreadedSend(void* connection) = 0;

		// Add-on to SetThreadedSend: Send copies data and returns at enqueue instead of blocking until transmitted.
		// A connection can hold at most maxQueuedBytes of copied data; senders over the budget block until it drains,
		// so one slow receiver pins one sender thread and bounded memory instead of a sender per in-flight response
		virtual void SetSendHandoff(void* connection, u64 maxQueuedBytes) {}

		// Blocks until the connection's handoff send queue is below bytes (no-op without handoff). Called from the
		// recv path to stop dispatching work for a connection whose receiver can't keep up - the unread requests
		// back up in the tcp buffer and the backpressure reaches the client instead of consuming server workers
		virtual void WaitSendQueueBelow(void* connection, u64 bytes) {}

		// Caps the sum of all connections' handoff queues. Per-connection budgets can then be set large enough to
		// absorb request bursts in memory while the total still bounds worst-case usage; senders block when the
		// total is exceeded. 0 = unlimited
		virtual void SetSendHandoffTotalLimit(u64 bytes) {}

		virtual u64 GetSendQueueBytes(void* connection, u64& outPeakBytes) { outPeakBytes = 0; return 0; } // returns bytes currently queued in the connection's threaded-send handoff queue; outPeakBytes = highest queued since connect

		#if UBA_FIND_MEM_LEAK
		struct MemoryLeakStats
		{
			u64 handoffCurrentBytes = 0;
			u64 handoffPeakBytes = 0;
			u64 handoffCurrentBlocks = 0;
			u64 handoffPeakBlocks = 0;
			u64 handoffTotalAllocatedBytes = 0;
			u64 handoffTotalAllocatedBlocks = 0;
			u64 handoffSendThreadFreedBytes = 0;
			u64 handoffSendThreadFreedBlocks = 0;
			u64 handoffProducerFreedBytes = 0;
			u64 handoffProducerFreedBlocks = 0;
			u64 handoffQueuedBytes = 0;
			u64 handoffPeakQueuedBytes = 0;
		};
		virtual void GetMemoryLeakStats(MemoryLeakStats& out) { out = {}; }
		#endif

		// Disconnect callback. This is called as soon as connection is interrupted from send, recv or shutdown.
		using DisconnectCallback = void(void* context, const Guid& connectionUid, void* connection);
		virtual void SetDisconnectCallback(void* connection, void* context, DisconnectCallback* callback) = 0;
		virtual void SetAllowLessThanBodySize(void* connection, bool allow) = 0;

		// Backend owns cleanup after disconnect (user promises to never touch the connection again). Without this, disconnected connections are retained until DeleteConnection or backend destruction
		virtual void SetAutoDelete(void* connection) {}

		// Set priority of connection
		virtual void SetPriority(void* connection) = 0;

		// Start listen on port/ip.
		using ListenConnectedFunc = Function<bool(void* connection, const sockaddr& remoteSocketAddr)>;
		virtual bool StartListen(Logger& logger, u16 port, const tchar* ip, const ListenConnectedFunc& connectedFunc, bool linger = false) = 0;
		virtual void StopListen() = 0;
		virtual void StopListen(u16 port) = 0;

		// Failure-only snapshot. Must not wait for connection setup to finish.
		virtual void AppendListenStatus(StringBufferBase& out, u16 port) {}

		// Connect to remote ip/port
		using ConnectedFunc = Function<bool(void* connection, const sockaddr& remoteSocketAddr, bool* timedOut)>;
		virtual bool Connect(Logger& logger, const tchar* ip, const ConnectedFunc& connectedFunc, u16 port = DefaultPort, bool* timedOut = nullptr) = 0;
		virtual bool Connect(Logger& logger, const sockaddr& remoteSocketAddr, const ConnectedFunc& connectedFunc, bool* timedOut = nullptr, const tchar* nameHint = nullptr) = 0;

		// Remove connection (user guarantee connection is not referenced anywhere)
		virtual void DeleteConnection(void* connection) = 0;

		// Set internal buffer sizes for send and recv
		virtual void SetSendBufferSize(void* connection, u32 bytes) = 0;
		virtual void SetRecvBufferSize(void* connection, u32 bytes) = 0;

		virtual void GetTotalSendAndRecv(u64& outSend, u64& outRecv) = 0;
		virtual void Validate(Logger& logger, const Vector<void*>& connections, bool full) = 0;

		// Append readable name of remote address (ip:port for tcp) to out
		virtual void AppendRemoteAddr(StringBufferBase& out, const sockaddr& remoteSocketAddr) {}

		// Kernel-level transport info for a connection. Returns false when backend/platform has no info
		virtual bool GetTcpSocketInfo(void* connection, TcpSocketInfo& out) { return false; }
	};

	struct NetworkBackend::SendContext
	{
		u64 data[2];
		u32 size = 0;
		u8 flags;
		bool isUsed = false;
		bool isFinished = false;

		SendContext(u8 sendFlags = 0) : flags(sendFlags) { *data = 0; }
		~SendContext() { }//UBA_ASSERT(isFinished); }
	};

	class HttpConnection
	{
	public:
		HttpConnection();
		~HttpConnection();
		bool Query(Logger& logger, const char* type, StringBufferBase& outResponse, u32& outStatusCode, const char* host, const char* path, const char* header = "", u32 timeoutMs = 3000);

		void SetConnectTimeout(u32 timeOutMs);

	private:
		bool Connect(Logger& logger, const char* host);

		char m_host[256];
		u64 m_socket;
		bool m_wsaInitDone = false;
		u32 m_connectTimeOutMs = 0;
	};
}
