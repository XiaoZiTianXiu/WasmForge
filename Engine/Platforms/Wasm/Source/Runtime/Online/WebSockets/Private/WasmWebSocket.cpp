// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmWebSocket.h"

#include "Async/UniqueLock.h"
#include "Containers/StringConv.h"
#include "Containers/StringView.h"
#include "CoreGlobals.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Char.h"
#include "Misc/URLRequestFilter.h"
#include "WasmWebSocketsManager.h"
#include "WebSocketsLog.h"

namespace UE::WasmWebSockets::Private
{
	namespace
	{
		std::atomic<int32> GNextIdentifier{0};
		std::atomic<int32> GNextChannelId{1};

		const TCHAR* const TextLimitReason = TEXT("Received text message exceeded memory limit");

		FString Utf8ToString(const TArray<uint8>& Bytes)
		{
			if (Bytes.IsEmpty())
			{
				return FString();
			}
			const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
			return FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
		}

		bool IsWebSocketUrl(const FString& Url)
		{
			return Url.StartsWith(TEXT("ws://"), ESearchCase::IgnoreCase) || Url.StartsWith(TEXT("wss://"), ESearchCase::IgnoreCase);
		}

		/** The browser would get the URL cut at a NUL, strip the other control characters and read a backslash as a slash */
		bool HasCharacterBrowserAlters(const FString& Url)
		{
			for (const TCHAR Character : Url)
			{
				if (Character < TEXT(' ') || Character == TEXT('\\'))
				{
					return true;
				}
			}
			return false;
		}

		/**
		 * Url as the NUL-terminated UTF-8 the browser is given. False when that does not decode back to Url: FTCHARToUTF8 writes an
		 * unpaired surrogate as '?', which would end the browser's host where the allowlist saw none
		 */
		bool ConvertUrlForBrowser(const FString& Url, TArray<ANSICHAR>& OutUtf8)
		{
			const FTCHARToUTF8 Converted(*Url, Url.Len());
			const FUTF8ToTCHAR RoundTrip(Converted.Get(), Converted.Length());
			if (!FStringView(RoundTrip.Get(), RoundTrip.Length()).Equals(Url, ESearchCase::CaseSensitive))
			{
				return false;
			}
			OutUtf8.Reset(Converted.Length() + 1);
			OutUtf8.Append(Converted.Get(), Converted.Length());
			OutUtf8.Add('\0');
			return true;
		}

		/** WebSocket close code 1009, Message Too Big, for the failures caused by a size limit */
		int32 GetCloseCodeForFailure(EFailure Failure)
		{
			switch (Failure)
			{
			case EFailure::MessageTooLarge:
			case EFailure::ReceiveQueueFull:
			case EFailure::SendQueueFull:
				return 1009;
			default:
				return 1006;
			}
		}
	}
}

using UE::WasmWebSockets::Private::ConvertUrlForBrowser;
using UE::WasmWebSockets::Private::EEventKind;
using UE::WasmWebSockets::Private::EFailure;
using UE::WasmWebSockets::Private::FChannel;
using UE::WasmWebSockets::Private::FChannelEvent;
using UE::WasmWebSockets::Private::GetCloseCodeForFailure;
using UE::WasmWebSockets::Private::GNextChannelId;
using UE::WasmWebSockets::Private::GNextIdentifier;
using UE::WasmWebSockets::Private::HasCharacterBrowserAlters;
using UE::WasmWebSockets::Private::IsBrowserCloseCode;
using UE::WasmWebSockets::Private::IsWebSocketUrl;
using UE::WasmWebSockets::Private::LexToString;
using UE::WasmWebSockets::Private::TextLimitReason;
using UE::WasmWebSockets::Private::Utf8ToString;

