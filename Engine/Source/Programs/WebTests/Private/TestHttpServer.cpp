// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if UE_HTTP_SUPPORT_LOCAL_SERVER

#include "HttpConstants.h"
#include "HttpPath.h"
#include "HttpRouteHandle.h"
#include "IHttpRouter.h"
#include "HttpServerModule.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonSerializerMacros.h"
#include "TestHarness.h"
#include "TestMacros/Assertions.h"
#include "WebTestFixtures.h"
#include "Sockets.h"
#include "SocketSubsystem.h"
#include "IPAddress.h"
#include "catch2/generators/catch_generators.hpp"

/**
 *  HTTP Local Server Tests
 *  -----------------------------------------------------------------------
 *
 *  Integration tests for FHttpServerModule functionality.
 *  Tests local HTTP server hosting, streaming responses, and SSE patterns.
 *
 *  -----------------------------------------------------------------------
 */

extern TAutoConsoleVariable<bool> CVarHttpServerDefaultReuseAddressAndPortEnabled;

class FLocalHttpServerFixture : public FWaitUntilCompleteHttpFixture
{
public:
	FLocalHttpServerFixture()
	{
		CVarHttpServerDefaultReuseAddressAndPortEnabled->Set(true);
		HttpServerModule = new FHttpServerModule();
		HttpServerModule->StartupModule();
		HttpRouter = HttpServerModule->GetHttpRouter(LocalHttpServerPort);
		CHECK(HttpRouter.IsValid());
	}

	void StartServerWithHandler(const FHttpPath& HttpPath, EHttpServerRequestVerbs Verb, FHttpRequestHandler RequestHandler)
	{
		CHECK(HttpRouteHandle == nullptr);
		HttpRouteHandle = HttpRouter->BindRoute(HttpPath, Verb, RequestHandler);
		HttpServerModule->StartAllListeners();
	}

	~FLocalHttpServerFixture()
	{
		while (HasOngoingRequest())
		{
			HttpServerModule->Tick(TickFrequency);
			HttpModule->GetHttpManager().Tick(TickFrequency);
			FPlatformProcess::Sleep(TickFrequency);
		}

		HttpRouter->UnbindRoute(HttpRouteHandle);
		HttpRouter.Reset();

		HttpServerModule->ShutdownModule();
		delete HttpServerModule;
	}

	TSharedPtr<IHttpRouter> HttpRouter;
	FHttpRouteHandle HttpRouteHandle;
	FHttpServerModule* HttpServerModule = nullptr;
	uint32 LocalHttpServerPort = 9000;
};

namespace SseTestHelpers
{
	static FSocket* ConnectClient(ISocketSubsystem* SocketSubsystem, uint32 Port)
	{
		FSocket* ClientSocket = SocketSubsystem->CreateSocket(NAME_Stream, TEXT("SSETestClient"), false);
		if (!ClientSocket)
		{
			return nullptr;
		}

		TSharedRef<FInternetAddr> Addr = SocketSubsystem->CreateInternetAddr();
		Addr->SetIp(0x7F000001); // 127.0.0.1
		Addr->SetPort(Port);
		if (!ClientSocket->Connect(*Addr))
		{
			SocketSubsystem->DestroySocket(ClientSocket);
			return nullptr;
		}
		ClientSocket->SetNonBlocking(true);
		return ClientSocket;
	}

	static void SendRequest(FSocket* Socket, const FString& Request)
	{
		FTCHARToUTF8 Utf8(*Request);
		int32 BytesSent = 0;
		Socket->Send(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length(), BytesSent);
	}

	static FString ReadAvailable(FSocket* Socket, float WaitSeconds)
	{
		Socket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(WaitSeconds));

