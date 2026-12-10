// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HttpConnectionResponseWriteContext.h"
#include "HttpServerResponse.h"
#include "HttpServerHttpVersion.h"
#include "HttpServerConstantsPrivate.h"
#include "Containers/UnrealString.h"
#include "Math/UnrealMathUtility.h"
#include "Serialization/Archive.h"
#include "Sockets.h"
#include "SocketSubsystem.h"

DEFINE_LOG_CATEGORY(LogHttpConnectionResponseWriteContext);

FHttpConnectionResponseWriteContext::FHttpConnectionResponseWriteContext(FSocket* InSocket)
	: Socket(InSocket)
{
}

void FHttpConnectionResponseWriteContext::ResetContext(TUniquePtr<FHttpServerResponse>&& Resp, bool bIsHeadRequest)
{
	Response = MoveTemp(Resp);
	ElapsedIdleTime = 0.0f;
	ErrorBuilder.Empty();

	HeaderBytesWritten = 0;
	BodyBytesWritten = 0;
	HeaderBytes.Empty();
	bStreamingHeadersPending = false;
	BodyStreamChunk.Empty();
	BodyStreamStart = 0;
	BodyStreamSize = 0;
	BodyStreamBytesRead = 0;

	if (Response)
	{
		if (Response->BodyStream.IsValid())
		{
			FArchive& Archive = *Response->BodyStream;
			if (IsReadableBodyStream(Archive))
			{
				BodyStreamStart = Archive.Tell();
				BodyStreamSize = Archive.TotalSize() - BodyStreamStart;
			}
			else
			{
				BodyStreamSize = INDEX_NONE;
			}
		}

		const bool bSkipHeaders = EnumHasAnyFlags(Response->Flags, EHttpServerResponseFlags::SkipHeaderWrite);

		if (bSkipHeaders)
		{
			// Continuation write of an existing stream: body only. `HeaderBytes` stays empty so
			// `IsWriteHeaderComplete` returns true immediately and `WriteStream` proceeds to the body.
			// `Framing` and `bChunkedTerminatorAppended` are preserved from the prior `ResetContext` -
			// a continuation inherits framing from the response that opened the stream. The chunked
			// terminator is emitted by `WriteStream` on the final write (`!HasAdditionalWrites`).
			ensureMsgf(Framing != EHttpResponseFraming::None,
				TEXT("SkipHeaderWrite continuation without a prior opener: framing inheritance contract violated"));
			if (Framing == EHttpResponseFraming::Chunked)
			{
				Response->Body = WrapBytesAsChunk(Response->Body);
			}
		}
		else
		{
			Framing = DetermineFraming(*Response, bIsHeadRequest);
			bChunkedTerminatorAppended = false;

			switch (Framing)
			{
			case EHttpResponseFraming::NoBody:
				Response->Headers.Remove(UE_HTTP_SERVER_HEADER_KEYS_TRANSFER_ENCODING);
				if (static_cast<uint16>(Response->Code) < 200 || Response->Code == EHttpServerResponseCodes::NoContent)
				{
					Response->Headers.Remove(UE_HTTP_SERVER_HEADER_KEYS_CONTENT_LENGTH);
				}
				else if (Response->Code == EHttpServerResponseCodes::ResetContent)
				{
					Response->Headers.Add(UE_HTTP_SERVER_HEADER_KEYS_CONTENT_LENGTH, { TEXT("0") });
				}
				else if (bIsHeadRequest && Response->Code != EHttpServerResponseCodes::NotModified && Response->BodyStream.IsValid())
				{
					Response->Headers.Add(UE_HTTP_SERVER_HEADER_KEYS_CONTENT_LENGTH, { LexToString(BodyStreamSize) });
				}
				else if (bIsHeadRequest && Response->Code != EHttpServerResponseCodes::NotModified && !Response->StreamingBodyQueue.IsValid() && !EnumHasAnyFlags(Response->Flags, EHttpServerResponseFlags::MultipleWriteStream) && !Response->Body.IsEmpty())
				{
					Response->Headers.Add(UE_HTTP_SERVER_HEADER_KEYS_CONTENT_LENGTH, { FString::FromInt(Response->Body.Num()) });
				}
				Response->Body.Empty();
				Response->BodyStream.Reset();
				Response->StreamingBodyQueue.Reset();
				Response->StreamingBodyComplete.Reset();
				// Only `CloseAfterWrite` survives: it still tells `CompleteWrite` to close the connection.
				Response->Flags &= EHttpServerResponseFlags::CloseAfterWrite;
				HeaderBytes.Append(SerializeHeadersUtf8(Response->HttpVersion, Response->Code, Response->Headers));
				break;

			case EHttpResponseFraming::Chunked:
				// Streaming on HTTP/1.1+: emit `Transfer-Encoding: chunked`, wrap any preloaded body,
				// defer header serialization for a queue response without an initial body so headers wait for the first chunk.
				Response->Headers.Remove(UE_HTTP_SERVER_HEADER_KEYS_CONTENT_LENGTH);
				Response->Headers.Add(UE_HTTP_SERVER_HEADER_KEYS_TRANSFER_ENCODING, { UE_HTTP_SERVER_HEADER_VALUES_CHUNKED });
				Response->Body = WrapBytesAsChunk(Response->Body);
				if (Response->StreamingBodyQueue.IsValid() && Response->Body.IsEmpty())
				{
					bStreamingHeadersPending = true;
				}
				else
				{
					HeaderBytes.Append(SerializeHeadersUtf8(Response->HttpVersion, Response->Code, Response->Headers));
				}
				break;

			case EHttpResponseFraming::CloseDelimited:
				Response->Headers.Remove(UE_HTTP_SERVER_HEADER_KEYS_CONTENT_LENGTH);
				Response->Headers.Remove(UE_HTTP_SERVER_HEADER_KEYS_TRANSFER_ENCODING);
				// Streaming on a pre-HTTP/1.1 peer where chunked is forbidden by RFC 9112 section 6.1.
				// `Connection: close` is added by `FHttpConnection::BeginWrite` together with
				// flipping `bKeepAlive=false`, so the framing decision and the connection lifecycle
				// stay coupled at a single call site.
				if (Response->StreamingBodyQueue.IsValid() && Response->Body.IsEmpty())
				{
					bStreamingHeadersPending = true;
				}
				else
				{
					HeaderBytes.Append(SerializeHeadersUtf8(Response->HttpVersion, Response->Code, Response->Headers));
				}
				break;

			case EHttpResponseFraming::ContentLength:
			default:
				{
					// Non-streaming response: include `Content-Length` and serialize headers now.
					Response->Headers.Remove(UE_HTTP_SERVER_HEADER_KEYS_TRANSFER_ENCODING);
					const int64 ContentLength = Response->BodyStream.IsValid() ? BodyStreamSize : Response->Body.Num();
					TArray<FString> ContentLengthValue = { LexToString(ContentLength) };
					Response->Headers.Add(UE_HTTP_SERVER_HEADER_KEYS_CONTENT_LENGTH, MoveTemp(ContentLengthValue));
					HeaderBytes.Append(SerializeHeadersUtf8(Response->HttpVersion, Response->Code, Response->Headers));
				}
				break;
			}
		}

		UE_LOGF(LogHttpConnectionResponseWriteContext, Verbose,
			"ResetContext framing=%d (HttpVersion=%ls, Flags=0x%x)",
			static_cast<int>(Framing), *HttpVersion::ToString(Response->HttpVersion),
			static_cast<uint32>(Response->Flags));
	}
}