FWasmWebSocket::FWasmWebSocket(const FString& InUrl, const TArray<FString>& InProtocols, const TMap<FString, FString>& InUpgradeHeaders, uint64 InTextMessageMemoryLimit)
	: Url(InUrl)
	, Protocols(InProtocols)
	, TextMessageMemoryLimit(InTextMessageMemoryLimit)
	, Identifier(++GNextIdentifier)
{
	for (const TPair<FString, FString>& Header : InUpgradeHeaders)
	{
		if (Header.Key.Equals(TEXT("Sec-WebSocket-Protocol"), ESearchCase::IgnoreCase))
		{
			TArray<FString> Offered;
			Header.Value.ParseIntoArray(Offered, TEXT(","));
			for (FString& Protocol : Offered)
			{
				Protocol.TrimStartAndEndInline();
				if (!Protocol.IsEmpty())
				{
					Protocols.AddUnique(MoveTemp(Protocol));
				}
			}
		}
		else
		{
			DroppedHeaderNames.Add(Header.Key);
		}
	}
}

FWasmWebSocket::~FWasmWebSocket()
{
	// The manager holds every socket with a connection, so a channel is left here only after its shutdown
	if (Channel.IsValid())
	{
		Channel->Release();
	}
}

FString FWasmWebSocket::GetUrlForLog() const
{
	FString Result = Url;
	const int32 HostStart = Result.Find(TEXT("://"));
	if (HostStart != INDEX_NONE)
	{
		// As the browser parses a ws or wss URL: further slashes before the authority are skipped, the authority ends at the first
		// /, ? or #, and its host follows its last @
		const int32 AuthorityStart = HostStart + 3;
		int32 ExtraSlashes = 0;
		while (AuthorityStart + ExtraSlashes < Result.Len() && Result[AuthorityStart + ExtraSlashes] == TEXT('/'))
		{
			++ExtraSlashes;
		}
		if (ExtraSlashes > 0)
		{
			Result.RemoveAt(AuthorityStart, ExtraSlashes);
		}
		int32 AuthorityEnd = AuthorityStart;
		while (AuthorityEnd < Result.Len() && Result[AuthorityEnd] != TEXT('/') && Result[AuthorityEnd] != TEXT('?') && Result[AuthorityEnd] != TEXT('#'))
		{
			++AuthorityEnd;
		}
		int32 At = INDEX_NONE;
		if (FStringView(Result).Mid(AuthorityStart, AuthorityEnd - AuthorityStart).FindLastChar(TEXT('@'), At))
		{
			Result.RemoveAt(AuthorityStart, At + 1);
			AuthorityEnd -= At + 1;
		}
		// A password holding an unencoded /, ? or # leaves user info where the port goes (the browser refuses the URL), and the
		// rest of it after the authority: log the scheme alone
		const FStringView Authority = FStringView(Result).Mid(AuthorityStart, AuthorityEnd - AuthorityStart);
		int32 PortStart = INDEX_NONE;
		int32 HostEnd = INDEX_NONE;
		const bool bHasPort = Authority.FindLastChar(TEXT(':'), PortStart) && !(Authority.FindLastChar(TEXT(']'), HostEnd) && HostEnd > PortStart);
		if (bHasPort)
		{
			for (const TCHAR Char : Authority.Mid(PortStart + 1))
			{
				if (!FChar::IsDigit(Char))
				{
					return Result.Left(AuthorityStart) + TEXT("<invalid authority>");
				}
			}
		}
	}
	int32 Query = INDEX_NONE;
	int32 Fragment = INDEX_NONE;
	Result.FindChar(TEXT('?'), Query);
	Result.FindChar(TEXT('#'), Fragment);
	if (Query != INDEX_NONE || Fragment != INDEX_NONE)
	{
		Result.LeftInline(Query == INDEX_NONE ? Fragment : (Fragment == INDEX_NONE ? Query : FMath::Min(Query, Fragment)));
	}
	return Result;
}