		TArray<uint8> Buffer;
		uint8 ReadBuf[4096];
		int32 BytesRead = 0;
		while (Socket->Recv(ReadBuf, sizeof(ReadBuf), BytesRead))
		{
			if (BytesRead <= 0)
			{
				break;
			}
			Buffer.Append(ReadBuf, BytesRead);
		}
		FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(Buffer.GetData()), Buffer.Num());
		return FString(Converter.Length(), Converter.Get());
	}

	template <typename PredicateType>
	static void TickUntil(FHttpServerModule* Module, float TickFrequency, int32 MaxIterations, PredicateType&& Predicate)
	{
		for (int32 i = 0; i < MaxIterations && !Predicate(); ++i)
		{
			Module->Tick(TickFrequency);
			FPlatformProcess::Sleep(TickFrequency);
		}
	}

	// Wait for the server to close its end of the socket. Returns true on EOF observed via Recv
	// (graceful close: bytes_read == 0 or Recv error). Tick frequency matches the other helpers
	// so the server's connection-destroy ticks run alongside the client read.
	static bool WaitForServerClose(FSocket* Socket, FHttpServerModule* Module, float TickFrequency, int32 MaxIterations)
	{
		uint8 Probe[64];
		for (int32 i = 0; i < MaxIterations; ++i)
		{
			Module->Tick(TickFrequency);
			Socket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(TickFrequency));
			int32 BytesRead = 0;
			const bool bRecvOk = Socket->Recv(Probe, sizeof(Probe), BytesRead);
			if (!bRecvOk)
			{
				return true;
			}
			if (BytesRead == 0)
			{
				// A zero-byte read can mean either a graceful close or a non-blocking
				// "no data right now"; fall back to the connection-state check to disambiguate.
				if (Socket->GetConnectionState() != SCS_Connected)
				{
					return true;
				}
			}
			FPlatformProcess::Sleep(TickFrequency);
		}
		return false;
	}
}

TEST_CASE_METHOD(FLocalHttpServerFixture, "Local http server can serve large file", HTTP_TAG)
{
	const uint32 FileSize = 100 * 1024 * 1024;
	StartServerWithHandler(FHttpPath(TEXT("/large_file")), EHttpServerRequestVerbs::VERB_GET, FHttpRequestHandler::CreateLambda([FileSize](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) {
		TArray<uint8> ResultData;
		ResultData.SetNum(FileSize);
		FMemory::Memset(ResultData.GetData(), 'd', FileSize);
		OnComplete(FHttpServerResponse::Create(MoveTemp(ResultData), TEXT("text/text")));
		return true;
	}));

	TSharedRef<IHttpRequest> HttpRequest = CreateRequest();
	HttpRequest->SetURL(FString::Format(TEXT("http://localhost:{0}/large_file"), {LocalHttpServerPort}));
	HttpRequest->SetVerb(TEXT("GET"));
	HttpRequest->OnProcessRequestComplete().BindLambda([FileSize](FHttpRequestPtr HttpRequest, FHttpResponsePtr HttpResponse, bool bSucceeded) {
		CHECK(bSucceeded);
		REQUIRE(HttpResponse != nullptr);
		CHECK(HttpResponse->GetContentLength() == FileSize);
	});
	HttpRequest->ProcessRequest();
}

TEST_CASE_METHOD(FLocalHttpServerFixture, "Local http server can handle post request", HTTP_TAG)
{
	StartServerWithHandler(FHttpPath(TEXT("/post_path")), EHttpServerRequestVerbs::VERB_POST, FHttpRequestHandler::CreateLambda([](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) {
		FString JsonString;
		TSharedRef<TJsonWriter<>> JsonWriter = TJsonWriterFactory<>::Create(&JsonString);
		JsonWriter->WriteObjectStart();
		JsonWriter->WriteValue("success", false);
		JsonWriter->WriteObjectEnd();
		JsonWriter->Close();

		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(JsonString, TEXT("application/json"));
		OnComplete(MoveTemp(Response));

		return true;
	}));

	uint32 ChunkSize = 128;
	TArray<uint8> DataChunk;
	DataChunk.SetNum(ChunkSize);
	FMemory::Memset(DataChunk.GetData(), 'd', ChunkSize);

	TSharedRef<IHttpRequest> HttpRequest = CreateRequest();
	HttpRequest->SetURL(FString::Format(TEXT("http://localhost:{0}/post_path"), {LocalHttpServerPort}));
	HttpRequest->SetVerb(FHttpConstants::VERB_POST);
	HttpRequest->SetContent(DataChunk);
	HttpRequest->OnProcessRequestComplete().BindLambda([](FHttpRequestPtr HttpRequest, FHttpResponsePtr HttpResponse, bool bSucceeded) {
		CHECK(bSucceeded);
		REQUIRE(HttpResponse != nullptr);
	});
	HttpRequest->ProcessRequest();
}