bool FHttpConnectionResponseWriteContext::IsReadableBodyStream(FArchive& Archive)
{
	// Some saving archives do not implement Tell, so it is only called on a loading archive.
	if (!Archive.IsLoading() || Archive.IsError())
	{
		return false;
	}
	const int64 TotalSize = Archive.TotalSize();
	const int64 Position = Archive.Tell();
	return TotalSize >= 0 && Position >= 0 && Position <= TotalSize;
}

FString FHttpConnectionResponseWriteContext::DescribeBodyStream(FArchive& Archive)
{
	if (!Archive.IsLoading())
	{
		return TEXT("IsLoading=0");
	}
	return FString::Printf(TEXT("IsLoading=1 IsError=%d Tell=%lld TotalSize=%lld"), Archive.IsError() ? 1 : 0, Archive.Tell(), Archive.TotalSize());
}

bool FHttpConnectionResponseWriteContext::IsBodyStreamCombinedWithOtherBody(const FHttpServerResponse& InResponse)
{
	return InResponse.BodyStream.IsValid()
		&& (!InResponse.Body.IsEmpty() || (InResponse.Flags & ~EHttpServerResponseFlags::CloseAfterWrite) != EHttpServerResponseFlags::None || InResponse.StreamingBodyQueue.IsValid());
}

