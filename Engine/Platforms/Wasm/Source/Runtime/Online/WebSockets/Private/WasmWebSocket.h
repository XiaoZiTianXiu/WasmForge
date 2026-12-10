// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Mutex.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "IWebSocket.h"
#include "Templates/SharedPointer.h"
#include "WasmWebSocketChannel.h"

#include <atomic>

/**
 * IWebSocket on the web platform: the browser's WebSocket, owned by the browser main thread (WasmWebSocketChannel.h).
 * Any engine thread may Connect, Send or Close. Delegates fire on the threads the desktop backends use: OnMessageSent inside
 * Send, and OnConnectionError for the policy refusals (domain allowlist, module shut down) inside Connect, on the calling
 * thread; everything else, an invalid URL or MaxSockets included, on the game thread from FWasmWebSocketsManager's tick.
 * Semantics follow the libwebsockets backend where a browser allows; the differences:
 * - A browser delivers whole messages: OnRawMessage fires once per message with BytesRemaining 0 (text as its UTF-8 bytes),
 *   OnBinaryMessage once with bIsLastFragment true.
 * - A browser cannot send custom upgrade headers. Their names are logged once and they are not sent, apart from
 *   Sec-WebSocket-Protocol, whose values are offered as subprotocols. The browser adds its own Origin and cookies.
 * - A browser sends only close code 1000 or 3000-4999 and at most 123 bytes of reason: other codes go out as 1000.
 * - A browser does not say why a connection failed: OnConnectionError carries the close code it reported.
 * - OnMessageSent fires when the message is queued for the browser, never for a message that was not (as WinHttp).
 * - A Connect over [WebSockets.Wasm] MaxSockets fails as a connection that could not be made (OnConnectionError, game thread).
 * - A URL with a control character, a backslash or an unpaired UTF-16 surrogate is refused: the browser would strip or
 *   reinterpret it, and so open a URL other than the one the domain allowlist checked.
 * - Only the PROXY_TO_PTHREAD configuration every web build links (WasmToolChain.cs) is supported: no engine thread is the
 *   browser main thread. FWasmWebSocketsManager stops at startup otherwise.
 * - A browser cannot pause reading: a game thread that stops ticking (a long hitch or level load) lets received messages fill
 *   [WebSockets.Wasm] MaxQueuedMessages or MaxQueuedBytes, which ends the connection with OnClosed 1009.
 */
class FWasmWebSocket
	: public IWebSocket
	, public TSharedFromThis<FWasmWebSocket>
{
public:
	FWasmWebSocket(const FString& InUrl, const TArray<FString>& InProtocols, const TMap<FString, FString>& InUpgradeHeaders, uint64 InTextMessageMemoryLimit);
	virtual ~FWasmWebSocket();

	//~ Begin IWebSocket Interface
	virtual void Connect() override;
	virtual void Close(int32 Code = 1000, const FString& Reason = FString()) override;
	virtual bool IsConnected() override;
	virtual void Send(const FString& Data) override;
	virtual void Send(const void* Data, SIZE_T Size, bool bIsBinary = false) override;
	virtual void SetTextMessageMemoryLimit(uint64 InTextMessageMemoryLimit) override;
	virtual FWebSocketConnectedEvent& OnConnected() override;
	virtual FWebSocketConnectionErrorEvent& OnConnectionError() override;
	virtual FWebSocketClosedEvent& OnClosed() override;
	virtual FWebSocketMessageEvent& OnMessage() override;
	virtual FWebSocketBinaryMessageEvent& OnBinaryMessage() override;
	virtual FWebSocketRawMessageEvent& OnRawMessage() override;
	virtual FWebSocketMessageSentEvent& OnMessageSent() override;
	//~ End IWebSocket Interface

	/** Game thread (manager tick): delivers the queued events in order. False once the connection has ended */
	bool GameThreadTick();

	/** Whether a connection is in progress (Connect called, its last event not yet delivered) */
	bool HasConnection() const;

	/** Shutdown: drops the browser socket without raising more events */
	void Release();

private:
	enum class EState : uint8
	{
		None,
		Connecting,
		Connected,
		/** Close was called; waiting for the browser's close */
		Closing,
	};

	using FChannelPtr = TSharedPtr<UE::WasmWebSockets::Private::FChannel, ESPMode::ThreadSafe>;

	/** The channel to send on, or null when not connecting or connected (logs why) */
	FChannelPtr GetChannelForSend(SIZE_T Size);
	void LogSendRefused(SIZE_T Size) const;

	/** Ends the connection and raises OnConnectionError (it never opened) or OnClosed */
	void Finish(UE::WasmWebSockets::Private::EEventKind Kind, int32 Code, FString Reason, bool bWasClean);

	/** Raises OnConnectionError on the calling thread, for a policy refusal in Connect */
	void RaiseConnectionError(const FString& Error);

	/**
	 * Url without its user information, query and fragment, which may carry secrets, and without slashes the browser skips
	 * after "://". Its host is the one the browser opens; the domain allowlist checks it
	 */
	FString GetUrlForLog() const;

	const FString Url;
	TArray<FString> Protocols;
	/** Names of the upgrade headers the browser cannot send (logged once per socket, never their values) */
	TArray<FString> DroppedHeaderNames;
	std::atomic<uint64> TextMessageMemoryLimit;
	const int32 Identifier;

	/** Guards everything below (never held while delegates run) */
	mutable UE::FMutex StateLock;
	EState State = EState::None;
	FChannelPtr Channel;
	bool bOpened = false;
	/** This side asked for the close: messages that arrive afterwards are not delivered, as with libwebsockets */
	bool bCloseRequested = false;
	/** This side closed because a text message went over TextMessageMemoryLimit (reported as 1009, as libwebsockets does) */
	bool bClosedForTextLimit = false;
	bool bWarnedDroppedHeaders = false;

	FWebSocketConnectedEvent ConnectedEvent;
	FWebSocketConnectionErrorEvent ConnectionErrorEvent;
	FWebSocketClosedEvent ClosedEvent;
	FWebSocketMessageEvent MessageEvent;
	FWebSocketBinaryMessageEvent BinaryMessageEvent;
	FWebSocketRawMessageEvent RawMessageEvent;
	FWebSocketMessageSentEvent MessageSentEvent;
};