TEST_CASE_METHOD(FLocalHttpServerFixture, "Local http server SSE open emits headers without content-length", HTTP_TAG)
{
	using namespace SseTestHelpers;

	StartServerWithHandler(FHttpPath(TEXT("/sse_open")), EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateLambda([](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) {
			TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(FString(TEXT("")), TEXT("text/event-stream"));
			Response->Code = EHttpServerResponseCodes::Ok;
			Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
			Response->Headers.Add(TEXT("Connection"), { TEXT("keep-alive") });
			Response->Headers.Add(TEXT("Cache-Control"), { TEXT("no-cache") });
			Response->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
			OnComplete(MoveTemp(Response));
			return true;
		}));

	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	REQUIRE(SocketSubsystem != nullptr);
	FSocket* ClientSocket = ConnectClient(SocketSubsystem, LocalHttpServerPort);
	REQUIRE(ClientSocket != nullptr);
	ON_SCOPE_EXIT{ SocketSubsystem->DestroySocket(ClientSocket); };

	SendRequest(ClientSocket, TEXT("GET /sse_open HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n"));

	FString Output;
	TickUntil(HttpServerModule, TickFrequency, 600, [&]() {
		Output += ReadAvailable(ClientSocket, 0.01f);
		return Output.Contains(TEXT("\r\n\r\n"));
	});

	CHECK(Output.StartsWith(TEXT("HTTP/1.1 200")));
	CHECK(Output.Contains(TEXT("content-type: text/event-stream")));
	CHECK(Output.Contains(TEXT("connection: keep-alive")));
	CHECK(Output.Contains(TEXT("cache-control: no-cache")));
	CHECK(!Output.Contains(TEXT("content-length")));
}

TEST_CASE_METHOD(FLocalHttpServerFixture, "Local http server SSE mid-stream frame omits headers", HTTP_TAG)
{
	using namespace SseTestHelpers;

	TSharedPtr<FHttpResultCallback> StashedCallback = MakeShared<FHttpResultCallback>();

	StartServerWithHandler(FHttpPath(TEXT("/sse_mid")), EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateLambda([StashedCallback](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) {
			*StashedCallback = OnComplete;

			TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(FString(TEXT("")), TEXT("text/event-stream"));
			Response->Code = EHttpServerResponseCodes::Ok;
			Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
			Response->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
			OnComplete(MoveTemp(Response));
			return true;
		}));

	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	REQUIRE(SocketSubsystem != nullptr);
	FSocket* ClientSocket = ConnectClient(SocketSubsystem, LocalHttpServerPort);
	REQUIRE(ClientSocket != nullptr);
	ON_SCOPE_EXIT{ SocketSubsystem->DestroySocket(ClientSocket); };

	SendRequest(ClientSocket, TEXT("GET /sse_mid HTTP/1.1\r\nHost: localhost\r\n\r\n"));

	FString OpenOutput;
	TickUntil(HttpServerModule, TickFrequency, 600, [&]() {
		OpenOutput += ReadAvailable(ClientSocket, 0.01f);
		return OpenOutput.Contains(TEXT("\r\n\r\n")) && static_cast<bool>(*StashedCallback);
	});
	REQUIRE(static_cast<bool>(*StashedCallback));
	REQUIRE(OpenOutput.Contains(TEXT("HTTP/1.1 200")));

	{
		TUniquePtr<FHttpServerResponse> Mid = MakeUnique<FHttpServerResponse>();
		Mid->Code = EHttpServerResponseCodes::Ok;
		Mid->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		Mid->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites | EHttpServerResponseFlags::SkipHeaderWrite;
		const FString Chunk = TEXT("data: mid-chunk\n\n");
		FTCHARToUTF8 Utf8(*Chunk);
		Mid->Body.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		(*StashedCallback)(MoveTemp(Mid));
	}

	FString MidOutput;
	TickUntil(HttpServerModule, TickFrequency, 600, [&]() {
		MidOutput += ReadAvailable(ClientSocket, 0.01f);
		return MidOutput.Contains(TEXT("mid-chunk"));
	});
	CHECK(!MidOutput.StartsWith(TEXT("HTTP/")));
	CHECK(!MidOutput.Contains(TEXT("content-length")));
	CHECK(MidOutput.Contains(TEXT("data: mid-chunk")));
}