bool FHttpConnectionResponseWriteContext::HasAdditionalWrites(const FHttpServerResponse& InResponse, bool bIsHeadRequest)
{
	const bool bStreamContinues = EnumHasAllFlags(InResponse.Flags, EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites);
	// A continuation never sends its status line and inherits its opener's framing, so its own status cannot end the stream.
	if (EnumHasAnyFlags(InResponse.Flags, EHttpServerResponseFlags::SkipHeaderWrite))
	{
		return bStreamContinues;
	}
	const uint16 ResponseCode = static_cast<uint16>(InResponse.Code);
	return (ResponseCode >= 100 && ResponseCode < 200 && InResponse.Code != EHttpServerResponseCodes::SwitchProtocol) || (DetermineFraming(InResponse, bIsHeadRequest) != EHttpResponseFraming::NoBody && bStreamContinues);
}

bool FHttpConnectionResponseWriteContext::IsBodyless(const FHttpServerResponse& InResponse, bool bIsHeadRequest)
{
	return DetermineFraming(InResponse, bIsHeadRequest) == EHttpResponseFraming::NoBody;
}

bool FHttpConnectionResponseWriteContext::ResponseForcesConnectionClose(const FHttpServerResponse& InResponse, bool bIsHeadRequest)
{
	return DetermineFraming(InResponse, bIsHeadRequest) == EHttpResponseFraming::CloseDelimited;
}

FHttpConnectionResponseWriteContext::EHttpResponseFraming FHttpConnectionResponseWriteContext::DetermineFraming(const FHttpServerResponse& InResponse, bool bIsHeadRequest)
{
	const uint16 ResponseCode = static_cast<uint16>(InResponse.Code);
	if (bIsHeadRequest || (ResponseCode >= 100 && ResponseCode < 200) || InResponse.Code == EHttpServerResponseCodes::NoContent || InResponse.Code == EHttpServerResponseCodes::ResetContent || InResponse.Code == EHttpServerResponseCodes::NotModified)
	{
		return EHttpResponseFraming::NoBody;
	}

	// The archive's size is known up front, so it can be framed by Content-Length on any HTTP version.
	if (InResponse.BodyStream.IsValid())
	{
		return EHttpResponseFraming::ContentLength;
	}

	const bool bIsStreaming = EnumHasAnyFlags(InResponse.Flags, EHttpServerResponseFlags::MultipleWriteStream)
		|| InResponse.StreamingBodyQueue.IsValid();
	if (!bIsStreaming)
	{
		return EHttpResponseFraming::ContentLength;
	}
	// RFC 9112 section 6.1 forbids `Transfer-Encoding: chunked` below HTTP/1.1. Fall back to close-delimited
	// framing (RFC 9112 section 6.3 rule 8) for older peers; `HTTP_VERSION_UNKNOWN` takes the conservative
	// route too.
	return InResponse.HttpVersion == HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1
		? EHttpResponseFraming::Chunked
		: EHttpResponseFraming::CloseDelimited;
}

