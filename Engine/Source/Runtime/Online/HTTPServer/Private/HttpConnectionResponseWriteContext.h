// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "HttpConnectionContext.h"
#include "HttpServerHttpVersion.h"
#include "HttpServerResponse.h"


class FArchive;
class FSocket;

DECLARE_LOG_CATEGORY_EXTERN(LogHttpConnectionResponseWriteContext, Log, All);

struct FHttpConnectionResponseWriteContext final : public FHttpConnectionContext
{
public:

	/**
	 * Constructor
	 *
	 * @param InSocket The underlying connection
	 */
	FHttpConnectionResponseWriteContext(FSocket* InSocket);

	/**
     * Writes to the connection
	 *
	 * @param DeltaTime The elapsed time since the last invocation
	 * @return The state of the write context
     */
	EHttpConnectionContextState WriteStream(float DeltaTime);

	/**
	 * Resets the internal state.  
	 * Should be called before every write.
	 *
	 * @param Response The response to be written
	 * @param bIsHeadRequest Whether the response answers a HEAD request
	 */
	void ResetContext(TUniquePtr<FHttpServerResponse>&& Response, bool bIsHeadRequest = false);

	/**
	 * Determines whether a BodyStream archive can be streamed: a loading archive with no error,
	 * a known size, and a position within it
	 */
	static bool IsReadableBodyStream(FArchive& Archive);

	/** Describes the state IsReadableBodyStream checks, for logs. Reads the position and size only of a loading archive. */
	static FString DescribeBodyStream(FArchive& Archive);

	/**
	 * Determines whether a response sets BodyStream together with Body, response flags or StreamingBodyQueue,
	 * which cannot be framed together
	 */
	static bool IsBodyStreamCombinedWithOtherBody(const FHttpServerResponse& InResponse);

	/**
	 * Determines whether the response uses repeated FHttpResultCallback invocations before the next read or close.
	 *
	 * @return true if there are multiple writes expected
	 */
	bool IsMultipleWriteStream() const { return Response.IsValid() && EnumHasAnyFlags(Response->Flags, EHttpServerResponseFlags::MultipleWriteStream); }

	/**
	 * Determines whether the response expects more stream writes or a final response after informational headers.
	 *
	 * @return true if there are more writes
	 */
	// ResetContext clears streaming flags for NoBody framing, so this query needs no request method.
	bool HasAdditionalWrites() const { return Response.IsValid() && HasAdditionalWrites(*Response, false); }

	static bool HasAdditionalWrites(const FHttpServerResponse& InResponse, bool bIsHeadRequest);

	/**
	 * Determines whether the current response cannot include content, so a `SkipHeaderWrite` continuation has no stream to extend.
	 *
	 * @return true if the response is framed without content
	 */
	bool IsBodyless() const { return Framing == EHttpResponseFraming::NoBody; }

	static bool IsBodyless(const FHttpServerResponse& InResponse, bool bIsHeadRequest);

	/**
	 * Determine if the connection should be destroyed once this response finishes writing.
	 *
	 * @return true if the current response carries the `CloseAfterWrite` flag
	 */
	bool ShouldCloseAfterWrite() const { return Response.IsValid() && EnumHasAnyFlags(Response->Flags, EHttpServerResponseFlags::CloseAfterWrite); }

	/**
	 * Returns true iff the response would be framed by connection close - i.e. a streaming response that can include content
	 * on a non-HTTP/1.1 peer where `Transfer-Encoding: chunked` is forbidden by RFC 9112 section 6.1. HEAD, 1xx, 204, 205 and 304 responses never qualify. The
	 * connection must close at end-of-stream for the client to delineate end-of-message; callers
	 * (specifically `FHttpConnection::BeginWrite`) use this to override `bKeepAlive` and emit the
	 * matching `Connection: close` response header before any body bytes are written.
	 */
	static bool ResponseForcesConnectionClose(const FHttpServerResponse& InResponse, bool bIsHeadRequest);

private:

	/**
	 * The on-the-wire framing decision for the current response. Chosen in `ResetContext` from
	 * the response status, request method, flags, and HTTP version; persisted across `SkipHeaderWrite` continuation
	 * writes so the same stream keeps a consistent framing across every callback re-invocation.
	 */
	enum class EHttpResponseFraming : uint8
	{
		/** No framing decided yet (only valid before the first `ResetContext`). */
		None,
		/** Response that cannot include content (HEAD, 1xx, 204, 205, and 304), framed by its headers alone. */
		NoBody,
		/** Single-shot response framed with a `Content-Length` header. */
		ContentLength,
		/** Streaming response framed with `Transfer-Encoding: chunked` (HTTP/1.1+). */
		Chunked,
		/**
		 * Streaming response framed by connection close (RFC 9112 section 6.3 rule 8). Used for HTTP/1.0
		 * peers where `Transfer-Encoding: chunked` is forbidden by RFC 9112 section 6.1; the response
		 * carries `Connection: close` to signal the framing intent to the client.
		 */
		CloseDelimited,
	};

	/**
	 * Writes the caller-supplied Bytes up to BytesLen as permitted by the socket
	 *
     * @param  Bytes The bytes to write
	 * @param  The desired number of bytes to write
	 * @param  OutBytesWritten The number of bytes actually written
	 * @return true if the write was successful, false otherwise
	 */
	bool WriteBytes(const uint8* Bytes, int32 BytesLen, int32 &OutBytesWritten);