TEST_CASE_METHOD(FLocalHttpServerFixture, "Local http server SSE final frame closes stream without HAW", HTTP_TAG)
{
	using namespace SseTestHelpers;

	TSharedPtr<FHttpResultCallback> StashedCallback = MakeShared<FHttpResultCallback>();

	StartServerWithHandler(FHttpPath(TEXT("/sse_final")), EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateLambda([StashedCallback](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) {
			*StashedCallback = OnComplete;

			TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(FString(TEXT("")), TEXT("text/event-stream"));
			Response->Code = EHttpServerResponseCodes::Ok;
			Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
			Response->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
			OnComplete(MoveTemp(Response));
			return true;
		}));

	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	REQUIRE(SocketSubsystem != nullptr);
	FSocket* ClientSocket = ConnectClient(SocketSubsystem, LocalHttpServerPort);
	REQUIRE(ClientSocket != nullptr);
	ON_SCOPE_EXIT{ SocketSubsystem->DestroySocket(ClientSocket); };

	SendRequest(ClientSocket, TEXT("GET /sse_final HTTP/1.1\r\nHost: localhost\r\n\r\n"));

	FString OpenOutput;
	TickUntil(HttpServerModule, TickFrequency, 600, [&]() {
		OpenOutput += ReadAvailable(ClientSocket, 0.01f);
		return OpenOutput.Contains(TEXT("\r\n\r\n")) && static_cast<bool>(*StashedCallback);
	});
	REQUIRE(static_cast<bool>(*StashedCallback));

	{
		TUniquePtr<FHttpServerResponse> Final = MakeUnique<FHttpServerResponse>();
		Final->Code = EHttpServerResponseCodes::Ok;
		Final->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		Final->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::SkipHeaderWrite;
		const FString Chunk = TEXT("data: final-chunk\n\n");
		FTCHARToUTF8 Utf8(*Chunk);
		Final->Body.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		(*StashedCallback)(MoveTemp(Final));
	}

	FString FinalOutput;
	TickUntil(HttpServerModule, TickFrequency, 600, [&]() {
		FinalOutput += ReadAvailable(ClientSocket, 0.01f);
		return FinalOutput.Contains(TEXT("final-chunk"));
	});
	CHECK(!FinalOutput.StartsWith(TEXT("HTTP/")));
	CHECK(FinalOutput.Contains(TEXT("data: final-chunk")));
}