EHttpConnectionContextState FHttpConnectionResponseWriteContext::WriteStream(float DeltaTime)
{
	// A write timeout measures stalled socket bytes, so a tick that starts with nothing pending, such as a producer wait, does not count toward it.
	if (HeaderBytesWritten < HeaderBytes.Num() || BodyBytesWritten < (Response->BodyStream.IsValid() ? BodyStreamChunk.Num() : Response->Body.Num()))
	{
		ElapsedIdleTime += DeltaTime;
	}
	// Sampling completion before draining prevents a producer from enqueueing a final chunk between an empty dequeue and a later completion sample that would terminate the stream.
	const bool bStreamingBodyComplete = Response->StreamingBodyComplete.IsValid() && Response->StreamingBodyComplete->Load();

	if (Response->BodyStream.IsValid())
	{
		return WriteBodyStream();
	}

	// -----------------------------------------------------------------------
	// Streaming body: defer headers until first chunk, then send deferred headers
	// -----------------------------------------------------------------------
	bool bBatchFilled = false;
	if (bStreamingHeadersPending && Response->StreamingBodyQueue.IsValid())
	{
		if (FillStreamingBodyBatch())
		{
			// First chunk arrived - serialize headers now and start the body with the first batch.
			HeaderBytes.Append(SerializeHeadersUtf8(Response->HttpVersion, Response->Code, Response->Headers));
			bStreamingHeadersPending = false;
			bBatchFilled = true;
		}
		else if (bStreamingBodyComplete)
		{
			// Producer signaled completion without ever enqueuing a chunk: serialize headers now so
			// `WriteStream` can flush an empty body (chunked terminator only). Without this branch
			// `IsWriteHeaderComplete` would stay false forever and the completed stream would remain open.
			HeaderBytes.Append(SerializeHeadersUtf8(Response->HttpVersion, Response->Code, Response->Headers));
			bStreamingHeadersPending = false;
			UE_LOGF(LogHttpConnectionResponseWriteContext, Verbose, "Streaming queue complete with empty queue: flushing headers + terminator only");
		}
	}

	// -----------------------------------------------------------------------
	// Drain headers, then body, off the same socket-write pipeline.
	// -----------------------------------------------------------------------
	if (!WriteRemainingBytes(HeaderBytes, HeaderBytesWritten))
	{
		AddError(UE_HTTP_SERVER_ERROR_STR_SOCKET_SEND_FAILURE);
		return EHttpConnectionContextState::Error;
	}

	if (IsWriteHeaderComplete() && !WriteRemainingBytes(Response->Body, BodyBytesWritten))
	{
		AddError(UE_HTTP_SERVER_ERROR_STR_SOCKET_SEND_FAILURE);
		return EHttpConnectionContextState::Error;
	}

	// One batch for each call keeps a fast producer from holding the tick, and later ticks send the rest.
	if (!bBatchFilled && IsWriteHeaderComplete() && IsWriteBodyComplete() && Response->StreamingBodyQueue.IsValid() && FillStreamingBodyBatch())
	{
		if (!WriteRemainingBytes(Response->Body, BodyBytesWritten))
		{
			AddError(UE_HTTP_SERVER_ERROR_STR_SOCKET_SEND_FAILURE);
			return EHttpConnectionContextState::Error;
		}
	}

	if (Response->StreamingBodyQueue.IsValid() && IsWriteBodyComplete())
	{
		Response->Body.Empty();
		BodyBytesWritten = 0;
		// A write timeout measures stalled socket bytes, not queued empty chunks or a producer wait.
		if (bStreamingHeadersPending || IsWriteHeaderComplete())
		{
			ElapsedIdleTime = 0.0f;
		}
	}

	if (IsWriteHeaderComplete() && IsWriteBodyComplete())
	{
		// If streaming is in progress, stay in Continue until all chunks are enqueued and written; a completed producer can still have chunks beyond this call's batch.
		if (Response->StreamingBodyQueue.IsValid() && (!bStreamingBodyComplete || !Response->StreamingBodyQueue->IsEmpty()))
		{
			return EHttpConnectionContextState::Continue;
		}
		// Final write of a chunked stream: emit the terminator (`0\r\n\r\n`) once and flush it below.
		// `HasAdditionalWrites` is true on the opening / intermediate
		// responses of a stream (`MultipleWriteStream | HasAdditionalWrites`), so the terminator
		// only fires when the caller signals "this is the last response" by clearing that flag.
		// `StreamingBodyQueue` responses that set the flag stay open across queue drains until a
		// subsequent callback response clears it.
		if (Framing == EHttpResponseFraming::Chunked && !HasAdditionalWrites() && !bChunkedTerminatorAppended)
		{
			AppendChunkedTerminator(*Response);
			bChunkedTerminatorAppended = true;
			UE_LOGF(LogHttpConnectionResponseWriteContext, Verbose, "Chunked terminator appended (final write)");
			// Flush the terminator on this same tick so a caller that drives one `WriteStream` per
			// completion signal (queue drained + `StreamingBodyComplete=true`) observes `Done`
			// immediately. Only stay in `Continue` if the socket back-pressures the terminator.
			if (!WriteRemainingBytes(Response->Body, BodyBytesWritten))
			{
				AddError(UE_HTTP_SERVER_ERROR_STR_SOCKET_SEND_FAILURE);
				return EHttpConnectionContextState::Error;
			}
			if (!IsWriteBodyComplete())
			{
				return EHttpConnectionContextState::Continue;
			}
		}
		ensure(BodyBytesWritten+HeaderBytesWritten == HeaderBytes.Num()+Response->Body.Num());
		return EHttpConnectionContextState::Done;
	}

	return EHttpConnectionContextState::Continue;
}