void FWasmWebSocket::Connect()
{
	{
		UE::TUniqueLock Lock(StateLock);
		if (State != EState::None)
		{
			UE_LOGF(LogWebSockets, Warning, "FWasmWebSocket[%d]::Connect: already connecting or connected, ignoring", Identifier);
			return;
		}
	}

	// The allowlist cannot judge a URL the browser would alter; such a URL fails like a bad URL on desktop, after Connect returns.
	// Otherwise UrlUtf8, which the browser is given, decodes to Url exactly, so the allowlist and the log see what it opens
	TArray<ANSICHAR> UrlUtf8;
	const bool bBrowserWouldAlterUrl = HasCharacterBrowserAlters(Url) || !ConvertUrlForBrowser(Url, UrlUtf8);
	if (bBrowserWouldAlterUrl)
	{
		UE_LOGF(LogWebSockets, Warning, "FWasmWebSocket[%d]::Connect: the URL has a control character, a backslash or an unpaired UTF-16 surrogate. Refusing to connect.", Identifier);
	}
	else if (FWasmWebSocketsManager::IsDomainAllowlistDisabled())
	{
		UE_LOGF(LogWebSockets, Log, "FWasmWebSocket[%d]::Connect: Domain allowlisting has been disabled by config.", Identifier);
	}
	else
	{
		// Without its secrets, which the filter logs when it refuses a URL; the host stays the one the browser opens
		const FString CheckedUrl = GetUrlForLog();
		UE::Core::FURLRequestFilter DomainFilter(TEXT("Online.HttpManager"), GEngineIni);
		if (!DomainFilter.IsRequestAllowed(CheckedUrl))
		{
			UE_LOGF(LogWebSockets, Warning, "FWasmWebSocket[%d]::Connect: %ls is not allowlisted. Refusing to connect.", Identifier, *CheckedUrl);
			RaiseConnectionError(TEXT("Invalid Domain"));
			return;
		}
	}

	// A browser would resolve a relative URL against the page, and turn http(s) into ws(s)
	const bool bInvalidUrl = bBrowserWouldAlterUrl || !IsWebSocketUrl(Url);
	if (bInvalidUrl && !bBrowserWouldAlterUrl)
	{
		UE_LOGF(LogWebSockets, Warning, "FWasmWebSocket[%d]::Connect: %ls is not an absolute ws:// or wss:// URL", Identifier, *GetUrlForLog());
	}

	FChannelPtr NewChannel;
	bool bWarnDroppedHeaders = false;
	{
		UE::TUniqueLock Lock(StateLock);
		if (State != EState::None)
		{
			UE_LOGF(LogWebSockets, Warning, "FWasmWebSocket[%d]::Connect: already connecting or connected, ignoring", Identifier);
			return;
		}
		State = EState::Connecting;
		bOpened = false;
		bCloseRequested = false;
		bClosedForTextLimit = false;
		Channel = MakeShared<FChannel, ESPMode::ThreadSafe>(GNextChannelId.fetch_add(1));
		NewChannel = Channel;
		bWarnDroppedHeaders = !bWarnedDroppedHeaders && !DroppedHeaderNames.IsEmpty();
		bWarnedDroppedHeaders |= bWarnDroppedHeaders;
	}

	if (bWarnDroppedHeaders)
	{
		UE_LOGF(LogWebSockets, Warning, "FWasmWebSocket[%d]::Connect: a browser cannot send custom upgrade headers; connecting to %ls without %ls",
			Identifier, *GetUrlForLog(), *FString::Join(DroppedHeaderNames, TEXT(", ")));
	}
	UE_LOGF(LogWebSockets, Verbose, "FWasmWebSocket[%d]::Connect: url=%ls protocols=%ls", Identifier, *GetUrlForLog(), *FString::Join(Protocols, TEXT(",")));

	// An invalid URL, MaxSockets and an unreachable main thread fail the channel, which the manager's tick then reports as a
	// connection that could not be made, as the desktop backends report theirs
	const bool bStarted = FWasmWebSocketsManager::StartProcessing(AsShared(), [this, &NewChannel, &UrlUtf8, bInvalidUrl]()
	{
		if (bInvalidUrl)
		{
			NewChannel->Fail(EFailure::InvalidUrl);
		}
		else
		{
			NewChannel->Open(MoveTemp(UrlUtf8), Protocols);
		}
	});
	if (!bStarted)
	{
		Release();
		UE_LOGF(LogWebSockets, Warning, "FWasmWebSocket[%d]::Connect: the WebSockets module is shut down", Identifier);
		RaiseConnectionError(TEXT("WebSockets module shut down"));
	}
}