TEST_CASE_METHOD(FLocalHttpServerFixture, "Local http server SSE callback re-invocation delivers full lifecycle", HTTP_TAG)
{
	using namespace SseTestHelpers;

	TSharedPtr<FHttpResultCallback> StashedCallback = MakeShared<FHttpResultCallback>();

	StartServerWithHandler(FHttpPath(TEXT("/sse_full")), EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateLambda([StashedCallback](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) {
			*StashedCallback = OnComplete;

			TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(FString(TEXT("")), TEXT("text/event-stream"));
			Response->Code = EHttpServerResponseCodes::Ok;
			Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
			Response->Headers.Add(TEXT("Connection"), { TEXT("keep-alive") });
			Response->Headers.Add(TEXT("Cache-Control"), { TEXT("no-cache") });
			Response->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
			OnComplete(MoveTemp(Response));
			return true;
		}));

	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	REQUIRE(SocketSubsystem != nullptr);
	FSocket* ClientSocket = ConnectClient(SocketSubsystem, LocalHttpServerPort);
	REQUIRE(ClientSocket != nullptr);
	ON_SCOPE_EXIT{ SocketSubsystem->DestroySocket(ClientSocket); };

	SendRequest(ClientSocket, TEXT("GET /sse_full HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n"));

	FString Accumulated;

	TickUntil(HttpServerModule, TickFrequency, 600, [&]() {
		Accumulated += ReadAvailable(ClientSocket, 0.01f);
		return Accumulated.Contains(TEXT("\r\n\r\n")) && static_cast<bool>(*StashedCallback);
	});
	REQUIRE(static_cast<bool>(*StashedCallback));
	CHECK(Accumulated.StartsWith(TEXT("HTTP/1.1 200")));
	CHECK(Accumulated.Contains(TEXT("content-type: text/event-stream")));
	CHECK(!Accumulated.Contains(TEXT("content-length")));

	auto EmitMidFrame = [&](const TCHAR* Payload) {
		TUniquePtr<FHttpServerResponse> Mid = MakeUnique<FHttpServerResponse>();
		Mid->Code = EHttpServerResponseCodes::Ok;
		Mid->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		Mid->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites | EHttpServerResponseFlags::SkipHeaderWrite;
		FTCHARToUTF8 Utf8(Payload);
		Mid->Body.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		(*StashedCallback)(MoveTemp(Mid));
	};

	EmitMidFrame(TEXT("data: first\n\n"));
	TickUntil(HttpServerModule, TickFrequency, 600, [&]() {
		Accumulated += ReadAvailable(ClientSocket, 0.01f);
		return Accumulated.Contains(TEXT("data: first"));
	});

	EmitMidFrame(TEXT("data: second\n\n"));
	TickUntil(HttpServerModule, TickFrequency, 600, [&]() {
		Accumulated += ReadAvailable(ClientSocket, 0.01f);
		return Accumulated.Contains(TEXT("data: second"));
	});

	{
		TUniquePtr<FHttpServerResponse> Final = MakeUnique<FHttpServerResponse>();
		Final->Code = EHttpServerResponseCodes::Ok;
		Final->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		Final->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::SkipHeaderWrite;
		const FString Chunk = TEXT("data: final\n\n");
		FTCHARToUTF8 Utf8(*Chunk);
		Final->Body.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		(*StashedCallback)(MoveTemp(Final));
	}

	TickUntil(HttpServerModule, TickFrequency, 600, [&]() {
		Accumulated += ReadAvailable(ClientSocket, 0.01f);
		return Accumulated.Contains(TEXT("data: final"));
	});

	const int32 FirstIdx = Accumulated.Find(TEXT("data: first"));
	const int32 SecondIdx = Accumulated.Find(TEXT("data: second"));
	const int32 FinalIdx = Accumulated.Find(TEXT("data: final"));
	CHECK(FirstIdx != INDEX_NONE);
	CHECK(SecondIdx > FirstIdx);
	CHECK(FinalIdx > SecondIdx);
}