EHttpConnectionContextState FHttpConnectionResponseWriteContext::WriteBodyStream()
{
	if (BodyStreamSize < 0)
	{
		AddError(UE_HTTP_SERVER_ERROR_STR_INVALID_BODY_STREAM);
		return EHttpConnectionContextState::Error;
	}

	if (!WriteRemainingBytes(HeaderBytes, HeaderBytesWritten))
	{
		AddError(UE_HTTP_SERVER_ERROR_STR_SOCKET_SEND_FAILURE);
		return EHttpConnectionContextState::Error;
	}
	if (!IsWriteHeaderComplete())
	{
		return EHttpConnectionContextState::Continue;
	}

	// Large enough to amortize the per-read cost of file archives, small enough that a connection holds
	// no more than this much of the body in memory.
	constexpr int64 MaxChunkSize = 64 * 1024;
	// The archive is read on the thread that ticks the server, so a fast client must not keep that
	// thread reading for the whole body in one tick.
	constexpr int32 MaxChunksPerWrite = 16;

	FArchive& Archive = *Response->BodyStream;
	for (int32 ChunksRead = 0; ; ++ChunksRead)
	{
		if (!WriteRemainingBytes(BodyStreamChunk, BodyBytesWritten))
		{
			AddError(UE_HTTP_SERVER_ERROR_STR_SOCKET_SEND_FAILURE);
			return EHttpConnectionContextState::Error;
		}
		if (BodyBytesWritten < BodyStreamChunk.Num())
		{
			return EHttpConnectionContextState::Continue;
		}

		const int64 RemainingBytes = BodyStreamSize - BodyStreamBytesRead;
		if (RemainingBytes <= 0)
		{
			break;
		}
		if (ChunksRead >= MaxChunksPerWrite)
		{
			return EHttpConnectionContextState::Continue;
		}

		// A cursor that is not where the last read left it means something else read or seeked the
		// archive. Checked before the read too, because some archives assert on a read past their end.
		const int64 ExpectedPosition = BodyStreamStart + BodyStreamBytesRead;
		const int32 ChunkSize = static_cast<int32>(FMath::Min(RemainingBytes, MaxChunkSize));
		bool bReadFailed = Archive.Tell() != ExpectedPosition;
		if (!bReadFailed)
		{
			BodyStreamChunk.SetNumUninitialized(ChunkSize, EAllowShrinking::No);
			Archive.Serialize(BodyStreamChunk.GetData(), ChunkSize);
			bReadFailed = Archive.IsError() || Archive.Tell() != ExpectedPosition + ChunkSize;
		}
		if (bReadFailed)
		{
			// The Content-Length is already on the wire, so the only way to tell the client the body is
			// incomplete is to close the connection before sending all of it.
			UE_LOGF(LogHttpConnectionResponseWriteContext, Warning, "Body stream read failed or the archive was moved by another reader after %lld/%lld bytes", BodyStreamBytesRead, BodyStreamSize);
			AddError(UE_HTTP_SERVER_ERROR_STR_BODY_STREAM_READ_FAILURE);
			return EHttpConnectionContextState::Error;
		}
		BodyStreamBytesRead += ChunkSize;
		BodyBytesWritten = 0;
	}

	// Release the archive now rather than at the next response, so a file it reads from is closed.
	Response->BodyStream.Reset();
	BodyStreamChunk.Empty();
	return EHttpConnectionContextState::Done;
}

