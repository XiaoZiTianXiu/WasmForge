// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GenericPlatform/HttpRequestCommon.h"
#include "GenericPlatform/HttpResponseCommon.h"
#include "WasmEventLoopWake.h"

#include <atomic>

class FHttpManager;
class IHttpTaskTimerHandle;

namespace UE::WasmHttp
{
	/** The word the HTTP thread sleeps on; the browser's main thread raises FetchWakeBit in it whenever a fetch moves */
	UE::Wasm::FWakeWord& GetWakeWord();

	/** The bit the browser's main thread raises in the wake word */
	inline constexpr uint32 FetchWakeBit = 1;

	/** Makes the fetch slot table for an HTTP thread that runs at most MaxConcurrentRequests requests at once, before any request */
	void InitSlots(int32 MaxConcurrentRequests);

	enum class EFetchUrl : uint8
	{
		Ok,
		Unsupported,	// a scheme other than http or https (data: and blob: go as they are), or no host
		TooLong,		// longer than libcurl takes
		Unreadable,		// the browser cannot parse it, or it holds credentials (fetch() refuses those)
		NotAllowed,		// the domain allowlist refuses the host the browser reads in it
	};

	/** The URL fetch() gets for Url, read as the browser reads it, on the calling thread (FWasmHttpRequest::StartThreadedRequest) */
	EFetchUrl ReadFetchUrl(const FString& Url, const FHttpManager& HttpManager, FString& OutFetchUrl);
}

/**
 * The web platform's HTTP request: the browser's fetch().
 *
 * The game thread and the HTTP thread are pthread Workers whose own event loops never run, so every fetch() is made on the
 * browser's main thread (an asynchronous proxy; nothing waits on the main thread). The main thread reports progress through a
 * slot in shared wasm memory and wakes the HTTP thread (UE::WasmHttp::GetWakeWord), which then reads the slot. As they arrive,
 * the HTTP thread asks the main thread (asynchronously again) to copy the response head and then the body, in pieces of at most
 * 4 MiB, into buffers it allocates; each piece goes to the receive stream or the payload. The main thread stops reading the body
 * while 8 MiB wait for the HTTP thread.
 *
 * The URL is checked as libcurl reads it: one without a scheme is sent as http://, and a request for a scheme other than http or
 * https (or data: and blob:, which only the browser loads), or with no host, fails as Other. A URL is never resolved against the
 * page's own address. The domain allowlist (http.ini [Online.HttpManager]), which the common code checks against the URL as it was
 * given, is checked again against the URL as the browser reads it, so it approves the host fetch() goes to.
 *
 * Timeouts, as on platforms whose HTTP library shows no connect step (Apple): fetch() shows nothing before the response head (no
 * connect, no upload progress), so until it arrives the request is bounded by the longer of HttpConnectionTimeout and its activity
 * timeout (the activity timeout alone when HttpConnectionTimeout is 0). A request without a body then fails as a ConnectionError,
 * as libcurl's connect timeout does (Other for a verb that is not safe to send again, below); one with a body fails as TimedOut, which the retry system does not send again, since the
 * browser does not say how much of the body went out. The activity timer (HttpActivityTimeout) starts at the response head.
 *
 * Every request is completed exactly once: the stage becomes Done, on the HTTP thread, when the transfer ends for any reason (the
 * fetch finished or failed, the start was refused, or AbortRequest ended it), and its outcome is fixed then.
 *
 * The browser applies its own rules: CORS for cross-origin URLs, redirects are followed, and headers the browser owns
 * (User-Agent, Content-Length, Host, ...) are not sent.
 *
 * A failure with no response is a ConnectionError only for a verb that is safe to send again (GET, HEAD, OPTIONS, PUT, DELETE);
 * any other verb reports Other. This differs from libcurl on purpose: fetch() cannot tell a request that never reached the server
 * from one the server answered but whose response the browser hid (CORS, mixed content, a refused port), and FHttpRetrySystem
 * always resends a ConnectionError, which must not happen to a request the server may already have processed.
 */
class FWasmHttpRequest : public FHttpRequestCommon
{
public:
	FWasmHttpRequest();
	virtual ~FWasmHttpRequest();

	//~ Begin IHttpBase Interface
	virtual TArray<FString> GetAllHeaders() const override;
	virtual FString GetContentType() const override;
	virtual uint64 GetContentLength() const override;
	virtual const TArray<uint8>& GetContent() const override;
	//~ End IHttpBase Interface

	//~ Begin IHttpRequest Interface
	virtual FString GetVerb() const override;
	virtual void SetVerb(const FString& InVerb) override;
	virtual void SetOption(const FName Option, const FString& OptionValue) override;
	virtual void SetContent(const TArray<uint8>& ContentPayload) override;
	virtual void SetContent(TArray<uint8>&& ContentPayload) override;
	virtual void SetContentAsString(const FString& ContentString) override;
	virtual bool SetContentAsStreamedFile(const FString& Filename) override;
	virtual bool SetContentFromStream(TSharedRef<FArchive, ESPMode::ThreadSafe> Stream) override;
	virtual void AppendToHeader(const FString& HeaderName, const FString& AdditionalHeaderValue) override;
	virtual bool ProcessRequest() override;
	virtual void Tick(float DeltaSeconds) override;
	//~ End IHttpRequest Interface