TEST_CASE_METHOD(FLocalHttpServerFixture, "Local http server queues a synchronous OnComplete that arrives while a previous response is mid-Writing", HTTP_TAG)
{
	using namespace SseTestHelpers;

	TSharedPtr<TQueue<TArray<uint8>, EQueueMode::Spsc>> FirstStreamingBodyQueue =
		MakeShared<TQueue<TArray<uint8>, EQueueMode::Spsc>>();
	TSharedPtr<TAtomic<bool>> FirstStreamingBodyComplete = MakeShared<TAtomic<bool>>(false);

	std::atomic<bool> bFirstOnCompleteReturned = false;
	std::atomic<bool> bSecondOnCompleteReturned = false;

	StartServerWithHandler(FHttpPath(TEXT("/sse_reentry_during_write")), EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateLambda(
			[&bFirstOnCompleteReturned, &bSecondOnCompleteReturned, FirstStreamingBodyQueue, FirstStreamingBodyComplete]
			(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) -> bool
			{
				TUniquePtr<FHttpServerResponse> First = MakeUnique<FHttpServerResponse>();
				First->Code = EHttpServerResponseCodes::Ok;
				First->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
				First->Headers.Add(TEXT("Content-Type"), { TEXT("text/event-stream") });
				First->Headers.Add(TEXT("Cache-Control"), { TEXT("no-cache") });
				First->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
				First->StreamingBodyQueue = FirstStreamingBodyQueue;
				First->StreamingBodyComplete = FirstStreamingBodyComplete;
				OnComplete(MoveTemp(First));
				bFirstOnCompleteReturned = true;

				TUniquePtr<FHttpServerResponse> Second = MakeUnique<FHttpServerResponse>();
				Second->Code = EHttpServerResponseCodes::Ok;
				Second->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
				Second->Flags = EHttpServerResponseFlags::MultipleWriteStream
					| EHttpServerResponseFlags::HasAdditionalWrites
					| EHttpServerResponseFlags::SkipHeaderWrite;
				const FString Chunk = TEXT("data: tool-result\n\n");
				FTCHARToUTF8 Utf8(*Chunk);
				Second->Body.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
				OnComplete(MoveTemp(Second));
				bSecondOnCompleteReturned = true;

				return true;
			}));

	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	REQUIRE(SocketSubsystem != nullptr);
	FSocket* ClientSocket = ConnectClient(SocketSubsystem, LocalHttpServerPort);
	REQUIRE(ClientSocket != nullptr);
	ON_SCOPE_EXIT{ SocketSubsystem->DestroySocket(ClientSocket); };

	SendRequest(ClientSocket, TEXT("GET /sse_reentry_during_write HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n"));

	TickUntil(HttpServerModule, TickFrequency, 600, [&]() { return bSecondOnCompleteReturned.load(); });
	REQUIRE(bSecondOnCompleteReturned.load());
	CHECK(bFirstOnCompleteReturned.load());

	const FString FirstChunkText = TEXT("data: first-frame\n\n");
	FTCHARToUTF8 FirstUtf8(*FirstChunkText);
	TArray<uint8> FirstChunkBytes;
	FirstChunkBytes.Append(reinterpret_cast<const uint8*>(FirstUtf8.Get()), FirstUtf8.Length());
	FirstStreamingBodyQueue->Enqueue(MoveTemp(FirstChunkBytes));
	FirstStreamingBodyComplete->Store(true);

	FString Output;
	TickUntil(HttpServerModule, TickFrequency, 600, [&]() {
		Output += ReadAvailable(ClientSocket, 0.01f);
		return Output.Contains(TEXT("data: first-frame")) && Output.Contains(TEXT("data: tool-result"));
	});
	CHECK(Output.Contains(TEXT("data: first-frame")));
	CHECK(Output.Contains(TEXT("data: tool-result")));
}

// Streaming responses (`MultipleWriteStream`) emit neither `Content-Length` nor `Transfer-Encoding: chunked`,
// so HTTP/1.1 clients fall back to read-to-EOF semantics: they cannot detect end-of-message
// until the socket closes. Without `CloseAfterWrite`, `CompleteWrite` returns the connection
// to `AwaitingRead` after the final frame and the socket idles until
// `FHttpConnection::ConnectionKeepAliveTimeout` (15s) elapses - masking the response delivery
// to the client. Setting `CloseAfterWrite` on the final frame tears down the connection
// immediately after the write completes, giving the client a prompt EOF.
TEST_CASE_METHOD(FLocalHttpServerFixture, "Local http server SSE final frame with CloseAfterWrite tears down the connection", HTTP_TAG)
{
	using namespace SseTestHelpers;

	TSharedPtr<FHttpResultCallback> StashedCallback = MakeShared<FHttpResultCallback>();

	StartServerWithHandler(FHttpPath(TEXT("/sse_close_after_write")), EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateLambda([StashedCallback](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) {
			*StashedCallback = OnComplete;

			TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(FString(TEXT("")), TEXT("text/event-stream"));
			Response->Code = EHttpServerResponseCodes::Ok;
			Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
			Response->Headers.Add(TEXT("Connection"), { TEXT("keep-alive") });
			Response->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
			OnComplete(MoveTemp(Response));
			return true;
		}));

	ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	REQUIRE(SocketSubsystem != nullptr);
	FSocket* ClientSocket = ConnectClient(SocketSubsystem, LocalHttpServerPort);
	REQUIRE(ClientSocket != nullptr);
	ON_SCOPE_EXIT{ SocketSubsystem->DestroySocket(ClientSocket); };

	SendRequest(ClientSocket, TEXT("GET /sse_close_after_write HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n"));

	FString OpenOutput;
	TickUntil(HttpServerModule, TickFrequency, 600, [&]() {
		OpenOutput += ReadAvailable(ClientSocket, 0.01f);
		return OpenOutput.Contains(TEXT("\r\n\r\n")) && static_cast<bool>(*StashedCallback);
	});
	REQUIRE(static_cast<bool>(*StashedCallback));
	REQUIRE(OpenOutput.Contains(TEXT("HTTP/1.1 200")));
	REQUIRE(!OpenOutput.Contains(TEXT("content-length")));

	// Final frame with CloseAfterWrite. `SkipHeaderWrite` matches the SSE pattern: only the body
	// is on the wire for this frame.
	{
		TUniquePtr<FHttpServerResponse> Final = MakeUnique<FHttpServerResponse>();
		Final->Code = EHttpServerResponseCodes::Ok;
		Final->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		Final->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::SkipHeaderWrite | EHttpServerResponseFlags::CloseAfterWrite;
		const FString Chunk = TEXT("data: terminal\n\n");
		FTCHARToUTF8 Utf8(*Chunk);
		Final->Body.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		(*StashedCallback)(MoveTemp(Final));
	}

	FString FinalOutput;
	TickUntil(HttpServerModule, TickFrequency, 600, [&]() {
		FinalOutput += ReadAvailable(ClientSocket, 0.01f);
		return FinalOutput.Contains(TEXT("terminal"));
	});
	REQUIRE(FinalOutput.Contains(TEXT("data: terminal")));

	// The hard assertion: the server must tear down the socket promptly after the final write.
	// 60 ticks at 1/60s == ~1s budget, two orders of magnitude below `ConnectionKeepAliveTimeout`,
	// which is where this test would otherwise stall if `CloseAfterWrite` were not honored.
	const bool bSocketClosed = WaitForServerClose(ClientSocket, HttpServerModule, TickFrequency, 60);
	CHECK(bSocketClosed);
}