bool FHttpConnectionResponseWriteContext::WriteRemainingBytes(const TArray<uint8>& Buffer, int32& InOutBytesWritten)
{
	if (InOutBytesWritten >= Buffer.Num())
	{
		return true;
	}
	const uint8* DataOffset = Buffer.GetData() + InOutBytesWritten;
	const int32 DataLen = Buffer.Num() - InOutBytesWritten;
	int32 BytesWritten = 0;
	if (!WriteBytes(DataOffset, DataLen, BytesWritten))
	{
		return false;
	}
	InOutBytesWritten += BytesWritten;
	return true;
}

bool FHttpConnectionResponseWriteContext::WriteBytes(const uint8* Bytes, int32 BytesLen, int32 &OutBytesWritten)
{
	OutBytesWritten = 0;
	bool bWriteSuccess = Socket->Send(Bytes, BytesLen, OutBytesWritten);
	if (!bWriteSuccess)
	{
		ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		const ESocketErrors Err = SocketSubsystem->GetLastErrorCode();
		if (Err == SE_EWOULDBLOCK || Err == SE_TRY_AGAIN)
		{
			bWriteSuccess = true;
			OutBytesWritten = 0;
		}
		else
		{
			UE_LOGF(LogHttpConnectionResponseWriteContext, Warning, "WriteBytes sent %d/%d bytes", OutBytesWritten, BytesLen);
		}
	}

	if (OutBytesWritten > 0)
	{
		UE_LOGF(LogHttpConnectionResponseWriteContext, Verbose,
			"ElapsedIdleTime\t %f", ElapsedIdleTime);
		ElapsedIdleTime = 0.0f;
	}

	return bWriteSuccess;
}

bool FHttpConnectionResponseWriteContext::IsWriteHeaderComplete() const
{
	if (bStreamingHeadersPending)
	{
		return false;
	}
	return HeaderBytesWritten >= HeaderBytes.Num();
}

bool FHttpConnectionResponseWriteContext::IsWriteBodyComplete() const
{
	check(Response);
	return BodyBytesWritten >= Response->Body.Num();
}

