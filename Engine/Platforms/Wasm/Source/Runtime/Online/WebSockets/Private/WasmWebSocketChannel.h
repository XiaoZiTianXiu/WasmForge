// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Mutex.h"
#include "Containers/Array.h"
#include "Containers/Queue.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

#include <atomic>

/**
 * One browser WebSocket, shared between the engine threads that use it and the browser main thread that owns it.
 *
 * A browser runs a WebSocket's handlers only on a thread that returns to its event loop. The game thread and the other engine
 * threads are pthread Workers whose event loops never run, so the WebSocket lives on the browser main thread, as the HTTP
 * module's fetch() and the socket subsystem's relay WebSockets do. The main thread never waits for another thread:
 * - Engine threads copy each outgoing message into the channel's queue (one at a time, under SendLock) and ask the main thread to drain it
 *   (emscripten_proxy_async). The main thread hands queued messages to the browser in order, holding them back while the
 *   browser's own buffer (bufferedAmount) is over MaxBufferedBytes and trying again on a timer.
 * - The main thread copies each event the browser raises (open, message, close, failure) into wasm memory and queues it; the
 *   game thread delivers the queued events from the core ticker.
 * Both queues are bounded (FLimits). Going over a bound ends the connection instead of dropping data or growing without end.
 */
namespace UE::WasmWebSockets::Private
{
	/** The bounds every channel works within ([WebSockets.Wasm] in Engine.ini, read by FWasmWebSocketsManager) */
	struct FLimits
	{
		/** Browser WebSockets open at once; a released socket counts until the browser has closed it */
		int32 MaxSockets = 32;
		/** The largest message sent or received */
		int32 MaxMessageBytes = 4 * 1024 * 1024;
		/** Per socket and direction: messages waiting for the browser (sends) or for the game thread (events) */
		int32 MaxQueuedMessages = 4096;
		/** Per socket and direction: bytes waiting for the browser or for the game thread (below MaxMessageBytes, it bounds the message size too) */
		int32 MaxQueuedBytes = 16 * 1024 * 1024;
		/** Sends wait in the queue while the browser holds more than this many unsent bytes for the socket */
		int32 MaxBufferedBytes = 4 * 1024 * 1024;
	};

	/** The limits new channels take, set and read whole; any thread */
	FLimits GetLimits();
	void SetLimits(const FLimits& InLimits);

	/** What happened on the main thread's WebSocket (the JavaScript side posts these numbers) */
	enum class EEventKind : uint8
	{
		Opened = 1,
		Text = 2,
		Binary = 3,
		/** The connection ended before it opened */
		Error = 4,
		Closed = 5,
	};

	/** Why a channel stopped by itself; fixed by the first failure */
	enum class EFailure : int32
	{
		None = 0,
		/** A message over MaxMessageBytes, sent or received */
		MessageTooLarge,
		/** The game thread did not take events fast enough (MaxQueuedMessages, MaxQueuedBytes) */
		ReceiveQueueFull,
		/** Sends came faster than the browser took them (MaxQueuedMessages, MaxQueuedBytes) */
		SendQueueFull,
		/** MaxSockets browser WebSockets are open */
		TooManySockets,
		/** The main thread could not be reached (the runtime is exiting) */
		MainThreadUnreachable,
		/** The browser refused a send */
		SendRefused,
		/** Connect refused the URL; the channel never opened */
		InvalidUrl,
	};

	const TCHAR* LexToString(EFailure Failure);

	struct FChannelEvent
	{
		EEventKind Kind = EEventKind::Error;
		/** Closed and Error: the close code the browser reported */
		int32 Code = 0;
		/** Closed: whether the closing handshake completed */
		bool bWasClean = false;
		/** Opened: the subprotocol the server chose. Text: the message as UTF-8. Binary: the message. Error, Closed: the reason as UTF-8 */
		TArray<uint8> Data;
	};

	/** The browser's limits on a client's Close: code 1000 or 3000-4999, at most 123 bytes of UTF-8 reason */
	constexpr int32 MaxCloseReasonBytes = 123;
	constexpr bool IsBrowserCloseCode(int32 Code)
	{
		return Code == 1000 || (Code >= 3000 && Code <= 4999);
	}