// These tests exercise the internal FHttpServerModule::TickListener API directly.
PRAGMA_DISABLE_INTERNAL_WARNINGS

TEST_CASE_METHOD(FLocalHttpServerFixture, "Local http server explicit listener lifecycle keeps routes and serves both tick paths", HTTP_TAG)
{
	using namespace SseTestHelpers;
	const uint32 OtherPort = LocalHttpServerPort + 1;
	const TSharedPtr<IHttpRouter> OtherRouter = HttpServerModule->GetHttpRouter(OtherPort);
	REQUIRE(OtherRouter.IsValid());
	HttpRouteHandle = HttpRouter->BindRoute(FHttpPath(TEXT("/explicit-listener")), EHttpServerRequestVerbs::VERB_GET, FHttpRequestHandler::CreateLambda([](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
	{
		OnComplete(FHttpServerResponse::Create(FString(TEXT("explicit-listener")), TEXT("text/plain")));
		return true;
	}));
	REQUIRE(HttpRouteHandle.IsValid());
	ISocketSubsystem* const SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	REQUIRE(SocketSubsystem != nullptr);
	CHECK(!HttpServerModule->IsListening(LocalHttpServerPort, HttpRouter));
	for (const bool bTickOnlyListener : { false, true })
	{
		REQUIRE(HttpServerModule->StartListener(LocalHttpServerPort) == HttpRouter);
		CHECK(HttpServerModule->IsListening(LocalHttpServerPort, HttpRouter));
		CHECK(!HttpServerModule->IsListening(OtherPort, OtherRouter));
		CHECK(!HttpServerModule->IsListening(LocalHttpServerPort, OtherRouter));
		FSocket* const Client = ConnectClient(SocketSubsystem, LocalHttpServerPort);
		REQUIRE(Client != nullptr);
		ON_SCOPE_EXIT { SocketSubsystem->DestroySocket(Client); };
		SendRequest(Client, TEXT("GET /explicit-listener HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"));
		FString Output;
		for (int32 Index = 0; Index < 600 && !Output.Contains(TEXT("explicit-listener")); ++Index)
		{
			if (bTickOnlyListener)
			{
				HttpServerModule->TickListener(LocalHttpServerPort, TickFrequency);
			}
			else
			{
				HttpServerModule->Tick(TickFrequency);
			}
			Output += ReadAvailable(Client, 0.01f);
		}
		CHECK(Output.StartsWith(TEXT("HTTP/1.1 200")));
		CHECK(Output.Contains(TEXT("explicit-listener")));
		HttpServerModule->StopListener(LocalHttpServerPort);
		HttpServerModule->StopListener(LocalHttpServerPort);
		CHECK(!HttpServerModule->IsListening(LocalHttpServerPort, HttpRouter));
		CHECK(HttpServerModule->GetHttpRouter(LocalHttpServerPort, true) == HttpRouter);
		CHECK(!HttpServerModule->IsListening(LocalHttpServerPort, HttpRouter));
	}
	REQUIRE(HttpServerModule->StartListener(LocalHttpServerPort) == HttpRouter);
	HttpServerModule->StopAllListeners();
	CHECK(!HttpServerModule->IsListening(LocalHttpServerPort, HttpRouter));
	HttpServerModule->StartAllListeners();
	CHECK(HttpServerModule->IsListening(LocalHttpServerPort, HttpRouter));
	CHECK(HttpServerModule->IsListening(OtherPort, OtherRouter));
	CHECK(HttpServerModule->GetHttpRouter(LocalHttpServerPort, true) == HttpRouter);
}

TEST_CASE_METHOD(FLocalHttpServerFixture, "Local http server individual stop closes pending connections and permits late responses", HTTP_TAG)
{
	using namespace SseTestHelpers;
	bool bStopInsideHandler = false;
	bool bHandlerRan = false;
	TWeakPtr<const FHttpConnectionLiveness> ConnectionLiveness;
	FHttpResultCallback DeferredResponse;
	HttpRouteHandle = HttpRouter->BindRoute(FHttpPath(TEXT("/stop-pending")), EHttpServerRequestVerbs::VERB_GET, FHttpRequestHandler::CreateLambda([&](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
	{
		bHandlerRan = true;
		CHECK(Request.ConnectionLiveness.IsSet());
		if (!Request.ConnectionLiveness.IsSet())
		{
			return false;
		}
		ConnectionLiveness = Request.ConnectionLiveness.GetValue();
		DeferredResponse = OnComplete;
		CHECK(ConnectionLiveness.IsValid());
		if (bStopInsideHandler)
		{
			HttpServerModule->StopListener(LocalHttpServerPort);
			CHECK(!ConnectionLiveness.IsValid());
			DeferredResponse(FHttpServerResponse::Ok());
		}
		return true;
	}));
	REQUIRE(HttpRouteHandle.IsValid());
	ISocketSubsystem* const SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	REQUIRE(SocketSubsystem != nullptr);
	enum class EStopMode { AfterHandler, InsideHandler, AfterGlobalStop };
	for (const EStopMode StopMode : { EStopMode::AfterHandler, EStopMode::InsideHandler, EStopMode::AfterGlobalStop })
	{
		bStopInsideHandler = StopMode == EStopMode::InsideHandler;
		bHandlerRan = false;
		ConnectionLiveness.Reset();
		DeferredResponse = nullptr;
		REQUIRE(HttpServerModule->StartListener(LocalHttpServerPort) == HttpRouter);
		FSocket* const Client = ConnectClient(SocketSubsystem, LocalHttpServerPort);
		REQUIRE(Client != nullptr);
		ON_SCOPE_EXIT { SocketSubsystem->DestroySocket(Client); };
		SendRequest(Client, TEXT("GET /stop-pending HTTP/1.1\r\nHost: localhost\r\n\r\n"));
		TickUntil(HttpServerModule, TickFrequency, 600, [&bHandlerRan]() { return bHandlerRan; });
		REQUIRE(bHandlerRan);
		if (!bStopInsideHandler)
		{
			if (StopMode == EStopMode::AfterGlobalStop)
			{
				HttpServerModule->StopAllListeners();
				CHECK(ConnectionLiveness.IsValid());
				CHECK(HttpServerModule->HasPendingListeners());
			}
			HttpServerModule->StopListener(LocalHttpServerPort);
		}
		CHECK(!ConnectionLiveness.IsValid());
		CHECK(!HttpServerModule->IsListening(LocalHttpServerPort, HttpRouter));
		CHECK(!HttpServerModule->HasPendingListeners());
		REQUIRE(DeferredResponse);
		DeferredResponse(FHttpServerResponse::Ok());
		CHECK(WaitForServerClose(Client, HttpServerModule, TickFrequency, 60));
	}
}


PRAGMA_ENABLE_INTERNAL_WARNINGS

#endif // UE_HTTP_SUPPORT_LOCAL_SERVER