TArray<uint8> FHttpConnectionResponseWriteContext::SerializeHeadersUtf8(HttpVersion::EHttpServerHttpVersion HttpVersion, EHttpServerResponseCodes ResponseCode, const TMap<FString, TArray<FString>>& HeadersMap)
{
	FString ResponseHeaderStr = FString::Printf(TEXT("%s %d\r\n"),  *HttpVersion::ToString(HttpVersion), static_cast<int16>(ResponseCode));

	for (const auto& KeyValuePair : HeadersMap)
	{
		const FString& HeaderKey = KeyValuePair.Key;
		const TArray<FString>& HeaderValues = KeyValuePair.Value;
		for (const auto& HeaderValue : HeaderValues)
		{
			const FString HeaderItem = FString::Printf(TEXT("%s: %s\r\n"), *HeaderKey, *HeaderValue);
			ResponseHeaderStr.Append(HeaderItem);
		}
	}
	ResponseHeaderStr.Append(TEXT("\r\n"));

	TArray<uint8> HeaderRawBytes;
	FTCHARToUTF8 HeaderUtf8(*ResponseHeaderStr);
	const uint8* HeaderUtf8Bytes = reinterpret_cast<const uint8*>(HeaderUtf8.Get());
	HeaderRawBytes.Append(HeaderUtf8Bytes, HeaderUtf8.Length());
	return HeaderRawBytes;
}

TArray<uint8> FHttpConnectionResponseWriteContext::WrapBytesAsChunk(TArrayView<const uint8> ChunkData)
{
	if (ChunkData.IsEmpty())
	{
		return {};
	}

	const FString ChunkHeaderStr = FString::Printf(TEXT("%X\r\n"), ChunkData.Num());
	FTCHARToUTF8 ChunkHeaderUtf8(*ChunkHeaderStr);

	TArray<uint8> Wrapped;
	Wrapped.Reserve(ChunkHeaderUtf8.Length() + ChunkData.Num() + 2);
	Wrapped.Append(reinterpret_cast<const uint8*>(ChunkHeaderUtf8.Get()), ChunkHeaderUtf8.Length());
	Wrapped.Append(ChunkData.GetData(), ChunkData.Num());
	Wrapped.Add(static_cast<uint8>('\r'));
	Wrapped.Add(static_cast<uint8>('\n'));
	return Wrapped;
}

void FHttpConnectionResponseWriteContext::AppendChunkedTerminator(FHttpServerResponse& InResponse)
{
	// RFC 9112 section 7.1: a chunked body ends with a zero-length chunk followed by an (empty) trailer
	// section and a final CRLF. With no trailers this is the literal 5-byte sequence `0\r\n\r\n`.
	static constexpr uint8 Terminator[] = { '0', '\r', '\n', '\r', '\n' };
	InResponse.Body.Append(Terminator, UE_ARRAY_COUNT(Terminator));
}

bool FHttpConnectionResponseWriteContext::FillStreamingBodyBatch()
{
	check(IsWriteBodyComplete());
	BodyBytesWritten = 0;
	Response->Body.Reset();
	ensureMsgf(Framing != EHttpResponseFraming::None,
		TEXT("FillStreamingBodyBatch called before ResetContext set the framing"));
	bool bDequeued = false;
	int32 DequeueBudget = StreamingBatchTargetBytes;
	TArray<uint8> Chunk;
	while (DequeueBudget > 0 && Response->StreamingBodyQueue->Dequeue(Chunk))
	{
		bDequeued = true;
		const int32 BodyBytesBefore = Response->Body.Num();
		if (Framing == EHttpResponseFraming::Chunked)
		{
			Response->Body.Append(WrapBytesAsChunk(Chunk));
		}
		else
		{
			// `CloseDelimited`: body bytes go on the wire raw.
			Response->Body.Append(Chunk);
		}
		// The budget counts framed bytes because they are what the batch retains, and an empty chunk still costs one so a producer of empty chunks cannot keep one tick draining.
		DequeueBudget -= FMath::Max(Response->Body.Num() - BodyBytesBefore, 1);
	}
	return bDequeued;
}