	/**
	 * Writes any remaining unsent bytes of `Buffer`, advancing `InOutBytesWritten` by the amount
	 * actually written. No-ops when the buffer is already drained, so callers can invoke this
	 * unconditionally on every tick.
	 *
	 * @param  Buffer            The buffer to drain
	 * @param  InOutBytesWritten The bytes-already-written counter; advanced on success
	 * @return                   true on success (including no-op), false on a socket-send failure
	 */
	bool WriteRemainingBytes(const TArray<uint8>& Buffer, int32& InOutBytesWritten);


	/**
	 * Determines whether the header has been completely written
	 * @return true if the header has been completely written, false otherwise
	 */
	bool IsWriteHeaderComplete() const;

	/**
	 * Determines whether the body has been completely written
	 * @return true if the body has been completely written, false otherwise
	 */
	bool IsWriteBodyComplete() const;

	/**
	 * Creates a UTF8-serialized HTTP header in byte representation
	 *
	 * @param  HttpVersion  The HTTP version
	 * @param  ResponseCode The HTTP response code
	 * @param  HeadersMap   The associative header key to values map
	 * @return              The UTF8-encoded byte representation
	 */
	static TArray<uint8> SerializeHeadersUtf8(HttpVersion::EHttpServerHttpVersion HttpVersion, EHttpServerResponseCodes ResponseCode, const TMap<FString, TArray<FString>>& HeadersMap);

	/**
	 * Selects the framing for an outbound response from its status, request method, flags, and HTTP version. Single source of
	 * truth: `ResetContext` calls this to set up the write pipeline, and `ResponseForcesConnectionClose`
	 * is the entry point for `FHttpConnection::BeginWrite`'s `bKeepAlive` coupling. Pure function.
	 *
	 * @param InResponse The response whose status, flags, and HTTP version select the framing
	 * @param bIsHeadRequest Whether the response answers a HEAD request
	 * @return NoBody for HEAD and bodyless status codes, Chunked for HTTP/1.1 streaming, CloseDelimited for other streaming responses, or ContentLength for finite bodies
	 */
	static EHttpResponseFraming DetermineFraming(const FHttpServerResponse& InResponse, bool bIsHeadRequest);

	/**
	 * Wraps the given bytes in a `Transfer-Encoding: chunked` envelope - `<hex-size>\r\n<bytes>\r\n` -
	 * returning the wrapped form. Empty input yields empty output so opening-only streaming responses
	 * (the SSE empty first write) produce no on-the-wire chunk.
	 */
	static TArray<uint8> WrapBytesAsChunk(TArrayView<const uint8> ChunkData);

	/**
	 * Appends the chunked-transfer terminator `0\r\n\r\n` to `InResponse.Body`. Called from
	 * `WriteStream`'s final-write branch, gated on `Framing == Chunked && !HasAdditionalWrites()`,
	 * which covers both the `MultipleWriteStream` terminal write and the `StreamingBodyQueue`
	 * end-of-stream drain (queue empty after `StreamingBodyComplete=true`).
	 */
	static void AppendChunkedTerminator(FHttpServerResponse& InResponse);

	/**
	 * Replaces the completed body with one batch of queued streaming chunks, each wrapped in the chunked envelope when `Framing == Chunked`.
	 * The batch stops once its budget of `StreamingBatchTargetBytes` is spent, charging each chunk its framed bytes and at least one, so it holds at most one framed chunk beyond that target.
	 *
	 * @return true if at least one chunk was dequeued
	 */
	bool FillStreamingBodyBatch();

	/** Matches the read path's 64 KiB receive buffer, so each `WriteStream` call fills at most one new batch of about that size after it finishes any earlier batch. */
	static constexpr int32 StreamingBatchTargetBytes = 64 * 1024;

	/**
	 * Writes the headers and then the `BodyStream` body, reading the next chunk from the archive
	 * only once the previous one has been sent, until the socket back-pressures, the per-call chunk
	 * limit is reached or the body ends.
	 *
	 * @return The state of the write context
	 */
	EHttpConnectionContextState WriteBodyStream();

private:

	/** The underlying connection */
	FSocket* Socket;
	/** The response to write */
	TUniquePtr<FHttpServerResponse> Response;
	/** State  */
	TArray<uint8> HeaderBytes;
	/** The total number of header bytes written */
	int32 HeaderBytesWritten = 0;
	/** The total number of body bytes written */
	int32 BodyBytesWritten = 0;
	/** For a queue response without an initial body, defer sending headers until the first chunk arrives or the producer completes */
	bool bStreamingHeadersPending = false;
	/** Framing for the current response, chosen in `ResetContext`. */
	EHttpResponseFraming Framing = EHttpResponseFraming::None;
	/** True once the chunked terminator (`0\r\n\r\n`) has been appended to `Response->Body`. */
	bool bChunkedTerminatorAppended = false;
	/** The last chunk read from `BodyStream`; `BodyBytesWritten` counts its bytes sent. */
	TArray<uint8> BodyStreamChunk;
	/** The position in `BodyStream` the body starts at. */
	int64 BodyStreamStart = 0;
	/** The number of bytes to send from `BodyStream`, or INDEX_NONE if the archive cannot be streamed. */
	int64 BodyStreamSize = 0;
	/** The number of bytes read from `BodyStream` so far. */
	int64 BodyStreamBytesRead = 0;
};