void FWasmWebSocket::Close(int32 Code, const FString& Reason)
{
	FChannelPtr Target;
	{
		UE::TUniqueLock Lock(StateLock);
		if (State == EState::None || !Channel.IsValid())
		{
			UE_LOGF(LogWebSockets, Verbose, "FWasmWebSocket[%d]::Close: not connected, ignoring", Identifier);
			return;
		}
		if (bCloseRequested)
		{
			UE_LOGF(LogWebSockets, Warning, "FWasmWebSocket[%d]::Close: Already closing, ignoring subsequent attempt", Identifier);
			return;
		}
		bCloseRequested = true;
		State = EState::Closing;
		Target = Channel;
	}
	if (!IsBrowserCloseCode(Code))
	{
		UE_LOGF(LogWebSockets, Verbose, "FWasmWebSocket[%d]::Close: a browser cannot send close code %d, sending 1000", Identifier, Code);
	}
	UE_LOGF(LogWebSockets, Verbose, "FWasmWebSocket[%d]::Close: Close queued with code=%d reason=%ls", Identifier, Code, *Reason);
	Target->Close(Code, Reason);
}

bool FWasmWebSocket::IsConnected()
{
	UE::TUniqueLock Lock(StateLock);
	return State == EState::Connected || (State == EState::Closing && bOpened);
}

FWasmWebSocket::FChannelPtr FWasmWebSocket::GetChannelForSend(SIZE_T Size)
{
	{
		UE::TUniqueLock Lock(StateLock);
		if (Channel.IsValid() && !bCloseRequested && (State == EState::Connecting || State == EState::Connected))
		{
			return Channel;
		}
	}
	UE_LOGF(LogWebSockets, Warning, "FWasmWebSocket[%d]::Send: not connected, message of %llu bytes not sent", Identifier, static_cast<uint64>(Size));
	return nullptr;
}

void FWasmWebSocket::Send(const FString& Data)
{
	const FTCHARToUTF8 Converted(*Data, Data.Len());
	if (FChannelPtr Target = GetChannelForSend(Converted.Length()))
	{
		if (Target->Send(reinterpret_cast<const uint8*>(Converted.Get()), Converted.Length(), false))
		{
			// A listener may drop the owner's last reference
			TSharedRef<FWasmWebSocket> KeepAlive = AsShared();
			OnMessageSent().Broadcast(Data);
		}
		else
		{
			LogSendRefused(Converted.Length());
		}
	}
}

void FWasmWebSocket::Send(const void* Data, SIZE_T Size, bool bIsBinary)
{
	if (Size > 0 && !Data)
	{
		UE_LOGF(LogWebSockets, Warning, "FWasmWebSocket[%d]::Send: no data for a message of %llu bytes", Identifier, static_cast<uint64>(Size));
		return;
	}
	if (FChannelPtr Target = GetChannelForSend(Size))
	{
		if (Size > static_cast<SIZE_T>(MAX_int32))
		{
			Target->Fail(EFailure::MessageTooLarge);
			return;
		}
		if (!Target->Send(static_cast<const uint8*>(Data), static_cast<int32>(Size), bIsBinary))
		{
			LogSendRefused(Size);
		}
	}
}