	class FChannel : public TSharedFromThis<FChannel, ESPMode::ThreadSafe>
	{
	public:
		explicit FChannel(int32 InId);
		~FChannel();

		/** Unique for the process; keys the main thread's registry and the JavaScript side's sockets */
		const int32 Id;

		// Any engine thread (never the browser main thread)

		/** Opens InUrlUtf8 (absolute ws:// or wss://, NUL-terminated) on the main thread, offering Protocols (may be empty); a refusal fails the channel */
		void Open(TArray<ANSICHAR>&& InUrlUtf8, const TArray<FString>& Protocols);

		/** Queues a message; it goes out once the socket is open, after every message queued before it. False when it was not queued */
		bool Send(const uint8* Data, int32 Size, bool bBinary);

		/** Closes after every queued message has gone to the browser, and refuses later sends; a socket still connecting is aborted */
		void Close(int32 Code, const FString& Reason);

		/** Forgets the socket: no more events; the main thread closes it if needed */
		void Release();

		/** Latches the first failure; the consumer ends the connection when it sees it */
		void Fail(EFailure InFailure);

		EFailure GetFailure() const
		{
			return static_cast<EFailure>(Failure.load(std::memory_order_acquire));
		}

		/** The consumer's next event (one consumer: the game thread) */
		bool PopEvent(TUniquePtr<FChannelEvent>& OutEvent);

		/** Messages queued for the consumer (the open and the terminal event not counted) */
		int32 GetIncomingMessageCount() const
		{
			return IncomingMessages.load();
		}

	public:
		// Browser main thread only (WasmWebSocketChannel.cpp)

		void OpenOnMainThread(const TArray<ANSICHAR>& UrlUtf8, const TArray<ANSICHAR>& ProtocolsUtf8);
		void CloseOnMainThread(int32 Code, TArray<ANSICHAR>&& ReasonUtf8);
		void ReleaseOnMainThread();
		/** Hands queued messages to the browser while it has room; then sends a requested close once the queue is empty */
		void DrainOnMainThread();
		/** Allocates the event the JavaScript side is about to fill and returns its bytes (nullptr when Size is 0); false when refused */
		bool BeginEventOnMainThread(EEventKind Kind, int32 Size, int32 Code, bool bWasClean, uint8*& OutData);
		void CommitEventOnMainThread();
		/** The browser has closed the released socket: its MaxSockets admission ends */
		void FinishReleaseOnMainThread();

	private:
		struct FOutMessage
		{
			TArray<uint8> Data;
			bool bBinary = false;
		};

		/** Takes a MaxSockets admission; false when all are taken */
		bool TryAdmit();
		void EndAdmission();
		/** Queues Task on the browser main thread; false (and the channel failed) when it could not be queued */
		bool RunOnMainThread(TUniqueFunction<void()>&& Task);
		void PostLocalEventOnMainThread(EEventKind Kind, int32 Code, const FString& Text);

		/** Copied from GetLimits() when the channel is made, so both threads use the same bounds */
		const FLimits Limits;

		std::atomic<int32> Failure{static_cast<int32>(EFailure::None)};
		std::atomic<bool> bReleased{false};
		std::atomic<bool> bAdmitted{false};

		/** Held while a send is queued and while Close is called, so a send is either queued ahead of the close or refused */
		UE::FMutex SendLock;
		bool bCloseCalled = false;
		TQueue<TUniquePtr<FOutMessage>, EQueueMode::Mpsc> Outgoing;
		std::atomic<int32> OutgoingMessages{0};
		std::atomic<int32> OutgoingBytes{0};
		/** A drain is queued on the main thread; set by senders, cleared by the drain before it reads the queue */
		std::atomic<bool> bDrainQueued{false};

		TQueue<TUniquePtr<FChannelEvent>, EQueueMode::Spsc> Incoming;
		std::atomic<int32> IncomingMessages{0};
		std::atomic<int32> IncomingBytes{0};

		// Main thread only
		TUniquePtr<FChannelEvent> PendingEvent;
		bool bOpenedOnMainThread = false;
		bool bCloseRequested = false;
		bool bCloseSent = false;
		int32 CloseCode = 1000;
		TArray<ANSICHAR> CloseReason;
	};
}