	//~ Begin FHttpRequestCommon threaded interface
	virtual bool StartThreadedRequest() override;
	virtual bool IsThreadedRequestComplete() override;
	virtual void TickThreadedRequest(float DeltaSeconds) override;
	virtual void FinishRequest() override;
	virtual void ClearInCaseOfRetry() override;
	//~ End FHttpRequestCommon threaded interface

protected:
	virtual bool SetupRequest() override;
	virtual void AbortRequest() override;
	virtual void CleanupRequest() override;
	virtual FHttpResponsePtr CreateResponse() override;
	virtual void MockResponseData() override;

private:
	/** Where the fetch is (only the HTTP thread moves it forward) */
	enum class EStage : uint8
	{
		Idle,		// not started
		Fetching,	// the main thread runs fetch(); the head, then the body in pieces, are copied over as they arrive
		Done,		// finished (bFetchSucceeded tells how)
	};

	/** What the main thread is copying for this request */
	enum class ECopy : uint8
	{
		None,
		Head,		// the effective URL and the headers
		Body,		// the next body bytes
	};

	/** The fetch() call this attempt makes, kept until a slot is free for it */
	struct FFetchStart;

	/** Takes a slot and asks the main thread to start the fetch; waits (true, PendingStart kept) while every slot is held */
	bool TryStartFetch();
	/** Moves the fetch forward from what the main thread wrote into the slot */
	void PollFetch();
	void PollFetchLocked(bool& bOutActivity);
	/** Ends the transfer with an UE::WasmHttp::EError (FinishRequest maps it to a failure reason) */
	void FailFetch(int32 Error);
	/** A start refused before fetch() runs: the HTTP manager completes the request with Reason */
	bool RefuseStart(EHttpFailureReason Reason);
	/** Clears everything one attempt sets (a new attempt, or a request PreProcess refuses) */
	void ResetAttempt();
	void StartCopy(ECopy Kind, int64 Size);
	/** The status, the effective URL and the headers, copied from the main thread */
	void ReadResponseHead(const TArray<uint8>& Head, int32 StatusCode);
	/** A piece of the body, to the receive stream or the payload; false when the stream refused it */
	bool DeliverBody(const uint8* Data, int32 Size);
	/** Hands the slot back; asks the main thread to drop the fetch when it is still running */
	void ReleaseSlot();
	void CheckProgressDelegate();
	/** No response head within the longer of HttpConnectionTimeout and the activity timeout after this attempt's start. HTTP thread */
	void StartConnectionTimeoutTimer(uint32 Attempt);
	void StopConnectionTimeoutTimer();
	void OnConnectionTimeout(uint32 Attempt, float TimeoutSeconds);

	FString Verb;
	/** The URL fetch() gets, as the browser reads it (set by StartThreadedRequest) */
	FString FetchUrl;
	/** The archive behind a streamed request body (SetContentFromStream, SetContentAsStreamedFile), to see a failed read */
	TSharedPtr<FArchive, ESPMode::ThreadSafe> StreamSource;
	/** The file SetContentAsStreamedFile names: opened when each attempt is set up and closed when the request ends */
	FString StreamedFilename;
	/** The fetch() waiting for a free slot (HTTP thread) */
	TSharedPtr<FFetchStart> PendingStart;

	/** The slot in shared memory that the main thread writes (INDEX_NONE when none is held) */
	int32 SlotIndex = INDEX_NONE;
	int32 SlotGeneration = 0;
	FCriticalSection SlotLock;

	std::atomic<EStage> Stage = EStage::Idle;
	/** AbortRequest ended the transfer (a cancel or a timeout), as opposed to the fetch ending by itself */
	bool bEndedByAbort = false;
	bool bFetchSucceeded = false;
	int32 FetchError = 0;
	/** The server answered (the main thread reported its status), whether or not the head was copied over */
	bool bAnswered = false;
	int32 AnsweredStatus = 0;
	int32 LastPhase = -1;

	/** The request body's size, recorded when the fetch starts (progress reports it; fetch() shows no upload progress) */
	std::atomic<uint64> BytesSent = 0;
	/** The response head arrived: PollFetch starts the activity timer once SlotLock is released */
	bool bStartActivityTimerAfterPoll = false;
	/** Counts the fetches this request started, so a connection timer left from an earlier attempt does nothing */
	std::atomic<uint32> AttemptSerial = 0;
	/** The connection timer of the attempt in flight. HTTP thread */
	TSharedPtr<IHttpTaskTimerHandle> ConnectionTimeoutHandle;

	/** The copy in flight and its buffer (shared with the copy task, which may outlive this request) */
	ECopy CopyInFlight = ECopy::None;
	int32 CopySeqSeen = 0;
	TSharedPtr<TArray<uint8>, ESPMode::ThreadSafe> CopyBuffer;
	bool bHeadReceived = false;
	int64 BodyConsumed = 0;

	std::atomic<uint64> BytesReceived = 0;
	uint64 LastReportedBytesReceived = 0;
	uint64 LastReportedBytesSent = 0;
};

/**
 * The web platform's HTTP response
 */
class FWasmHttpResponse : public FHttpResponseCommon
{
public:
	FWasmHttpResponse(const FWasmHttpRequest& InRequest);

	//~ Begin IHttpBase Interface
	virtual TArray<FString> GetAllHeaders() const override;
	virtual FString GetContentType() const override;
	virtual uint64 GetContentLength() const override;
	//~ End IHttpBase Interface

private:
	friend class FWasmHttpRequest;

	/** Set on the HTTP thread (the header, or the bytes received once the body ends) while GetContentLength may be called elsewhere */
	std::atomic<uint64> ContentLength = 0;
	bool bContentLengthFromHeader = false;
};