void FWasmWebSocket::LogSendRefused(SIZE_T Size) const
{
	UE_LOGF(LogWebSockets, Warning, "FWasmWebSocket[%d]::Send: the connection is closing or has failed, message of %llu bytes not sent", Identifier, static_cast<uint64>(Size));
}

void FWasmWebSocket::RaiseConnectionError(const FString& Error)
{
	// A listener may drop the owner's last reference
	TSharedRef<FWasmWebSocket> KeepAlive = AsShared();
	OnConnectionError().Broadcast(Error);
}

void FWasmWebSocket::SetTextMessageMemoryLimit(uint64 InTextMessageMemoryLimit)
{
	TextMessageMemoryLimit.store(InTextMessageMemoryLimit);
}

FWasmWebSocket::FWebSocketConnectedEvent& FWasmWebSocket::OnConnected()
{
	return ConnectedEvent;
}

FWasmWebSocket::FWebSocketConnectionErrorEvent& FWasmWebSocket::OnConnectionError()
{
	return ConnectionErrorEvent;
}

FWasmWebSocket::FWebSocketClosedEvent& FWasmWebSocket::OnClosed()
{
	return ClosedEvent;
}

FWasmWebSocket::FWebSocketMessageEvent& FWasmWebSocket::OnMessage()
{
	return MessageEvent;
}

FWasmWebSocket::FWebSocketBinaryMessageEvent& FWasmWebSocket::OnBinaryMessage()
{
	return BinaryMessageEvent;
}

FWasmWebSocket::FWebSocketRawMessageEvent& FWasmWebSocket::OnRawMessage()
{
	return RawMessageEvent;
}

FWasmWebSocket::FWebSocketMessageSentEvent& FWasmWebSocket::OnMessageSent()
{
	return MessageSentEvent;
}

bool FWasmWebSocket::HasConnection() const
{
	UE::TUniqueLock Lock(StateLock);
	return Channel.IsValid();
}

bool FWasmWebSocket::GameThreadTick()
{
	// A delegate may drop the owner's last reference
	TSharedRef<FWasmWebSocket> KeepAlive = AsShared();
	// The events queued when the tick began (its messages, the open and the end); later ones wait for the next tick
	int32 EventBudget = INDEX_NONE;
	for (;;)
	{
		FChannelPtr Current;
		bool bOpenedNow = false;
		bool bSkipMessages = false;
		{
			UE::TUniqueLock Lock(StateLock);
			Current = Channel;
			bOpenedNow = bOpened;
			bSkipMessages = bCloseRequested;
		}
		if (!Current.IsValid())
		{
			return false;
		}
		if (EventBudget == INDEX_NONE)
		{
			EventBudget = Current->GetIncomingMessageCount() + 2;
		}
		else if (EventBudget == 0)
		{
			return true;
		}

		// Read before the queue, so every event queued before the failure is delivered ahead of it
		const EFailure Failure = Current->GetFailure();
		TUniquePtr<FChannelEvent> Event;
		if (!Current->PopEvent(Event))
		{
			if (Failure == EFailure::None)
			{
				return true;
			}
			UE_LOGF(LogWebSockets, Warning, "FWasmWebSocket[%d]: ending the connection to %ls: %ls", Identifier, *GetUrlForLog(), LexToString(Failure));
			Finish(bOpenedNow ? EEventKind::Closed : EEventKind::Error, GetCloseCodeForFailure(Failure), LexToString(Failure), false);
			// A connection a delegate started waits for the next tick, so a reconnect that fails at once cannot loop here
			return false;
		}
		--EventBudget;

		switch (Event->Kind)
		{
		case EEventKind::Opened:
		{
			{
				UE::TUniqueLock Lock(StateLock);
				if (Channel != Current)
				{
					break;
				}
				bOpened = true;
				if (State == EState::Connecting)
				{
					State = EState::Connected;
				}
			}
			UE_LOGF(LogWebSockets, Verbose, "FWasmWebSocket[%d]: Connected url=%ls protocol=%ls", Identifier, *GetUrlForLog(), *Utf8ToString(Event->Data));
			OnConnected().Broadcast();
			break;
		}
		case EEventKind::Text:
		{
			if (bSkipMessages)
			{
				break;
			}
			const SIZE_T Size = static_cast<SIZE_T>(Event->Data.Num());
			OnRawMessage().Broadcast(Event->Data.GetData(), Size, 0);
			{
				// A listener may have released the socket, as a shutdown does
				UE::TUniqueLock Lock(StateLock);
				if (Channel != Current)
				{
					break;
				}
			}
			if (OnMessage().IsBound())
			{
				const uint64 Limit = TextMessageMemoryLimit.load();
				if (static_cast<uint64>(Size) > Limit)
				{
					UE_LOGF(LogWebSockets, Verbose, "Received text message too large - use SetTextMessageMemoryLimit() to increase buffer size. Current Size=%llu", Limit);
					{
						UE::TUniqueLock Lock(StateLock);
						bClosedForTextLimit = true;
					}
					Close(1009, TextLimitReason);
				}
				else
				{
					OnMessage().Broadcast(Utf8ToString(Event->Data));
				}
			}
			break;
		}
		case EEventKind::Binary:
		{
			if (bSkipMessages)
			{
				break;
			}
			const SIZE_T Size = static_cast<SIZE_T>(Event->Data.Num());
			OnRawMessage().Broadcast(Event->Data.GetData(), Size, 0);
			{
				UE::TUniqueLock Lock(StateLock);
				if (Channel != Current)
				{
					break;
				}
			}
			OnBinaryMessage().Broadcast(Event->Data.GetData(), Size, true);
			break;
		}
		case EEventKind::Error:
		case EEventKind::Closed:
			Finish(Event->Kind, Event->Code, Utf8ToString(Event->Data), Event->bWasClean);
			return false;
		}
	}
}

void FWasmWebSocket::Finish(EEventKind Kind, int32 Code, FString Reason, bool bWasClean)
{
	FChannelPtr Old;
	bool bWasOpened = false;
	bool bTextLimit = false;
	{
		UE::TUniqueLock Lock(StateLock);
		Old = MoveTemp(Channel);
		Channel.Reset();
		bWasOpened = bOpened;
		bTextLimit = bClosedForTextLimit;
		State = EState::None;
		bOpened = false;
		bCloseRequested = false;
		bClosedForTextLimit = false;
	}
	if (Old.IsValid())
	{
		Old->Release();
	}

	// The state is None already, so the delegates may Connect again
	if (Kind == EEventKind::Error || !bWasOpened)
	{
		UE_LOGF(LogWebSockets, Verbose, "FWasmWebSocket[%d]: Connection error url=%ls code=%d reason=%ls", Identifier, *GetUrlForLog(), Code, *Reason);
		OnConnectionError().Broadcast(Reason.IsEmpty() ? FString(TEXT("Connection failed")) : Reason);
		return;
	}
	if (bTextLimit)
	{
		Code = 1009;
		Reason = TextLimitReason;
	}
	UE_LOGF(LogWebSockets, Verbose, "FWasmWebSocket[%d]: Closed url=%ls code=%d reason=%ls clean=%d", Identifier, *GetUrlForLog(), Code, *Reason, bWasClean ? 1 : 0);
	OnClosed().Broadcast(Code, Reason, bWasClean);
}

void FWasmWebSocket::Release()
{
	FChannelPtr Old;
	{
		UE::TUniqueLock Lock(StateLock);
		Old = MoveTemp(Channel);
		Channel.Reset();
		State = EState::None;
		bOpened = false;
		bCloseRequested = false;
		bClosedForTextLimit = false;
	}
	if (Old.IsValid())
	{
		Old->Release();
	}
}
