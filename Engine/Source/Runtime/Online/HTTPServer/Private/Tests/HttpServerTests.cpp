// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Math/NumericLimits.h"
#include "HttpServerModule.h"
#include "IHttpRouter.h"
#include "HttpRouteHandle.h"
#include "HttpRequestHandler.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "HttpPath.h"
#include "HttpConnectionRequestReadContext.h"
#include "HttpRequestHandlerRegistrar.h"
#include "HttpRequestHandlerIterator.h"
#include "HttpConnectionResponseWriteContext.h"
#include "HttpConnection.h"
#include "HttpRouter.h"
#include "Sockets.h"
#include "SocketSubsystem.h"


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerIntegrationTest, "System.Online.HttpServer.Integration", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerIntegrationTest::RunTest(const FString& Parameters)
{
	FHttpServerModule& ExistingModule = FHttpServerModule::Get();
	FHttpServerModule Module;
	Module.StartupModule();
	ON_SCOPE_EXIT { Module.ShutdownModule(); ExistingModule.StartupModule(); };
	const uint32 HttpRouterPort = 8888;
	const uint32 InvalidHttpRouterPort = TNumericLimits<uint16>::Max() + 1; // 65536
	const FHttpPath HttpPath(TEXT("/TestHttpServer"));

	// The invalid-port checks below assume router creation precedes listener startup.
	Module.StopAllListeners();

	// Ensure router creation
	TSharedPtr<IHttpRouter> HttpRouter = Module.GetHttpRouter(HttpRouterPort);
	TestTrue(TEXT("HttpRouter.IsValid()"), HttpRouter.IsValid());

	// Ensure unique routers per-port
	TSharedPtr<IHttpRouter> DuplicateHttpRouter = Module.GetHttpRouter(HttpRouterPort);
	TestEqual(TEXT("HttpRouter Duplicates"), HttpRouter, DuplicateHttpRouter);

	// Ensure failed port binds still return a valid router if not explicitly requested to fail (and by default)
	TSharedPtr<IHttpRouter> ValidHttpRouterOnFail = Module.GetHttpRouter(InvalidHttpRouterPort /*, bFailOnBindFailure = false */);
	TestTrue(TEXT("HttpRouter is NOT null on bind failure by default"), ValidHttpRouterOnFail.IsValid());

	// Ensure we can create route bindings
	const FHttpRequestHandler RequestHandler = FHttpRequestHandler::CreateLambda([](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
	{
		return true;
	});
	FHttpRouteHandle HttpRouteHandle = HttpRouter->BindRoute(HttpPath, EHttpServerRequestVerbs::VERB_GET, RequestHandler);
	TestTrue(TEXT("HttpRouteHandle.IsValid()"), HttpRouteHandle.IsValid());

	// Disallow duplicate route bindings
	FHttpRouteHandle DuplicateHandle = HttpRouter->BindRoute(HttpPath, EHttpServerRequestVerbs::VERB_GET, RequestHandler);
	TestFalse(TEXT("HttpRouteHandle Duplicated"), DuplicateHandle.IsValid());

	// Because of the ValidHttpRouterOnFail was created by Module.GetHttpRouter(InvalidHttpRouterPort...), it will fail to listen in StartAllListeners
	// Also after bHttpListenersEnabled got set to true by StartAllListeners, when call GetHttpRouter(InvalidHttpRouterPort...) again, it will call StartListening again in there and fail
	AddExpectedError(TEXT("HttpListener detected invalid port"), EAutomationExpectedErrorFlags::Contains, 2);
	Module.StartAllListeners();

	// Ensure failed port binds result in a null router instance if requested (and listeners are enabled)
	TSharedPtr<IHttpRouter> InvalidHttpRouterOnFail = Module.GetHttpRouter(InvalidHttpRouterPort, /* bFailOnBindFailure = */ true);
	TestFalse(TEXT("HttpRouter is null on bind failure if requested"), InvalidHttpRouterOnFail.IsValid());

	// Make a request
	/*
	ADD_LATENT_AUTOMATION_COMMAND(FExecStringLatentCommand(TEXT("HTTP TEST 1 http://localhost:8888/TestHttpServer")));
	*/

	Module.StopAllListeners();

	HttpRouter->UnbindRoute(HttpRouteHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerPathParametersTest, "System.Online.HttpServer.PathParameters", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerPathParametersTest::RunTest(const FString& Parameters)
{
	enum EExpectedQueryResult
	{
		ShouldMatch,
		ShouldNotMatch
	};

	using EVerb = EHttpServerRequestVerbs;

	struct FHttpPathTest
	{
		FHttpPathTest(EVerb InQueryVerb, FString InTestQuery, EVerb InTargetRouteVerb, FString InTargetRoute, EExpectedQueryResult InExpectedResult)
			: QueryVerb(InQueryVerb)
			, TestQuery(MoveTemp(InTestQuery))
			, TargetRouteVerb(InTargetRouteVerb)
			, TargetRoute(MoveTemp(InTargetRoute))
			, bRouteQueried(false)
			, bExpectedResult(InExpectedResult)
		{
		}

		void SetHandler()
		{
			Handler = FHttpRequestHandler::CreateLambda([this](const FHttpServerRequest&, const FHttpResultCallback&)
			{
				bRouteQueried = true;
				return true;
			});
		}

		EVerb QueryVerb;
		FString TestQuery;
		EVerb TargetRouteVerb;
		FHttpPath TargetRoute;
		FHttpRequestHandler Handler;

		bool bRouteQueried;
		EExpectedQueryResult bExpectedResult;
	};

	auto Callback = [](TUniquePtr<FHttpServerResponse>) {};

	TArray<FHttpPathTest> Tests;

	// Test simple static route.
	Tests.Emplace(EVerb::VERB_GET,     TEXT("/staticroute"),				    EVerb::VERB_GET, TEXT("/staticroute"),				       ShouldMatch);
	Tests.Emplace(EVerb::VERB_GET,     TEXT("/"),							    EVerb::VERB_GET, TEXT("/"),						      	   ShouldMatch);

	// Test verbs.
	Tests.Emplace(EVerb::VERB_PUT,     TEXT("/putroute"),				        EVerb::VERB_PUT, TEXT("/putroute"),					       ShouldMatch);
	Tests.Emplace(EVerb::VERB_GET,     TEXT("/otherputroute"),					EVerb::VERB_PUT, TEXT("/otherputroute"),		       	   ShouldNotMatch);
	Tests.Emplace(EVerb::VERB_PUT,     TEXT("/putdelete"),						EVerb::VERB_PUT | EVerb::VERB_DELETE, TEXT("/putdelete"),  ShouldMatch);
	Tests.Emplace(EVerb::VERB_DELETE,  TEXT("/putdelete2"),						EVerb::VERB_PUT | EVerb::VERB_DELETE, TEXT("/putdelete2"), ShouldMatch);

	// Test path parameters.
	Tests.Emplace(EVerb::VERB_GET,     TEXT("/test/parm1value"),				EVerb::VERB_GET, TEXT("/test/:parm1"),					   ShouldMatch);
	Tests.Emplace(EVerb::VERB_GET,     TEXT("/test/p1v/test2/p2v"),				EVerb::VERB_GET, TEXT("/test/:parm1/test2/:parm2"),		   ShouldMatch);
	Tests.Emplace(EVerb::VERB_GET,     TEXT("/test/p1v/test2/p2v"),				EVerb::VERB_GET, TEXT("/test/:parm1/test2/other"),         ShouldNotMatch);
	Tests.Emplace(EVerb::VERB_GET,     TEXT("/onevalue/twovalue/threevalue"),	EVerb::VERB_GET, TEXT("/:a/:b/:c"),					       ShouldMatch);
	
	// Special case: static routes should match before dynamic routes.
	Tests.Emplace(EVerb::VERB_GET,     TEXT("/route/static"),					EVerb::VERB_GET, TEXT("/route/static"),				       ShouldMatch);
	Tests.Emplace(EVerb::VERB_GET,     TEXT("/route/static"),					EVerb::VERB_GET, TEXT("/route/:dynamic"),			 	   ShouldNotMatch);

	// Test path parameter with verbs
	Tests.Emplace(EVerb::VERB_PUT,	 TEXT("/rt/static"),						EVerb::VERB_GET | EVerb::VERB_PUT, TEXT("/rt/:dynamic"),   ShouldMatch);

	FHttpRequestHandlerRegistrar Registrar;

	for (FHttpPathTest& Test : Tests)
	{
		Test.SetHandler();
		Registrar.AddRoute(MakeShared<FHttpRouteHandleInternal>(Test.TargetRoute.GetPath(), Test.TargetRouteVerb, Test.Handler));
	}

	for (FHttpPathTest& Test : Tests)
	{
		// In case this route was queried by some other test.
		Test.bRouteQueried = false;

		TSharedPtr<FHttpServerRequest> Request = MakeShared<FHttpServerRequest>();
		Request->Verb = Test.QueryVerb;
		Request->RelativePath = Test.TestQuery;

		FHttpRequestHandlerIterator Iterator(Request, Registrar);
		if (const FHttpRequestHandler* RequestHandlerPtr = Iterator.Next())
		{
			[[maybe_unused]] bool bHandled = RequestHandlerPtr->Execute(*Request, Callback);
		}

		if ((Test.bExpectedResult == ShouldMatch && !Test.bRouteQueried) || (Test.bExpectedResult == ShouldNotMatch && Test.bRouteQueried))
		{
			AddError(FString::Printf(TEXT("Expected query %s to have result: %s when targeting route %s"), *Test.TestQuery, Test.bExpectedResult ? TEXT("true") : TEXT("false"), *Test.TargetRoute.GetPath()), 1);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerRequestHandlerLifetimeTest, "System.Online.HttpServer.RequestHandlerLifetime", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerRequestHandlerLifetimeTest::RunTest(const FString& Parameters)
{
	int32 ExecutionCount = 0;
	FHttpRouter Router;
	FHttpRouteOptions Options;
	Options.bDetectClientDisconnect = true;
	const FHttpPath Path(TEXT("/IteratorLifetime"));
	FHttpRouteHandle Route = Router.BindRoute(Path, EHttpServerRequestVerbs::VERB_GET, FHttpRequestHandler::CreateLambda([&ExecutionCount](const FHttpServerRequest&, const FHttpResultCallback&)
	{
		++ExecutionCount;
		return true;
	}), Options);
	const TWeakPtr<const FHttpRouteHandleInternal> WeakRoute = Route;
	const TSharedRef<FHttpServerRequest> Request = MakeShared<FHttpServerRequest>();
	Request->RelativePath = Path;
	Request->Verb = EHttpServerRequestVerbs::VERB_GET;
	FHttpRequestHandlerIterator Iterator = Router.CreateRequestHandlerIterator(Request);
	const FHttpRequestHandler* Handler = Iterator.Next();
	if (!TestNotNull(TEXT("The iterator matches the registered handler"), Handler))
	{
		return false;
	}
	Router.UnbindRoute(Route);
	Route.Reset();
	if (!TestTrue(TEXT("The iterator retains the unbound route before execution"), WeakRoute.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("The retained handler executes after its route is unbound"), Handler->Execute(*Request, FHttpResultCallback()));
	TestEqual(TEXT("The handler executes once"), ExecutionCount, 1);
	TestTrue(TEXT("The matched disconnect option survives unbinding"), Iterator.GetMatchedRouteOptions().bDetectClientDisconnect);
	TestNull(TEXT("The unbound route does not match again"), Iterator.Next());
	TestFalse(TEXT("Advancing releases the previous matched route"), WeakRoute.IsValid());
	TestFalse(TEXT("An unmatched iteration restores default options"), Iterator.GetMatchedRouteOptions().bDetectClientDisconnect);

	bool bRetainedDuringExecution = false;
	FHttpRouteHandle SelfUnbindingRoute;
	TWeakPtr<const FHttpRouteHandleInternal> WeakSelfUnbindingRoute;
	SelfUnbindingRoute = Router.BindRoute(Path, EHttpServerRequestVerbs::VERB_GET, FHttpRequestHandler::CreateLambda([&Router, &SelfUnbindingRoute, &WeakSelfUnbindingRoute, &bRetainedDuringExecution](const FHttpServerRequest&, const FHttpResultCallback&)
	{
		Router.UnbindRoute(SelfUnbindingRoute);
		SelfUnbindingRoute.Reset();
		bRetainedDuringExecution = WeakSelfUnbindingRoute.IsValid();
		return true;
	}), Options);
	WeakSelfUnbindingRoute = SelfUnbindingRoute;
	Request->RelativePath = Path;
	TestTrue(TEXT("The router executes the self-unbinding handler"), Router.Query(Request, FHttpResultCallback()));
	TestTrue(TEXT("The route stays alive until its handler returns"), bRetainedDuringExecution);
	TestFalse(TEXT("Destroying the router's iterator releases the unbound route"), WeakSelfUnbindingRoute.IsValid());
	return true;
}

// ---------------------------------------------------------------------------
// SSE / Streaming Tests
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerResponseStreamingConstructionTest, "System.Online.HttpServer.SSE.ResponseStreamingConstruction", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerResponseStreamingConstructionTest::RunTest(const FString& Parameters)
{
	// Verify individual flag values are distinct
	TestEqual(TEXT("None is 0"), static_cast<uint8>(EHttpServerResponseFlags::None), (uint8)0);
	TestEqual(TEXT("MultipleWriteStream is 1"), static_cast<uint8>(EHttpServerResponseFlags::MultipleWriteStream), (uint8)1);
	TestEqual(TEXT("HasAdditionalWrites is 2"), static_cast<uint8>(EHttpServerResponseFlags::HasAdditionalWrites), (uint8)2);
	TestEqual(TEXT("SkipHeaderWrite is 4"), static_cast<uint8>(EHttpServerResponseFlags::SkipHeaderWrite), (uint8)4);
	TestEqual(TEXT("CloseAfterWrite is 8"), static_cast<uint8>(EHttpServerResponseFlags::CloseAfterWrite), (uint8)8);

	// Verify EnumHasAnyFlags/EnumHasAllFlags
	const EHttpServerResponseFlags Combined = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
	TestTrue(TEXT("HasAnyFlags(Combined, MultipleWriteStream)"), EnumHasAnyFlags(Combined, EHttpServerResponseFlags::MultipleWriteStream));
	TestTrue(TEXT("HasAnyFlags(Combined, HasAdditionalWrites)"), EnumHasAnyFlags(Combined, EHttpServerResponseFlags::HasAdditionalWrites));
	TestTrue(TEXT("HasAllFlags(Combined, both)"), EnumHasAllFlags(Combined, Combined));
	TestFalse(TEXT("HasAllFlags(MultipleWriteStream alone, both)"), EnumHasAllFlags(EHttpServerResponseFlags::MultipleWriteStream, Combined));

	// Verify streaming response construction
	TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
	Response->Code = EHttpServerResponseCodes::Ok;
	Response->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
	Response->StreamingBodyQueue = MakeShared<TQueue<TArray<uint8>, EQueueMode::Spsc>>();
	Response->StreamingBodyComplete = MakeShared<TAtomic<bool>>(false);

	TestTrue(TEXT("StreamingBodyQueue is valid"), Response->StreamingBodyQueue.IsValid());
	TestTrue(TEXT("StreamingBodyComplete is valid"), Response->StreamingBodyComplete.IsValid());
	TestFalse(TEXT("StreamingBodyComplete initially false"), Response->StreamingBodyComplete->Load());

	// Verify queue enqueue/dequeue round-trip
	const FString EventPayload = TEXT("data: hello\n\n");
	FTCHARToUTF8 Utf8(*EventPayload);
	TArray<uint8> EnqueuedData(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	Response->StreamingBodyQueue->Enqueue(EnqueuedData);

	TArray<uint8> DequeuedData;
	TestTrue(TEXT("Dequeue succeeds"), Response->StreamingBodyQueue->Dequeue(DequeuedData));
	TestEqual(TEXT("Dequeued data matches enqueued"), DequeuedData, EnqueuedData);

	// Verify completion signal
	Response->StreamingBodyComplete->Store(true);
	TestTrue(TEXT("StreamingBodyComplete is true after store"), Response->StreamingBodyComplete->Load());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerWriteContextFlagQueriesTest, "System.Online.HttpServer.SSE.WriteContextFlagQueries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerWriteContextFlagQueriesTest::RunTest(const FString& Parameters)
{
	// Construct with nullptr socket - flag queries never touch the socket
	FHttpConnectionResponseWriteContext WriteContext(nullptr);

	// Before ResetContext: no response set
	TestFalse(TEXT("IsMultipleWriteStream before reset"), WriteContext.IsMultipleWriteStream());
	TestFalse(TEXT("HasAdditionalWrites before reset"), WriteContext.HasAdditionalWrites());

	// No flags
	{
		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Flags = EHttpServerResponseFlags::None;
		WriteContext.ResetContext(MoveTemp(Response));
		TestFalse(TEXT("IsMultipleWriteStream with None"), WriteContext.IsMultipleWriteStream());
		TestFalse(TEXT("HasAdditionalWrites with None"), WriteContext.HasAdditionalWrites());
	}

	// MultipleWriteStream only
	{
		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Flags = EHttpServerResponseFlags::MultipleWriteStream;
		WriteContext.ResetContext(MoveTemp(Response));
		TestTrue(TEXT("IsMultipleWriteStream with MultipleWriteStream"), WriteContext.IsMultipleWriteStream());
		TestFalse(TEXT("HasAdditionalWrites with MultipleWriteStream only"), WriteContext.HasAdditionalWrites());
	}

	// MultipleWriteStream | HasAdditionalWrites
	{
		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
		WriteContext.ResetContext(MoveTemp(Response));
		TestTrue(TEXT("IsMultipleWriteStream with both"), WriteContext.IsMultipleWriteStream());
		TestTrue(TEXT("HasAdditionalWrites with both"), WriteContext.HasAdditionalWrites());
	}

	// HasAdditionalWrites alone (without MultipleWriteStream) - should be false
	{
		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Flags = EHttpServerResponseFlags::HasAdditionalWrites;
		WriteContext.ResetContext(MoveTemp(Response));
		TestFalse(TEXT("IsMultipleWriteStream with HasAdditionalWrites alone"), WriteContext.IsMultipleWriteStream());
		TestFalse(TEXT("HasAdditionalWrites without MultipleWriteStream"), WriteContext.HasAdditionalWrites());
	}

	// All three flags
	{
		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites | EHttpServerResponseFlags::SkipHeaderWrite;
		WriteContext.ResetContext(MoveTemp(Response));
		TestTrue(TEXT("IsMultipleWriteStream with all flags"), WriteContext.IsMultipleWriteStream());
		TestTrue(TEXT("HasAdditionalWrites with all flags"), WriteContext.HasAdditionalWrites());
	}

	return true;
}

namespace HttpServerTestHelpers
{
	class FHttpServerTestSocket : public FSocket
	{
	public:
		explicit FHttpServerTestSocket(FUniqueSocket InSocket)
			: FSocket(InSocket->GetSocketType(), InSocket->GetDescription(), InSocket->GetProtocol())
			, Socket(MoveTemp(InSocket))
		{
		}

		virtual bool Send(const uint8* Data, int32 Count, int32& BytesSent) override
		{
			// Loopback buffers can drain without a client read, so hold writes until the test releases them.
			if (bWritesBlocked)
			{
				BytesSent = 0;
				return true;
			}
			return Socket->Send(Data, Count, BytesSent);
		}

		virtual bool Shutdown(ESocketShutdownMode Mode) override { return Socket->Shutdown(Mode); }
		virtual bool Close() override { return Socket->Close(); }
		virtual bool Bind(const FInternetAddr& Address) override { return Socket->Bind(Address); }
		virtual bool Connect(const FInternetAddr& Address) override { return Socket->Connect(Address); }
		virtual bool Listen(int32 MaxBacklog) override { return Socket->Listen(MaxBacklog); }
		virtual bool WaitForPendingConnection(bool& bHasPendingConnection, const FTimespan& WaitTime) override { return Socket->WaitForPendingConnection(bHasPendingConnection, WaitTime); }
		virtual bool HasPendingData(uint32& PendingDataSize) override { return Socket->HasPendingData(PendingDataSize); }
		virtual FSocket* Accept(const FString& Description) override { return Socket->Accept(Description); }
		virtual FSocket* Accept(FInternetAddr& Address, const FString& Description) override { return Socket->Accept(Address, Description); }
		virtual bool Recv(uint8* Data, int32 BufferSize, int32& BytesRead, ESocketReceiveFlags::Type Flags = ESocketReceiveFlags::None) override { return Socket->Recv(Data, BufferSize, BytesRead, Flags); }
		virtual bool Wait(ESocketWaitConditions::Type Condition, FTimespan WaitTime) override { return Socket->Wait(Condition, WaitTime); }
		virtual ESocketConnectionState GetConnectionState() override { return Socket->GetConnectionState(); }
		virtual void GetAddress(FInternetAddr& Address) override { Socket->GetAddress(Address); }
		virtual bool GetPeerAddress(FInternetAddr& Address) override { return Socket->GetPeerAddress(Address); }
		virtual bool SetNonBlocking(bool bIsNonBlocking = true) override { return Socket->SetNonBlocking(bIsNonBlocking); }
		virtual bool SetBroadcast(bool bAllowBroadcast = true) override { return Socket->SetBroadcast(bAllowBroadcast); }
		virtual bool SetNoDelay(bool bIsNoDelay = true) override { return Socket->SetNoDelay(bIsNoDelay); }
		virtual bool JoinMulticastGroup(const FInternetAddr& GroupAddress) override { return Socket->JoinMulticastGroup(GroupAddress); }
		virtual bool JoinMulticastGroup(const FInternetAddr& GroupAddress, const FInternetAddr& InterfaceAddress) override { return Socket->JoinMulticastGroup(GroupAddress, InterfaceAddress); }
		virtual bool LeaveMulticastGroup(const FInternetAddr& GroupAddress) override { return Socket->LeaveMulticastGroup(GroupAddress); }
		virtual bool LeaveMulticastGroup(const FInternetAddr& GroupAddress, const FInternetAddr& InterfaceAddress) override { return Socket->LeaveMulticastGroup(GroupAddress, InterfaceAddress); }
		virtual bool SetMulticastLoopback(bool bLoopback) override { return Socket->SetMulticastLoopback(bLoopback); }
		virtual bool SetMulticastTtl(uint8 TimeToLive) override { return Socket->SetMulticastTtl(TimeToLive); }
		virtual bool SetMulticastInterface(const FInternetAddr& InterfaceAddress) override { return Socket->SetMulticastInterface(InterfaceAddress); }
		virtual bool SetReuseAddr(bool bAllowReuse = true) override { return Socket->SetReuseAddr(bAllowReuse); }
		virtual bool SetLinger(bool bShouldLinger = true, int32 Timeout = 0) override { return Socket->SetLinger(bShouldLinger, Timeout); }
		virtual bool SetRecvErr(bool bUseErrorQueue = true) override { return Socket->SetRecvErr(bUseErrorQueue); }
		virtual bool SetSendBufferSize(int32 Size, int32& NewSize) override { return Socket->SetSendBufferSize(Size, NewSize); }
		virtual bool SetReceiveBufferSize(int32 Size, int32& NewSize) override { return Socket->SetReceiveBufferSize(Size, NewSize); }
		virtual int32 GetPortNo() override { return Socket->GetPortNo(); }

		bool bWritesBlocked = false;

	private:
		FUniqueSocket Socket;
	};

	// Helper: create a loopback TCP socket pair for integration testing
	struct FLoopbackSocketPair
	{
		FSocket* ServerSocket = nullptr;
		FSocket* ClientSocket = nullptr;
		FSocket* ListenerSocket = nullptr;
		ISocketSubsystem* SocketSubsystem = nullptr;
		bool bValid = false;

		bool Create()
		{
			SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
			if (!SocketSubsystem)
			{
				return false;
			}

			// Create listener
			ListenerSocket = SocketSubsystem->CreateSocket(NAME_Stream, TEXT("TestListener"), false);
			if (!ListenerSocket)
			{
				return false;
			}

			TSharedRef<FInternetAddr> ListenerAddr = SocketSubsystem->CreateInternetAddr();
			ListenerAddr->SetIp(0x7F000001); // 127.0.0.1
			ListenerAddr->SetPort(0); // OS-assigned

			if (!ListenerSocket->Bind(*ListenerAddr))
			{
				Destroy();
				return false;
			}
			if (!ListenerSocket->Listen(1))
			{
				Destroy();
				return false;
			}

			// Get the assigned port
			TSharedRef<FInternetAddr> BoundAddr = SocketSubsystem->CreateInternetAddr();
			ListenerSocket->GetAddress(*BoundAddr);
			int32 Port = BoundAddr->GetPort();

			// Create client and connect
			ClientSocket = SocketSubsystem->CreateSocket(NAME_Stream, TEXT("TestClient"), false);
			if (!ClientSocket)
			{
				Destroy();
				return false;
			}

			TSharedRef<FInternetAddr> ConnectAddr = SocketSubsystem->CreateInternetAddr();
			ConnectAddr->SetIp(0x7F000001);
			ConnectAddr->SetPort(Port);
			if (!ClientSocket->Connect(*ConnectAddr))
			{
				Destroy();
				return false;
			}

			// Accept server-side connection
			bool bHasPendingConnection = false;
			ListenerSocket->WaitForPendingConnection(bHasPendingConnection, FTimespan::FromSeconds(2.0));
			if (!bHasPendingConnection)
			{
				Destroy();
				return false;
			}
			ServerSocket = ListenerSocket->Accept(TEXT("TestServerConn"));
			if (!ServerSocket)
			{
				Destroy();
				return false;
			}

			// Set non-blocking
			ServerSocket->SetNonBlocking(true);
			ClientSocket->SetNonBlocking(true);

			bValid = true;
			return true;
		}

		void Destroy()
		{
			if (SocketSubsystem)
			{
				if (ServerSocket)
				{
					SocketSubsystem->DestroySocket(ServerSocket);
					ServerSocket = nullptr;
				}
				if (ClientSocket)
				{
					SocketSubsystem->DestroySocket(ClientSocket);
					ClientSocket = nullptr;
				}
				if (ListenerSocket)
				{
					SocketSubsystem->DestroySocket(ListenerSocket);
					ListenerSocket = nullptr;
				}
			}
			bValid = false;
		}

		~FLoopbackSocketPair()
		{
			Destroy();
		}
	};

	// Read all available data from socket with a small wait. With ExpectedText, keep reading until it arrives, no data is readable after WaitSeconds, or the peer closes the socket or fails, because loopback can make the segments of one response readable microseconds apart.
	static FString ReadAllFromSocket(FSocket* Socket, float WaitSeconds = 0.5f, const TCHAR* ExpectedText = nullptr)
	{
		const double DeadlineSeconds = FPlatformTime::Seconds() + WaitSeconds;

		TArray<uint8> Buffer;
		FString Output;
		uint8 ReadBuf[4096];
		int32 BytesRead = 0;
		bool bRecvSuccess = true;

		do
		{
			// Wait for data to arrive
			if (!Socket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(FMath::Max(DeadlineSeconds - FPlatformTime::Seconds(), 0.0))))
			{
				break;
			}

			while (true)
			{
				// `Recv` returns true with no bytes when the socket would block, and false when the peer closes or on an error.
				bRecvSuccess = Socket->Recv(ReadBuf, sizeof(ReadBuf), BytesRead);
				if (!bRecvSuccess || BytesRead <= 0)
				{
					break;
				}
				Buffer.Append(ReadBuf, BytesRead);
			}

			FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(Buffer.GetData()), Buffer.Num());
			Output = FString::ConstructFromPtrSize(Converter.Get(), Converter.Length());
		}
		while (bRecvSuccess && ExpectedText && !Output.Contains(ExpectedText));

		return Output;
	}

	// Drive WriteStream in a loop until Done or max iterations
	static EHttpConnectionContextState DriveWriteStream(FHttpConnectionResponseWriteContext& WriteContext, int32 MaxIterations = 1000)
	{
		EHttpConnectionContextState LastState = EHttpConnectionContextState::Continue;
		for (int32 i = 0; i < MaxIterations; ++i)
		{
			LastState = WriteContext.WriteStream(0.016f);
			if (LastState != EHttpConnectionContextState::Continue)
			{
				return LastState;
			}
		}
		return LastState;
	}

	static EHttpConnectionContextState ReadRequestFromSocket(FAutomationTestBase& Test, const FLoopbackSocketPair& Sockets, FHttpConnectionRequestReadContext& ReadContext, const FString& RequestText)
	{
		ReadContext.ResetContext();
		const FTCHARToUTF8 RequestUtf8(*RequestText);
		int32 BytesSent = 0;
		const bool bSent = Sockets.ClientSocket->Send(reinterpret_cast<const uint8*>(RequestUtf8.Get()), RequestUtf8.Length(), BytesSent);
		Test.TestTrue(TEXT("Request sent"), bSent);
		Test.TestEqual(TEXT("Complete request sent"), BytesSent, RequestUtf8.Length());
		if (!bSent || BytesSent != RequestUtf8.Length())
		{
			return EHttpConnectionContextState::Error;
		}

		EHttpConnectionContextState State = EHttpConnectionContextState::Continue;
		const double DeadlineSeconds = FPlatformTime::Seconds() + 2.0;
		while (State == EHttpConnectionContextState::Continue && FPlatformTime::Seconds() < DeadlineSeconds)
		{
			if (Sockets.ServerSocket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromMilliseconds(10)))
			{
				State = ReadContext.ReadStream(0.0f);
			}
		}
		return State;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerSplitHeaderLineEndingTest, "System.Online.HttpServer.Request.SplitHeaderLineEnding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerSplitHeaderLineEndingTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;

	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("Socket pair created"), Sockets.Create()))
	{
		return false;
	}

	FHttpConnectionRequestReadContext ReadContext(Sockets.ServerSocket);
	const FTCHARToUTF8 FirstPart(TEXT("POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 1\r"));
	int32 BytesSent = 0;
	if (!TestTrue(TEXT("First part sent"), Sockets.ClientSocket->Send(reinterpret_cast<const uint8*>(FirstPart.Get()), FirstPart.Length(), BytesSent)) || !TestEqual(TEXT("First part complete"), BytesSent, FirstPart.Length()))
	{
		return false;
	}
	if (!TestTrue(TEXT("First part readable"), Sockets.ServerSocket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(2.0))))
	{
		return false;
	}
	TestTrue(TEXT("Split carriage return waits for its line feed"), ReadContext.ReadStream(0.0f) == EHttpConnectionContextState::Continue);

	const FTCHARToUTF8 SecondPart(TEXT("\n\r\n\n"));
	if (!TestTrue(TEXT("Second part sent"), Sockets.ClientSocket->Send(reinterpret_cast<const uint8*>(SecondPart.Get()), SecondPart.Length(), BytesSent)) || !TestEqual(TEXT("Second part complete"), BytesSent, SecondPart.Length()))
	{
		return false;
	}
	EHttpConnectionContextState State = EHttpConnectionContextState::Continue;
	const double DeadlineSeconds = FPlatformTime::Seconds() + 2.0;
	while (State == EHttpConnectionContextState::Continue && FPlatformTime::Seconds() < DeadlineSeconds)
	{
		if (Sockets.ServerSocket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromMilliseconds(10)))
		{
			State = ReadContext.ReadStream(0.0f);
		}
	}
	TestTrue(TEXT("Split header and bare line feed in body complete"), State == EHttpConnectionContextState::Done);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerWriteContextStreamingTest, "System.Online.HttpServer.SSE.WriteContextStreaming", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerWriteContextStreamingTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;

	// --- Sub-test A: Normal response includes Content-Length ---
	{
		FLoopbackSocketPair Sockets;
		if (!TestTrue(TEXT("A: Socket pair created"), Sockets.Create()))
		{
			return false;
		}

		FHttpConnectionResponseWriteContext WriteContext(Sockets.ServerSocket);

		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Code = EHttpServerResponseCodes::Ok;
		Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		const FString BodyStr = TEXT("hello");
		FTCHARToUTF8 BodyUtf8(*BodyStr);
		Response->Body.Append(reinterpret_cast<const uint8*>(BodyUtf8.Get()), BodyUtf8.Length());

		WriteContext.ResetContext(MoveTemp(Response));
		EHttpConnectionContextState State = DriveWriteStream(WriteContext);
		TestEqual(TEXT("A: WriteStream returns Done"), State, EHttpConnectionContextState::Done);

		const FString Output = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("hello"));
		TestTrue(TEXT("A: Response contains content-length"), Output.Contains(TEXT("content-length: 5")));
		TestTrue(TEXT("A: Response contains body"), Output.Contains(TEXT("hello")));
	}

	// --- Sub-test B: MultipleWriteStream suppresses Content-Length ---
	{
		FLoopbackSocketPair Sockets;
		if (!TestTrue(TEXT("B: Socket pair created"), Sockets.Create()))
		{
			return false;
		}

		FHttpConnectionResponseWriteContext WriteContext(Sockets.ServerSocket);

		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Code = EHttpServerResponseCodes::Ok;
		Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		Response->Flags = EHttpServerResponseFlags::MultipleWriteStream;
		const FString EventStr = TEXT("event: ping\n\n");
		FTCHARToUTF8 EventUtf8(*EventStr);
		Response->Body.Append(reinterpret_cast<const uint8*>(EventUtf8.Get()), EventUtf8.Length());

		WriteContext.ResetContext(MoveTemp(Response));
		EHttpConnectionContextState State = DriveWriteStream(WriteContext);
		TestEqual(TEXT("B: WriteStream returns Done"), State, EHttpConnectionContextState::Done);

		const FString Output = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("\r\n0\r\n\r\n"));
		TestFalse(TEXT("B: No content-length header for stream"), Output.Contains(TEXT("content-length")));
		TestTrue(TEXT("B: Body present"), Output.Contains(TEXT("event: ping")));
	}

	// --- Sub-test C: StreamingBodyQueue also suppresses Content-Length ---
	{
		FLoopbackSocketPair Sockets;
		if (!TestTrue(TEXT("C: Socket pair created"), Sockets.Create()))
		{
			return false;
		}

		FHttpConnectionResponseWriteContext WriteContext(Sockets.ServerSocket);

		TSharedPtr<TQueue<TArray<uint8>, EQueueMode::Spsc>> Queue = MakeShared<TQueue<TArray<uint8>, EQueueMode::Spsc>>();
		// Enqueue a single chunk, then mark complete — the queue path requires at least one
		// produced chunk to un-defer headers (producer always writes before signaling complete).
		{
			const FString Chunk = TEXT("data: only\n\n");
			FTCHARToUTF8 Utf8(*Chunk);
			TArray<uint8> ChunkData(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
			Queue->Enqueue(MoveTemp(ChunkData));
		}

		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Code = EHttpServerResponseCodes::Ok;
		Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		Response->StreamingBodyQueue = Queue;
		Response->StreamingBodyComplete = MakeShared<TAtomic<bool>>(true); // already complete after the single enqueue

		WriteContext.ResetContext(MoveTemp(Response));
		EHttpConnectionContextState State = DriveWriteStream(WriteContext);
		TestEqual(TEXT("C: WriteStream returns Done"), State, EHttpConnectionContextState::Done);

		const FString Output = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("\r\n0\r\n\r\n"));
		TestFalse(TEXT("C: No content-length for queue-based streaming"), Output.Contains(TEXT("content-length")));
		TestTrue(TEXT("C: Body present"), Output.Contains(TEXT("data: only")));
	}

	// --- Sub-test D: SkipHeaderWrite produces body-only output ---
	{
		FLoopbackSocketPair Sockets;
		if (!TestTrue(TEXT("D: Socket pair created"), Sockets.Create()))
		{
			return false;
		}

		FHttpConnectionResponseWriteContext WriteContext(Sockets.ServerSocket);

		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Code = EHttpServerResponseCodes::Ok;
		Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		Response->Flags = EHttpServerResponseFlags::SkipHeaderWrite;
		const FString ChunkStr = TEXT("data: chunk2\n\n");
		FTCHARToUTF8 ChunkUtf8(*ChunkStr);
		Response->Body.Append(reinterpret_cast<const uint8*>(ChunkUtf8.Get()), ChunkUtf8.Length());

		// A SkipHeaderWrite continuation inherits its framing from the response that opened the
		// stream. Seed that framing with an opener ResetContext (MWS|HAW, empty body) exactly as the
		// open->mid->final lifecycle does in production; the opener's unsent headers are cleared by
		// the continuation's ResetContext below, so only the continuation body reaches the wire.
		{
			TUniquePtr<FHttpServerResponse> Opener = MakeUnique<FHttpServerResponse>();
			Opener->Code = EHttpServerResponseCodes::Ok;
			Opener->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
			Opener->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
			WriteContext.ResetContext(MoveTemp(Opener));
		}

		WriteContext.ResetContext(MoveTemp(Response));
		EHttpConnectionContextState State = DriveWriteStream(WriteContext);
		TestEqual(TEXT("D: WriteStream returns Done"), State, EHttpConnectionContextState::Done);

		const FString Output = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("\r\n0\r\n\r\n"));
		TestFalse(TEXT("D: No HTTP status line"), Output.StartsWith(TEXT("HTTP/")));
		TestTrue(TEXT("D: Body content present"), Output.Contains(TEXT("data: chunk2")));
	}

	// --- Sub-test E: StreamingBodyQueue draining and completion ---
	{
		FLoopbackSocketPair Sockets;
		if (!TestTrue(TEXT("E: Socket pair created"), Sockets.Create()))
		{
			return false;
		}

		FHttpConnectionResponseWriteContext WriteContext(Sockets.ServerSocket);

		TSharedPtr<TQueue<TArray<uint8>, EQueueMode::Spsc>> Queue = MakeShared<TQueue<TArray<uint8>, EQueueMode::Spsc>>();
		TSharedPtr<TAtomic<bool>> Complete = MakeShared<TAtomic<bool>>(false);

		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Code = EHttpServerResponseCodes::Ok;
		Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		Response->StreamingBodyQueue = Queue;
		Response->StreamingBodyComplete = Complete;

		WriteContext.ResetContext(MoveTemp(Response));

		// Write headers, should Continue (queue empty, not complete)
		EHttpConnectionContextState State = WriteContext.WriteStream(0.016f);
		// May need a few iterations to finish writing headers
		for (int32 i = 0; i < 100 && State == EHttpConnectionContextState::Continue; ++i)
		{
			State = WriteContext.WriteStream(0.016f);
		}
		// After headers written and body empty, should still Continue since not complete
		TestEqual(TEXT("E: Continue while stream incomplete"), State, EHttpConnectionContextState::Continue);

		// Enqueue first event
		{
			const FString Event1 = TEXT("data: event1\n\n");
			FTCHARToUTF8 Utf8(*Event1);
			TArray<uint8> EventData(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
			Queue->Enqueue(MoveTemp(EventData));
		}

		// Drive a few writes to flush first event
		for (int32 i = 0; i < 100; ++i)
		{
			State = WriteContext.WriteStream(0.016f);
			if (State != EHttpConnectionContextState::Continue)
			{
				break;
			}
		}
		TestEqual(TEXT("E: Still Continue after first event"), State, EHttpConnectionContextState::Continue);

		// Enqueue second event and signal completion
		{
			const FString Event2 = TEXT("data: event2\n\n");
			FTCHARToUTF8 Utf8(*Event2);
			TArray<uint8> EventData(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
			Queue->Enqueue(MoveTemp(EventData));
		}
		Complete->Store(true);

		State = DriveWriteStream(WriteContext);
		TestEqual(TEXT("E: Done after completion signaled"), State, EHttpConnectionContextState::Done);

		const FString Output = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("\r\n0\r\n\r\n"));
		TestTrue(TEXT("E: Contains event1"), Output.Contains(TEXT("data: event1")));
		TestTrue(TEXT("E: Contains event2"), Output.Contains(TEXT("data: event2")));
	}

	// --- Sub-test F: Connection stays alive while stream incomplete ---
	{
		FLoopbackSocketPair Sockets;
		if (!TestTrue(TEXT("F: Socket pair created"), Sockets.Create()))
		{
			return false;
		}

		FHttpConnectionResponseWriteContext WriteContext(Sockets.ServerSocket);

		TSharedPtr<TQueue<TArray<uint8>, EQueueMode::Spsc>> Queue = MakeShared<TQueue<TArray<uint8>, EQueueMode::Spsc>>();
		TSharedPtr<TAtomic<bool>> Complete = MakeShared<TAtomic<bool>>(false);

		// Pre-enqueue a chunk so there's data to write
		{
			const FString Chunk = TEXT("data: keepalive\n\n");
			FTCHARToUTF8 Utf8(*Chunk);
			TArray<uint8> ChunkData(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
			Queue->Enqueue(MoveTemp(ChunkData));
		}

		TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
		Response->Code = EHttpServerResponseCodes::Ok;
		Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		Response->StreamingBodyQueue = Queue;
		Response->StreamingBodyComplete = Complete;

		WriteContext.ResetContext(MoveTemp(Response));

		// Drive writes until chunk is flushed
		EHttpConnectionContextState State = EHttpConnectionContextState::Continue;
		for (int32 i = 0; i < 1000 && State == EHttpConnectionContextState::Continue; ++i)
		{
			State = WriteContext.WriteStream(0.016f);
		}
		// Queue is drained but not marked complete - should be Continue
		TestEqual(TEXT("F: Continue when stream not complete"), State, EHttpConnectionContextState::Continue);

		// Now mark complete
		Complete->Store(true);
		State = WriteContext.WriteStream(0.016f);
		TestEqual(TEXT("F: Done after marking complete"), State, EHttpConnectionContextState::Done);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerReadErrorDisconnectOptionTest, "System.Online.HttpServer.ReadErrorDisconnectOption", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerReadErrorDisconnectOptionTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;
	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("The read-error socket pair opens"), Sockets.Create()))
	{
		return false;
	}
	FHttpServerTestSocket* const ServerSocket = new FHttpServerTestSocket(FUniqueSocket(Sockets.ServerSocket, FSocketDeleter(Sockets.SocketSubsystem)));
	auto Router = MakeShared<FHttpRouter>();
	auto Connection = MakeShared<FHttpConnection>(ServerSocket, Router, 0, 0);
	Sockets.ServerSocket = nullptr;
	bool bHandlerInvoked = false;
	FHttpRouteOptions Options;
	Options.bDetectClientDisconnect = true;
	FHttpRouteHandle Handle = Router->BindRoute(FHttpPath(TEXT("/ready")), EHttpServerRequestVerbs::VERB_GET, FHttpRequestHandler::CreateLambda([&](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
	{
		bHandlerInvoked = true;
		OnComplete(FHttpServerResponse::Create(FString(TEXT("ready")), TEXT("text/plain")));
		return true;
	}), Options);
	const FTCHARToUTF8 FirstRequest(TEXT("GET /ready HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n"));
	int32 BytesSent = 0;
	TestTrue(TEXT("The opted-in request is sent"), Sockets.ClientSocket->Send(reinterpret_cast<const uint8*>(FirstRequest.Get()), FirstRequest.Length(), BytesSent));
	for (int32 Attempt = 0; Attempt < 1000 && !bHandlerInvoked; ++Attempt)
	{
		Connection->Tick(0.0f);
	}
	if (!TestTrue(TEXT("The opted-in response completes before the next request"), bHandlerInvoked && Connection->GetState() == EHttpConnectionState::AwaitingRead))
	{
		Connection->RequestDestroy(false);
		Router->UnbindRoute(Handle);
		return false;
	}
	TestTrue(TEXT("The opted-in response arrives"), ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("ready")).Contains(TEXT("ready")));
	const FTCHARToUTF8 InvalidRequest(TEXT("GET /invalid HTTP/1.1\r\nHost: localhost\r\nContent-Length: -1\r\n\r\n"));
	TestTrue(TEXT("The malformed request is sent"), Sockets.ClientSocket->Send(reinterpret_cast<const uint8*>(InvalidRequest.Get()), InvalidRequest.Length(), BytesSent));
	TestTrue(TEXT("The client half-closes after its malformed request"), Sockets.ClientSocket->Shutdown(ESocketShutdownMode::Write));
	TestTrue(TEXT("The malformed request reaches the server"), ServerSocket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(1)));

	ServerSocket->bWritesBlocked = true;
	AddExpectedError(TEXT("errors.com.epicgames.httpserver.invalid_content_length_header"), EAutomationExpectedErrorFlags::Contains, 1);
	Connection->Tick(0.0f);
	// One read takes one receive, so a request split across segments needs further ticks before the parser error response starts.
	for (int32 Attempt = 0; Attempt < 100 && Connection->GetState() == EHttpConnectionState::Reading; ++Attempt)
	{
		ServerSocket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromMilliseconds(10));
		Connection->Tick(0.0f);
	}
	if (TestEqual(TEXT("The parser error response remains pending"), Connection->GetState(), EHttpConnectionState::Writing))
	{
		TestTrue(TEXT("The half-close reaches the pending writer"), ServerSocket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(1)));
		Connection->Tick(0.0f);
		TestEqual(TEXT("The half-closed parser error response keeps writing after an opted-in request"), Connection->GetState(), EHttpConnectionState::Writing);
		ServerSocket->bWritesBlocked = false;
		for (int32 Attempt = 0; Attempt < 1000 && Connection->GetState() == EHttpConnectionState::Writing; ++Attempt)
		{
			Connection->Tick(0.0f);
			FPlatformProcess::Sleep(0.001f);
		}
		TestEqual(TEXT("The connection closes after the parser error response completes"), Connection->GetState(), EHttpConnectionState::Destroyed);
		const FString ErrorResponse = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("invalid_content_length_header"));
		TestTrue(TEXT("The half-closed client receives the bad request status"), ErrorResponse.StartsWith(TEXT("HTTP/1.1 400")));
		TestTrue(TEXT("The half-closed client receives the parser error body"), ErrorResponse.Contains(TEXT("invalid_content_length_header")));
	}
	Connection->RequestDestroy(false);
	Router->UnbindRoute(Handle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerStreamingQueueInitialBodyTest, "System.Online.HttpServer.SSE.QueueInitialBody", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerStreamingQueueInitialBodyTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;
	for (HttpVersion::EHttpServerHttpVersion Version : { HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1, HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_0 })
	{
		FLoopbackSocketPair Sockets;
		if (!TestTrue(TEXT("The initial-body socket pair opens"), Sockets.Create()))
		{
			return false;
		}

		auto Queue = MakeShared<TQueue<TArray<uint8>, EQueueMode::Spsc>>();
		auto Complete = MakeShared<TAtomic<bool>>(false);
		auto Response = MakeUnique<FHttpServerResponse>();
		Response->Code = EHttpServerResponseCodes::Ok;
		Response->HttpVersion = Version;
		Response->StreamingBodyQueue = Queue;
		Response->StreamingBodyComplete = Complete;
		const FString InitialEvent = TEXT("data: initial\n\n");
		const FTCHARToUTF8 InitialBytes(*InitialEvent);
		Response->Body.Append(reinterpret_cast<const uint8*>(InitialBytes.Get()), InitialBytes.Length());
		FHttpConnectionResponseWriteContext WriteContext(Sockets.ServerSocket);
		WriteContext.ResetContext(MoveTemp(Response));
		TestEqual(TEXT("The initial body writes while the producer waits"), WriteContext.WriteStream(0.016f), EHttpConnectionContextState::Continue);
		const FString InitialOutput = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, *InitialEvent);
		TestTrue(TEXT("The response headers arrive before any queued chunk"), InitialOutput.StartsWith(FString::Printf(TEXT("%s 200\r\n"), *HttpVersion::ToString(Version))));
		TestTrue(TEXT("The initial body arrives before any queued chunk"), InitialOutput.Contains(InitialEvent));

		const FString QueuedEvent = TEXT("data: queued\n\n");
		const FTCHARToUTF8 QueuedBytes(*QueuedEvent);
		Queue->Enqueue(TArray<uint8>(reinterpret_cast<const uint8*>(QueuedBytes.Get()), QueuedBytes.Length()));
		Complete->Store(true);
		TestEqual(TEXT("The queued body finishes after the initial body"), DriveWriteStream(WriteContext), EHttpConnectionContextState::Done);
		const FString QueuedOutput = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, Version == HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1 ? TEXT("0\r\n\r\n") : *QueuedEvent);
		TestTrue(TEXT("The queued event arrives intact"), QueuedOutput.Contains(QueuedEvent));
		if (Version == HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1)
		{
			TestTrue(TEXT("The initial body uses chunked framing"), InitialOutput.Contains(TEXT("transfer-encoding: chunked")));
			TestTrue(TEXT("The queued body precedes the chunked terminator"), QueuedOutput.EndsWith(QueuedEvent + TEXT("\r\n0\r\n\r\n")));
		}
		else
		{
			TestFalse(TEXT("The initial body has no chunked framing on HTTP/1.0"), InitialOutput.Contains(TEXT("transfer-encoding")));
			TestTrue(TEXT("The initial body uses raw framing on HTTP/1.0"), InitialOutput.EndsWith(InitialEvent));
			TestEqual(TEXT("The queued body has no chunked terminator on HTTP/1.0"), QueuedOutput, QueuedEvent);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerStreamingQueueRetentionTest, "System.Online.HttpServer.SSE.QueueRetention", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerStreamingQueueRetentionTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;
	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("Socket pair created"), Sockets.Create()))
	{
		return false;
	}

	auto Queue = MakeShared<TQueue<TArray<uint8>, EQueueMode::Spsc>>();
	auto Complete = MakeShared<TAtomic<bool>>(false);
	auto Response = MakeUnique<FHttpServerResponse>();
	Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
	Response->StreamingBodyQueue = Queue;
	Response->StreamingBodyComplete = Complete;
	const FHttpServerResponse* RetainedResponse = Response.Get();
	FHttpConnectionResponseWriteContext WriteContext(Sockets.ServerSocket);
	WriteContext.ResetContext(MoveTemp(Response));
	TestEqual(TEXT("An idle producer remains open before its first chunk"), WriteContext.WriteStream(10.0f), EHttpConnectionContextState::Continue);
	TestEqual(TEXT("Waiting for the first chunk does not time out"), WriteContext.GetElapsedIdleTime(), 0.0f);

	for (int32 Index = 0; Index < 64; ++Index)
	{
		const FString Event = FString::Printf(TEXT("data: %d\n\n"), Index);
		const FTCHARToUTF8 EventBytes(*Event);
		Queue->Enqueue(TArray<uint8>(reinterpret_cast<const uint8*>(EventBytes.Get()), EventBytes.Length()));
	}
	TestEqual(TEXT("An open producer drains a healthy queued burst in one call"), WriteContext.WriteStream(0.016f), EHttpConnectionContextState::Continue);
	TestTrue(TEXT("The healthy queued burst is fully consumed"), Queue->IsEmpty());
	TestTrue(TEXT("Consumed body storage is released"), RetainedResponse->Body.IsEmpty());
	TestEqual(TEXT("Consumed body allocation is released"), RetainedResponse->Body.GetAllocatedSize(), SIZE_T(0));
	const FString Output = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("data: 63\n\n"));
	TestEqual(TEXT("An idle producer survives the write timeout after a chunk"), WriteContext.WriteStream(10.0f), EHttpConnectionContextState::Continue);
	TestEqual(TEXT("An idle producer has no pending socket deadline"), WriteContext.GetElapsedIdleTime(), 0.0f);
	int32 PreviousEventPosition = INDEX_NONE;
	for (int32 Index = 0; Index < 64; ++Index)
	{
		const int32 EventPosition = Output.Find(FString::Printf(TEXT("data: %d\n\n"), Index), ESearchCase::CaseSensitive);
		TestTrue(TEXT("Each event arrives intact and in order"), EventPosition > PreviousEventPosition);
		PreviousEventPosition = EventPosition;
	}
	for (int32 Index = 0; Index < 64; ++Index)
	{
		Queue->Enqueue(TArray<uint8>());
	}
	Queue->Enqueue(TArray<uint8>{ 'e', 'n', 'd' });
	Complete->Store(true);
	TestEqual(TEXT("Completion drains queued empty chunks and data in one healthy call"), WriteContext.WriteStream(8.0f), EHttpConnectionContextState::Done);
	TestEqual(TEXT("Empty queued chunks have no pending socket deadline"), WriteContext.GetElapsedIdleTime(), 0.0f);
	TestTrue(TEXT("The completed queue is fully consumed"), Queue->IsEmpty());
	const FString Ending = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("0\r\n\r\n"));
	TestTrue(TEXT("The final chunk precedes the terminator"), Ending.EndsWith(TEXT("3\r\nend\r\n0\r\n\r\n")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerStreamingQueueBackpressureTest, "System.Online.HttpServer.SSE.QueueBackpressure", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerStreamingQueueBackpressureTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;
	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("Socket pair created"), Sockets.Create()))
	{
		return false;
	}
	FHttpServerTestSocket ServerSocket(FUniqueSocket(Sockets.ServerSocket, FSocketDeleter(Sockets.SocketSubsystem)));
	Sockets.ServerSocket = nullptr;
	auto Queue = MakeShared<TQueue<TArray<uint8>, EQueueMode::Spsc>>();
	auto Complete = MakeShared<TAtomic<bool>>(false);
	auto Response = MakeUnique<FHttpServerResponse>();
	Response->Code = EHttpServerResponseCodes::Ok;
	Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
	Response->StreamingBodyQueue = Queue;
	Response->StreamingBodyComplete = Complete;
	const FHttpServerResponse* RetainedResponse = Response.Get();
	FHttpConnectionResponseWriteContext WriteContext(&ServerSocket);
	WriteContext.ResetContext(MoveTemp(Response));
	Queue->Enqueue(TArray<uint8>{ 'i' });
	TestEqual(TEXT("The initial queue chunk writes before backpressure"), WriteContext.WriteStream(0.0f), EHttpConnectionContextState::Continue);
	const FString InitialOutput = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("1\r\ni\r\n"));
	TestTrue(TEXT("Response headers arrive before body writes are blocked"), InitialOutput.StartsWith(TEXT("HTTP/1.1 200\r\n")));
	TestTrue(TEXT("The initial queue chunk reaches the client"), InitialOutput.EndsWith(TEXT("1\r\ni\r\n")));
	ServerSocket.bWritesBlocked = true;
	constexpr int32 ChunkSize = 64 * 1024;
	TArray<uint8> Chunk;
	Chunk.Init('a', ChunkSize);
	Queue->Enqueue(MoveTemp(Chunk));
	TestEqual(TEXT("An open producer keeps the connection writing"), WriteContext.WriteStream(0.0f), EHttpConnectionContextState::Continue);
	TestFalse(TEXT("Controlled writes hold the body before the queue-bound check"), RetainedResponse->Body.IsEmpty());
	TArray<uint8> SecondChunk;
	SecondChunk.Init('b', ChunkSize);
	Queue->Enqueue(MoveTemp(SecondChunk));
	for (int32 Index = 0; Index < 100; ++Index)
	{
		TestEqual(TEXT("Backpressure keeps the response open"), WriteContext.WriteStream(0.25f), EHttpConnectionContextState::Continue);
	}
	TestFalse(TEXT("The writer leaves the next chunk queued while the body is blocked"), Queue->IsEmpty());
	TestTrue(TEXT("The body holds at most one framed chunk"), RetainedResponse->Body.Num() <= ChunkSize + 32);
	TestTrue(TEXT("An open producer does not suppress a stalled socket timeout"), WriteContext.GetElapsedIdleTime() > 5.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerStreamingQueuePositiveProgressTest, "System.Online.HttpServer.SSE.QueuePositiveProgress", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerStreamingQueuePositiveProgressTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;
	constexpr int32 ChunkSize = 16 * 1024 * 1024;
	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("The positive-progress socket pair opens"), Sockets.Create()))
	{
		return false;
	}
	int32 BufferSize = 0;
	Sockets.ServerSocket->SetSendBufferSize(4096, BufferSize);
	Sockets.ClientSocket->SetReceiveBufferSize(4096, BufferSize);
	TSharedPtr<TQueue<TArray<uint8>, EQueueMode::Spsc>> Queue = MakeShared<TQueue<TArray<uint8>, EQueueMode::Spsc>>();
	auto Complete = MakeShared<TAtomic<bool>>(false);
	auto Response = MakeUnique<FHttpServerResponse>();
	Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
	Response->StreamingBodyQueue = Queue;
	Response->StreamingBodyComplete = Complete;
	const FHttpServerResponse* RetainedResponse = Response.Get();
	FHttpConnectionResponseWriteContext WriteContext(Sockets.ServerSocket);
	WriteContext.ResetContext(MoveTemp(Response));
	for (int32 PrimeChunk = 0; PrimeChunk < 16 && RetainedResponse->Body.IsEmpty(); ++PrimeChunk)
	{
		TArray<uint8> Chunk;
		Chunk.Init('a', ChunkSize);
		Queue->Enqueue(MoveTemp(Chunk));
		TestEqual(TEXT("An open producer keeps the connection writing"), WriteContext.WriteStream(0.0f), EHttpConnectionContextState::Continue);
	}
	if (!TestFalse(TEXT("The socket reaches backpressure before progress measurements"), RetainedResponse->Body.IsEmpty()))
	{
		return false;
	}
	TArray<uint8> SecondChunk;
	SecondChunk.Init('b', ChunkSize);
	Queue->Enqueue(MoveTemp(SecondChunk));
	uint64 PeakBodyBytes = 0;
	uint64 PeakQueueBytes = 0;
	int32 ReceivedBytes = 0;
	int32 ProgressWrites = 0;
	int32 TwoFrameSamples = 0;
	int32 PositiveReads = 0;
	uint8 Buffer[65536];
	for (int32 Tick = 0; Tick < 100; ++Tick)
	{
		int32 SampleReadBytes = 0;
		while (SampleReadBytes < 1024 * 1024)
		{
			int32 ReadBytes = 0;
			Sockets.ClientSocket->Recv(Buffer, FMath::Min(static_cast<int32>(sizeof(Buffer)), 1024 * 1024 - SampleReadBytes), ReadBytes);
			if (ReadBytes <= 0)
			{
				break;
			}
			SampleReadBytes += ReadBytes;
		}
		ReceivedBytes += SampleReadBytes;
		PositiveReads += SampleReadBytes > 0;
		if (Queue->IsEmpty())
		{
			TArray<uint8> Chunk;
			Chunk.Init('b', ChunkSize);
			Queue->Enqueue(MoveTemp(Chunk));
		}
		const auto State = WriteContext.WriteStream(0.1f);
		if (!TestEqual(TEXT("A progressing reader keeps writing"), State, EHttpConnectionContextState::Continue))
		{
			return false;
		}
		ProgressWrites += WriteContext.GetElapsedIdleTime() == 0.0f;
		PeakBodyBytes = FMath::Max(PeakBodyBytes, static_cast<uint64>(RetainedResponse->Body.Num()));
		if (const TArray<uint8>* Queued = Queue->Peek())
		{
			TwoFrameSamples += RetainedResponse->Body.Num() >= ChunkSize && Queued->Num() == ChunkSize;
			PeakQueueBytes = FMath::Max(PeakQueueBytes, static_cast<uint64>(Queued->Num()));
		}
		TestTrue(TEXT("Positive writes reset the no-progress timer"), WriteContext.GetElapsedIdleTime() < 5.0f);
		FPlatformProcess::Sleep(0.01f);
	}
	TestTrue(TEXT("The reader receives bytes during the slow-reader interval"), ReceivedBytes > 0);
	TestTrue(TEXT("Socket writes progress more than once"), ProgressWrites > 1);
	TestTrue(TEXT("Socket reads progress more than once"), PositiveReads > 1);
	TestTrue(TEXT("Progress measurements retain a current body and queued chunk together"), TwoFrameSamples > 1);
	TestTrue(TEXT("The current body contains at most one framed chunk"), PeakBodyBytes <= ChunkSize + 32);
	TestEqual(TEXT("The queued body contains one complete chunk"), PeakQueueBytes, static_cast<uint64>(ChunkSize));
	const TWeakPtr<TQueue<TArray<uint8>, EQueueMode::Spsc>> WeakQueue = Queue;
	Sockets.Destroy();
	WriteContext.ResetContext(nullptr);
	Queue.Reset();
	TestFalse(TEXT("Response and producer release both transport chunks"), WeakQueue.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerStreamingQueueConnectionLifetimeTest, "System.Online.HttpServer.SSE.QueueConnectionLifetime", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerStreamingQueueConnectionLifetimeTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;

	AddExpectedError(TEXT("errors.com.epicgames.httpserver.socket_send_failure"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedMessage(TEXT("WriteBytes sent"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	enum class EQueueLifetimeScenario
	{
		ClientClosedWhileSending,
		ClientClosedWhileIdle,
		ClientHalfClosed,
		SocketStalled
	};
	const EQueueLifetimeScenario Scenarios[] = { EQueueLifetimeScenario::ClientClosedWhileSending, EQueueLifetimeScenario::ClientClosedWhileIdle, EQueueLifetimeScenario::ClientHalfClosed, EQueueLifetimeScenario::SocketStalled };
	for (const EQueueLifetimeScenario Scenario : Scenarios)
	{
		FLoopbackSocketPair Sockets;
		if (!TestTrue(TEXT("Socket pair created"), Sockets.Create()))
		{
			return false;
		}
		auto Router = MakeShared<FHttpRouter>();
		auto Connection = MakeShared<FHttpConnection>(Sockets.ServerSocket, Router, 0, 0);
		Sockets.ServerSocket = nullptr;
		auto Queue = MakeShared<TQueue<TArray<uint8>, EQueueMode::Spsc>>();
		auto Complete = MakeShared<TAtomic<bool>>(false);
		TWeakPtr<const FHttpConnectionLiveness> Liveness;
		bool bHandlerInvoked = false;
		FHttpRouteOptions Options;
		Options.bDetectClientDisconnect = true;
		FHttpRouteHandle Handle = Router->BindRoute(FHttpPath(TEXT("/stream")), EHttpServerRequestVerbs::VERB_GET, FHttpRequestHandler::CreateLambda([&](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
		{
			Liveness = Request.ConnectionLiveness.Get(TWeakPtr<const FHttpConnectionLiveness>());
			bHandlerInvoked = true;
			auto Response = MakeUnique<FHttpServerResponse>();
			Response->Code = EHttpServerResponseCodes::Ok;
			Response->StreamingBodyQueue = Queue;
			Response->StreamingBodyComplete = Complete;
			OnComplete(MoveTemp(Response));
			return true;
		}), Options);
		const FTCHARToUTF8 RequestBytes(TEXT("GET /stream HTTP/1.1\r\nHost: localhost\r\n\r\n"));
		int32 BytesSent = 0;
		TestTrue(TEXT("The request is sent"), Sockets.ClientSocket->Send(reinterpret_cast<const uint8*>(RequestBytes.Get()), RequestBytes.Length(), BytesSent));
		for (int32 Index = 0; Index < 1000 && !bHandlerInvoked; ++Index)
		{
			Connection->Tick(0.0f);
		}
		TestTrue(TEXT("The streaming handler starts"), bHandlerInvoked);
		TestEqual(TEXT("The connection waits in Writing"), Connection->GetState(), EHttpConnectionState::Writing);
		for (int32 Index = 0; Index < 10 && Connection->GetState() != EHttpConnectionState::Destroyed; ++Index)
		{
			Connection->Tick(1.0f);
		}
		TestEqual(TEXT("An idle healthy stream survives the write timeout"), Connection->GetState(), EHttpConnectionState::Writing);
		TestTrue(TEXT("The idle connection keeps its liveness token"), Liveness.IsValid());
		if (Scenario == EQueueLifetimeScenario::SocketStalled)
		{
			TArray<uint8> Chunk;
			Chunk.Init('x', 16 * 1024 * 1024);
			Queue->Enqueue(MoveTemp(Chunk));
		}
		else if (Scenario == EQueueLifetimeScenario::ClientHalfClosed)
		{
			TestTrue(TEXT("The client shuts down only its write side"), Sockets.ClientSocket->Shutdown(ESocketShutdownMode::Write));
			Connection->Tick(0.0f);
			TestEqual(TEXT("A half-closed client can still receive its response"), Connection->GetState(), EHttpConnectionState::Writing);
			Queue->Enqueue(TArray<uint8>{ 'h' });
			Complete->Store(true);
		}
		else
		{
			Sockets.SocketSubsystem->DestroySocket(Sockets.ClientSocket);
			Sockets.ClientSocket = nullptr;
		}
		for (int32 Index = 0; Index < 1000 && Connection->GetState() != EHttpConnectionState::Destroyed; ++Index)
		{
			if ((Scenario == EQueueLifetimeScenario::SocketStalled || Scenario == EQueueLifetimeScenario::ClientClosedWhileSending) && Queue->IsEmpty())
			{
				TArray<uint8> Chunk;
				Chunk.Init('x', 16 * 1024 * 1024);
				Queue->Enqueue(MoveTemp(Chunk));
			}
			Connection->Tick(0.25f);
			if (Scenario == EQueueLifetimeScenario::ClientHalfClosed && Connection->GetState() == EHttpConnectionState::AwaitingRead)
			{
				break;
			}
			FPlatformProcess::Sleep(0.001f);
		}
		switch (Scenario)
		{
		case EQueueLifetimeScenario::ClientClosedWhileIdle:
			TestEqual(TEXT("An idle opted-in stream stays open in Writing after its peer disconnects"), Connection->GetState(), EHttpConnectionState::Writing);
			TestTrue(TEXT("Idle stream liveness remains valid"), Liveness.IsValid());
			break;
		case EQueueLifetimeScenario::ClientClosedWhileSending:
			TestEqual(TEXT("A stream whose client closed is destroyed when its next write fails"), Connection->GetState(), EHttpConnectionState::Destroyed);
			TestFalse(TEXT("The failed write expires the stream liveness token"), Liveness.IsValid());
			break;
		case EQueueLifetimeScenario::ClientHalfClosed:
		{
			TestEqual(TEXT("A half-closed client receives its completed response"), Connection->GetState(), EHttpConnectionState::AwaitingRead);
			const FString Output = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("1\r\nh\r\n0\r\n\r\n"));
			const int32 HeaderEnd = Output.Find(TEXT("\r\n\r\n"), ESearchCase::CaseSensitive);
			TestTrue(TEXT("The half-closed client receives a valid status line"), Output.StartsWith(TEXT("HTTP/1.1 200\r\n"), ESearchCase::CaseSensitive));
			TestTrue(TEXT("The half-closed client receives response headers"), HeaderEnd != INDEX_NONE);
			TestTrue(TEXT("The final response reaches the half-closed client with one terminator"), HeaderEnd != INDEX_NONE && Output.Mid(HeaderEnd + 4).Equals(TEXT("1\r\nh\r\n0\r\n\r\n"), ESearchCase::CaseSensitive));
			TestTrue(TEXT("Response completion preserves liveness until the next idle read"), Liveness.IsValid());
			break;
		}
		case EQueueLifetimeScenario::SocketStalled:
			TestEqual(TEXT("A stalled stream is destroyed after its write timeout"), Connection->GetState(), EHttpConnectionState::Destroyed);
			TestFalse(TEXT("A write timeout expires the stream liveness token"), Liveness.IsValid());
			break;
		}
		if (Connection->GetState() != EHttpConnectionState::Destroyed)
		{
			Connection->RequestDestroy(false);
		}
		Router->UnbindRoute(Handle);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerConnectionSSEStateTransitionTest, "System.Online.HttpServer.SSE.ConnectionStateTransition", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerConnectionSSEStateTransitionTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;

	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("Socket pair created"), Sockets.Create()))
	{
		return false;
	}

	// Create router with a route that responds with SSE flags
	TSharedPtr<FHttpRouter> Router = MakeShared<FHttpRouter>();
	FHttpRouteHandle RouteHandle = Router->BindRoute(
		FHttpPath(TEXT("/test")),
		EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateLambda([](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
		{
			TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
			Response->Code = EHttpServerResponseCodes::Ok;
			Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
			Response->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
			const FString EventStr = TEXT("data: sse-event\n\n");
			FTCHARToUTF8 Utf8(*EventStr);
			Response->Body.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
			OnComplete(MoveTemp(Response));
			return true;
		})
	);
	TestTrue(TEXT("Route handle valid"), RouteHandle.IsValid());

	// Create connection using the server-side accepted socket
	TSharedPtr<FHttpConnection> Connection = MakeShared<FHttpConnection>(Sockets.ServerSocket, Router, 0, 0);
	// Prevent FLoopbackSocketPair destructor from double-destroying the socket
	Sockets.ServerSocket = nullptr;

	TestEqual(TEXT("Initial state is AwaitingRead"), Connection->GetState(), EHttpConnectionState::AwaitingRead);

	// Write a valid HTTP/1.1 GET request from the client side
	const FString HttpRequest = TEXT("GET /test HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n");
	FTCHARToUTF8 RequestUtf8(*HttpRequest);
	int32 BytesSent = 0;
	Sockets.ClientSocket->Send(reinterpret_cast<const uint8*>(RequestUtf8.Get()), RequestUtf8.Length(), BytesSent);

	// Tick the connection until it transitions through the full cycle
	// AwaitingRead -> Reading -> AwaitingProcessing -> Writing -> CompleteWrite
	bool bReachedExpectedState = false;
	for (int32 i = 0; i < 5000; ++i)
	{
		Connection->Tick(0.016f);
		EHttpConnectionState CurrentState = Connection->GetState();

		if (CurrentState == EHttpConnectionState::AwaitingProcessing)
		{
			// Check if this is post-write (not pre-write)
			// Pre-write AwaitingProcessing happens before we enter Writing.
			// Post-write AwaitingProcessing is the SSE re-invocation state.
			// We detect this by checking if the client received response data.
			const FString Output = ReadAllFromSocket(Sockets.ClientSocket, 0.05f);
			if (Output.Contains(TEXT("data: sse-event")))
			{
				bReachedExpectedState = true;
				break;
			}
		}

		if (CurrentState == EHttpConnectionState::AwaitingRead)
		{
			// If we went back to AwaitingRead after writing, the SSE flag didn't work
			// But only check after we've had time to process
			if (i > 100)
			{
				const FString Output = ReadAllFromSocket(Sockets.ClientSocket, 0.05f);
				if (Output.Contains(TEXT("data: sse-event")))
				{
					AddError(TEXT("Connection returned to AwaitingRead instead of AwaitingProcessing after SSE write"));
					break;
				}
			}
		}

		if (CurrentState == EHttpConnectionState::Destroyed)
		{
			AddError(TEXT("Connection was destroyed unexpectedly"));
			break;
		}
	}

	TestTrue(TEXT("Connection reached AwaitingProcessing after SSE write (re-invocation path)"), bReachedExpectedState);

	// Cleanup: destroy the connection
	Connection->RequestDestroy(false);

	Router->UnbindRoute(RouteHandle);

	return true;
}

// ---------------------------------------------------------------------------
// SSE / Streaming Tests — callback re-invocation flag patterns
//
// Server-sent events can be driven without a StreamingBodyQueue by stashing
// the FHttpResultCallback and re-invoking it for each frame. Three flag
// combinations cover the full lifecycle; these tests lock in the wire-level
// behavior each one must produce:
//   1. Open stream:  MWS|HAW with custom SSE headers, empty body
//   2. Mid-stream:   MWS|HAW|SkipHeaderWrite with SSE-formatted body
//   3. Final frame:  MWS|SkipHeaderWrite (no HAW) with SSE-formatted body
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerSSEOpenStreamHeadersOnlyTest, "System.Online.HttpServer.SSE.OpenStreamHeadersOnly", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerSSEOpenStreamHeadersOnlyTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;

	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("Socket pair created"), Sockets.Create()))
	{
		return false;
	}

	FHttpConnectionResponseWriteContext WriteContext(Sockets.ServerSocket);

	// Use case: open an SSE stream — MWS|HAW, text/event-stream content type,
	// Connection: keep-alive, Cache-Control: no-cache, empty body.
	// Must emit all headers verbatim and omit Content-Length.
	TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(FString(TEXT("")), TEXT("text/event-stream"));
	Response->Code = EHttpServerResponseCodes::Ok;
	Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
	Response->Headers.Add(TEXT("Connection"), { TEXT("keep-alive") });
	Response->Headers.Add(TEXT("Cache-Control"), { TEXT("no-cache") });
	Response->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;

	WriteContext.ResetContext(MoveTemp(Response));
	EHttpConnectionContextState State = DriveWriteStream(WriteContext);
	TestEqual(TEXT("WriteStream returns Done for empty-body open stream"), State, EHttpConnectionContextState::Done);

	// HAW must be observable post-write so the connection knows to re-invoke OnComplete
	TestTrue(TEXT("HasAdditionalWrites() returns true with MWS|HAW"), WriteContext.HasAdditionalWrites());
	TestTrue(TEXT("IsMultipleWriteStream() returns true"), WriteContext.IsMultipleWriteStream());

	const FString Output = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("\r\n\r\n"));
	TestTrue(TEXT("Starts with HTTP/1.1 200"), Output.StartsWith(TEXT("HTTP/1.1 200")));
	TestTrue(TEXT("Content-Type: text/event-stream on wire"), Output.Contains(TEXT("content-type: text/event-stream")));
	TestTrue(TEXT("Connection: keep-alive on wire"), Output.Contains(TEXT("connection: keep-alive")));
	TestTrue(TEXT("Cache-Control: no-cache on wire"), Output.Contains(TEXT("cache-control: no-cache")));
	TestFalse(TEXT("No content-length for streaming response"), Output.Contains(TEXT("content-length")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerSSEMidStreamEventTest, "System.Online.HttpServer.SSE.MidStreamEvent", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerSSEMidStreamEventTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;

	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("Socket pair created"), Sockets.Create()))
	{
		return false;
	}

	FHttpConnectionResponseWriteContext WriteContext(Sockets.ServerSocket);

	// Use case: mid-stream event on an already-open SSE stream —
	// MWS|HAW|SkipHeaderWrite, SSE body, no HTTP status line or headers on the wire.
	TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
	Response->Code = EHttpServerResponseCodes::Ok;
	Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
	Response->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites | EHttpServerResponseFlags::SkipHeaderWrite;
	const FString EventStr = TEXT("data: mid-chunk\n\n");
	FTCHARToUTF8 EventUtf8(*EventStr);
	Response->Body.Append(reinterpret_cast<const uint8*>(EventUtf8.Get()), EventUtf8.Length());

	// A SkipHeaderWrite continuation inherits its framing from the response that opened the
	// stream. Seed that framing with an opener ResetContext (MWS|HAW, empty body) exactly as the
	// open->mid->final lifecycle does in production; the opener's unsent headers are cleared by
	// the continuation's ResetContext below, so only the continuation body reaches the wire.
	{
		TUniquePtr<FHttpServerResponse> Opener = MakeUnique<FHttpServerResponse>();
		Opener->Code = EHttpServerResponseCodes::Ok;
		Opener->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		Opener->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
		WriteContext.ResetContext(MoveTemp(Opener));
	}

	WriteContext.ResetContext(MoveTemp(Response));
	EHttpConnectionContextState State = DriveWriteStream(WriteContext);
	TestEqual(TEXT("WriteStream returns Done for mid-stream event"), State, EHttpConnectionContextState::Done);
	TestTrue(TEXT("HasAdditionalWrites() returns true"), WriteContext.HasAdditionalWrites());

	const FString Output = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("data: mid-chunk"));
	TestFalse(TEXT("No HTTP status line for SkipHeaderWrite"), Output.StartsWith(TEXT("HTTP/")));
	TestFalse(TEXT("No content-type header for SkipHeaderWrite"), Output.Contains(TEXT("content-type")));
	TestFalse(TEXT("No content-length for SkipHeaderWrite"), Output.Contains(TEXT("content-length")));
	TestTrue(TEXT("Body emitted verbatim"), Output.Contains(TEXT("data: mid-chunk")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerSSEFinalFrameTest, "System.Online.HttpServer.SSE.FinalFrame", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerSSEFinalFrameTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;

	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("Socket pair created"), Sockets.Create()))
	{
		return false;
	}

	FHttpConnectionResponseWriteContext WriteContext(Sockets.ServerSocket);

	// Use case: final frame on an SSE stream — MWS|SkipHeaderWrite with no HAW.
	// Body only, then the connection state machine transitions out of the stream.
	TUniquePtr<FHttpServerResponse> Response = MakeUnique<FHttpServerResponse>();
	Response->Code = EHttpServerResponseCodes::Ok;
	Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
	Response->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::SkipHeaderWrite;
	const FString EventStr = TEXT("data: final-chunk\n\n");
	FTCHARToUTF8 EventUtf8(*EventStr);
	Response->Body.Append(reinterpret_cast<const uint8*>(EventUtf8.Get()), EventUtf8.Length());

	// A SkipHeaderWrite continuation inherits its framing from the response that opened the
	// stream. Seed that framing with an opener ResetContext (MWS|HAW, empty body) exactly as the
	// open->mid->final lifecycle does in production; the opener's unsent headers are cleared by
	// the continuation's ResetContext below, so only the continuation body reaches the wire.
	{
		TUniquePtr<FHttpServerResponse> Opener = MakeUnique<FHttpServerResponse>();
		Opener->Code = EHttpServerResponseCodes::Ok;
		Opener->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		Opener->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
		WriteContext.ResetContext(MoveTemp(Opener));
	}

	WriteContext.ResetContext(MoveTemp(Response));
	EHttpConnectionContextState State = DriveWriteStream(WriteContext);
	TestEqual(TEXT("WriteStream returns Done for final frame"), State, EHttpConnectionContextState::Done);

	// No HAW — signals the connection state machine this is the last write
	TestFalse(TEXT("HasAdditionalWrites() returns false without HAW flag"), WriteContext.HasAdditionalWrites());
	TestTrue(TEXT("IsMultipleWriteStream() still true"), WriteContext.IsMultipleWriteStream());

	const FString Output = ReadAllFromSocket(Sockets.ClientSocket, 0.5f, TEXT("\r\n0\r\n\r\n"));
	TestFalse(TEXT("No HTTP status line for SkipHeaderWrite"), Output.StartsWith(TEXT("HTTP/")));
	TestTrue(TEXT("Body emitted verbatim"), Output.Contains(TEXT("data: final-chunk")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerSSECallbackReinvocationTest, "System.Online.HttpServer.SSE.CallbackReinvocation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerSSECallbackReinvocationTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;

	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("Socket pair created"), Sockets.Create()))
	{
		return false;
	}

	// The route handler is invoked once (on the first request). It stashes OnComplete
	// for the test to re-invoke with subsequent SSE frames, exercising the full
	// open → mid-stream → final-frame lifecycle on a single connection.
	TSharedPtr<FHttpResultCallback> StashedCallback = MakeShared<FHttpResultCallback>();

	TSharedPtr<FHttpRouter> Router = MakeShared<FHttpRouter>();
	FHttpRouteHandle RouteHandle = Router->BindRoute(
		FHttpPath(TEXT("/sse")),
		EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateLambda([StashedCallback](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
		{
			*StashedCallback = OnComplete;

			// Stage 1: open stream with MWS|HAW, SSE content type, custom headers, empty body.
			TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(FString(TEXT("")), TEXT("text/event-stream"));
			Response->Code = EHttpServerResponseCodes::Ok;
			Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
			Response->Headers.Add(TEXT("Connection"), { TEXT("keep-alive") });
			Response->Headers.Add(TEXT("Cache-Control"), { TEXT("no-cache") });
			Response->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
			OnComplete(MoveTemp(Response));
			return true;
		})
	);
	TestTrue(TEXT("Route handle valid"), RouteHandle.IsValid());

	TSharedPtr<FHttpConnection> Connection = MakeShared<FHttpConnection>(Sockets.ServerSocket, Router, 0, 0);
	// Prevent the socket-pair destructor from double-destroying the server socket now owned by the connection.
	Sockets.ServerSocket = nullptr;

	const FString HttpRequest = TEXT("GET /sse HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n");
	FTCHARToUTF8 RequestUtf8(*HttpRequest);
	int32 BytesSent = 0;
	Sockets.ClientSocket->Send(reinterpret_cast<const uint8*>(RequestUtf8.Get()), RequestUtf8.Length(), BytesSent);

	auto TickUntil = [&](EHttpConnectionState DesiredState, const TCHAR* StageName, int32 MaxIterations = 5000) -> bool
	{
		for (int32 i = 0; i < MaxIterations; ++i)
		{
			Connection->Tick(0.016f);
			const EHttpConnectionState Current = Connection->GetState();
			if (Current == DesiredState)
			{
				return true;
			}
			if (Current == EHttpConnectionState::Destroyed)
			{
				AddError(FString::Printf(TEXT("%s: connection destroyed while waiting for expected state"), StageName));
				return false;
			}
		}
		AddError(FString::Printf(TEXT("%s: never reached expected state"), StageName));
		return false;
	};

	// Stage 1: open stream
	if (!TickUntil(EHttpConnectionState::AwaitingProcessing, TEXT("Open")))
	{
		Connection->RequestDestroy(false);
		Router->UnbindRoute(RouteHandle);
		return false;
	}

	const FString OpenOutput = ReadAllFromSocket(Sockets.ClientSocket, 0.1f, TEXT("\r\n\r\n"));
	TestTrue(TEXT("Open: has HTTP status"), OpenOutput.StartsWith(TEXT("HTTP/1.1 200")));
	TestTrue(TEXT("Open: has text/event-stream content-type"), OpenOutput.Contains(TEXT("content-type: text/event-stream")));
	TestTrue(TEXT("Open: has keep-alive"), OpenOutput.Contains(TEXT("connection: keep-alive")));
	TestTrue(TEXT("Open: has cache-control no-cache"), OpenOutput.Contains(TEXT("cache-control: no-cache")));
	TestFalse(TEXT("Open: no content-length"), OpenOutput.Contains(TEXT("content-length")));
	TestTrue(TEXT("Stashed callback is bound"), static_cast<bool>(*StashedCallback));

	// Stage 2: mid-stream event (re-invoke stashed callback)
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

	if (!TickUntil(EHttpConnectionState::AwaitingProcessing, TEXT("Mid")))
	{
		Connection->RequestDestroy(false);
		Router->UnbindRoute(RouteHandle);
		return false;
	}

	const FString MidOutput = ReadAllFromSocket(Sockets.ClientSocket, 0.1f, TEXT("data: mid-chunk"));
	TestFalse(TEXT("Mid: no HTTP status line"), MidOutput.StartsWith(TEXT("HTTP/")));
	TestTrue(TEXT("Mid: body present on wire"), MidOutput.Contains(TEXT("data: mid-chunk")));

	// Stage 3: final frame — no HAW, connection should return to AwaitingRead (keep-alive) after write.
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

	const bool bReachedAwaitingRead = TickUntil(EHttpConnectionState::AwaitingRead, TEXT("Final"));
	TestTrue(TEXT("Final: connection returned to AwaitingRead after non-HAW write"), bReachedAwaitingRead);

	const FString FinalOutput = ReadAllFromSocket(Sockets.ClientSocket, 0.1f, TEXT("\r\n0\r\n\r\n"));
	TestFalse(TEXT("Final: no HTTP status line"), FinalOutput.StartsWith(TEXT("HTTP/")));
	TestTrue(TEXT("Final: body present on wire"), FinalOutput.Contains(TEXT("data: final-chunk")));

	Connection->RequestDestroy(false);
	Router->UnbindRoute(RouteHandle);

	return true;
}

// Regression: a synchronous handler that invokes `OnComplete` twice on the same stack
// crashed with `check(AwaitingProcessing == State)` at HttpConnection.cpp:184 when the
// connection had transitioned out of `AwaitingProcessing` between the two invocations.
//
// This is exactly the pattern an MCP `tools/call` produces when the tool's `RunAsync`
// falls back to the default `Run`-then-`OnComplete` path: the SSE handshake response
// and the tool result are emitted on the same call stack. Production hit `Destroyed`
// when the first write failed (`HandleWriteError` -> `Destroy`); this test reproduces
// the same end state deterministically by tearing the connection down inside the
// handler between the two `OnComplete` calls.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerSSECallbackSyncReentryAfterDestroyTest, "System.Online.HttpServer.SSE.CallbackSyncReentryAfterDestroy", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerSSECallbackSyncReentryAfterDestroyTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;

	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("Socket pair created"), Sockets.Create()))
	{
		return false;
	}

	TSharedPtr<FHttpRouter> Router = MakeShared<FHttpRouter>();
	TSharedPtr<FHttpConnection> Connection = MakeShared<FHttpConnection>(Sockets.ServerSocket, Router, 0, 0);
	// Prevent the socket-pair destructor from double-destroying the server socket now owned by the connection.
	Sockets.ServerSocket = nullptr;

	TWeakPtr<FHttpConnection> WeakConn = Connection;
	bool bFirstOnCompleteInvoked = false;
	bool bSecondOnCompleteReturned = false;

	FHttpRouteHandle RouteHandle = Router->BindRoute(
		FHttpPath(TEXT("/sse")),
		EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateLambda([WeakConn, &bFirstOnCompleteInvoked, &bSecondOnCompleteReturned](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) -> bool
		{
			// Stage 1: open the SSE stream (MWS|HAW, empty body, custom headers).
			TUniquePtr<FHttpServerResponse> Open = FHttpServerResponse::Create(FString(TEXT("")), TEXT("text/event-stream"));
			Open->Code = EHttpServerResponseCodes::Ok;
			Open->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
			Open->Headers.Add(TEXT("Connection"), { TEXT("keep-alive") });
			Open->Headers.Add(TEXT("Cache-Control"), { TEXT("no-cache") });
			Open->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
			OnComplete(MoveTemp(Open));
			bFirstOnCompleteInvoked = true;

			// Force the connection into `Destroyed` between the two invocations. This is the
			// state the production `HandleWriteError` -> `Destroy` path leaves the connection in
			// when the first write fails on the wire.
			if (TSharedPtr<FHttpConnection> Pinned = WeakConn.Pin())
			{
				Pinned->RequestDestroy(false);
			}

			// Stage 2: emit the second frame on the same stack. Pre-fix this asserted in the
			// connection's `OnProcessingComplete` lambda; post-fix it must return cleanly.
			TUniquePtr<FHttpServerResponse> Second = MakeUnique<FHttpServerResponse>();
			Second->Code = EHttpServerResponseCodes::Ok;
			Second->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
			Second->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites | EHttpServerResponseFlags::SkipHeaderWrite;
			const FString Chunk = TEXT("data: tool-result\n\n");
			FTCHARToUTF8 Utf8(*Chunk);
			Second->Body.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
			OnComplete(MoveTemp(Second));
			bSecondOnCompleteReturned = true;

			return true;
		})
	);
	TestTrue(TEXT("Route handle valid"), RouteHandle.IsValid());

	const FString HttpRequest = TEXT("GET /sse HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n");
	FTCHARToUTF8 RequestUtf8(*HttpRequest);
	int32 BytesSent = 0;
	Sockets.ClientSocket->Send(reinterpret_cast<const uint8*>(RequestUtf8.Get()), RequestUtf8.Length(), BytesSent);

	// Tick until the connection enters `Destroyed`. The handler runs inside the tick that
	// promotes the connection to `AwaitingProcessing`, so the destroyed state is observed
	// on the same tick the handler returns. Stop ticking immediately to avoid the
	// `ensure(false)` guard for `Destroyed` in `FHttpConnection::Tick`.
	bool bReachedDestroyed = false;
	for (int32 i = 0; i < 5000; ++i)
	{
		Connection->Tick(0.016f);
		if (Connection->GetState() == EHttpConnectionState::Destroyed)
		{
			bReachedDestroyed = true;
			break;
		}
	}

	TestTrue(TEXT("Handler invoked first OnComplete"), bFirstOnCompleteInvoked);
	TestTrue(TEXT("Second OnComplete returned without crashing"), bSecondOnCompleteReturned);
	TestTrue(TEXT("Connection ended in Destroyed state"), bReachedDestroyed);

	Router->UnbindRoute(RouteHandle);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerConnectionLivenessTest, "System.Online.HttpServer.ConnectionLiveness", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerConnectionLivenessTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;

	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("Socket pair created"), Sockets.Create()))
	{
		return false;
	}

	TSharedPtr<FHttpRouter> Router = MakeShared<FHttpRouter>();
	TSharedPtr<FHttpConnection> Connection = MakeShared<FHttpConnection>(Sockets.ServerSocket, Router, 0, 0);
	// Prevent the socket-pair destructor from double-destroying the server socket now owned by the connection.
	Sockets.ServerSocket = nullptr;

	// The handler copies the token exactly as a real consumer must: at dispatch, never read back off the request.
	TWeakPtr<const FHttpConnectionLiveness> CapturedLiveness;
	bool bHandlerInvoked = false;
	bool bLivenessSetDuringDispatch = false;
	bool bLivenessValidDuringDispatch = false;

	FHttpRouteHandle RouteHandle = Router->BindRoute(FHttpPath(TEXT("/liveness")), EHttpServerRequestVerbs::VERB_GET, FHttpRequestHandler::CreateLambda([&CapturedLiveness, &bHandlerInvoked, &bLivenessSetDuringDispatch, &bLivenessValidDuringDispatch](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) -> bool
	{
		bLivenessSetDuringDispatch = Request.ConnectionLiveness.IsSet();
		if (bLivenessSetDuringDispatch)
		{
			CapturedLiveness = Request.ConnectionLiveness.GetValue();
		}
		bLivenessValidDuringDispatch = CapturedLiveness.IsValid();
		bHandlerInvoked = true;

		// Park the request the way a long-running tool call does, so the token outlives the handler's return.
		TUniquePtr<FHttpServerResponse> Open = FHttpServerResponse::Create(FString(TEXT("")), TEXT("text/event-stream"));
		Open->Code = EHttpServerResponseCodes::Ok;
		Open->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1;
		Open->Flags = EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites;
		OnComplete(MoveTemp(Open));

		return true;
	}));
	TestTrue(TEXT("Route handle valid"), RouteHandle.IsValid());

	const FString HttpRequest = TEXT("GET /liveness HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n");
	FTCHARToUTF8 RequestUtf8(*HttpRequest);
	int32 BytesSent = 0;
	Sockets.ClientSocket->Send(reinterpret_cast<const uint8*>(RequestUtf8.Get()), RequestUtf8.Length(), BytesSent);

	for (int32 Index = 0; Index < 5000 && !bHandlerInvoked; ++Index)
	{
		Connection->Tick(0.016f);
	}

	TestTrue(TEXT("Handler was invoked"), bHandlerInvoked);
	TestTrue(TEXT("A connection-backed request carries a set token, not merely a valid one"), bLivenessSetDuringDispatch);
	TestTrue(TEXT("Token is valid while the request is dispatched"), bLivenessValidDuringDispatch);
	TestTrue(TEXT("Token stays valid while the request is parked"), CapturedLiveness.IsValid());
	TestEqual(TEXT("Connection is parked awaiting further writes"), Connection->GetState(), EHttpConnectionState::AwaitingProcessing);

	// Holding the connection object proves that token expiry follows teardown before object reclamation.
	Connection->RequestDestroy(false);

	TestEqual(TEXT("Connection is destroyed"), Connection->GetState(), EHttpConnectionState::Destroyed);
	TestFalse(TEXT("Token expires on Destroy, before the connection object is reclaimed"), CapturedLiveness.IsValid());
	// `RequestDestroy` above already released the socket, which `~FHttpConnection` asserts at scope exit.

	Router->UnbindRoute(RouteHandle);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerClientDisconnectWhileAwaitingProcessingTest, "System.Online.HttpServer.ClientDisconnectWhileAwaitingProcessing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerClientDisconnectWhileAwaitingProcessingTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;

	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("Socket pair created"), Sockets.Create()))
	{
		return false;
	}

	TSharedPtr<FHttpRouter> Router = MakeShared<FHttpRouter>();
	TSharedPtr<FHttpConnection> Connection = MakeShared<FHttpConnection>(Sockets.ServerSocket, Router, 0, 0);
	// Prevent the socket-pair destructor from double-destroying the server socket now owned by the connection.
	Sockets.ServerSocket = nullptr;

	// Park the request without answering, standing in for a tool that is still running.
	TWeakPtr<const FHttpConnectionLiveness> CapturedLiveness;
	bool bHandlerInvoked = false;

	FHttpRouteOptions RouteOptions;
	RouteOptions.bDetectClientDisconnect = true;

	FHttpRouteHandle RouteHandle = Router->BindRoute(FHttpPath(TEXT("/park")), EHttpServerRequestVerbs::VERB_GET, FHttpRequestHandler::CreateLambda([&CapturedLiveness, &bHandlerInvoked](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) -> bool
	{
		CapturedLiveness = Request.ConnectionLiveness.Get(TWeakPtr<const FHttpConnectionLiveness>());
		bHandlerInvoked = true;
		return true;
	}), RouteOptions);
	TestTrue(TEXT("Route handle valid"), RouteHandle.IsValid());
	// Plain guard rather than the `TestTrue` above, which the MSVC analyzer cannot introspect for C6011.
	if (RouteHandle.IsValid())
	{
		TestTrue(TEXT("The binding recorded the opt-in, which is what the tick reads"), RouteHandle->Options.bDetectClientDisconnect);
	}

	const FString HttpRequest = TEXT("GET /park HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n");
	FTCHARToUTF8 RequestUtf8(*HttpRequest);
	int32 BytesSent = 0;
	Sockets.ClientSocket->Send(reinterpret_cast<const uint8*>(RequestUtf8.Get()), RequestUtf8.Length(), BytesSent);

	for (int32 Index = 0; Index < 5000 && !bHandlerInvoked; ++Index)
	{
		Connection->Tick(0.016f);
	}

	TestTrue(TEXT("Handler was invoked"), bHandlerInvoked);
	TestEqual(TEXT("Connection parks awaiting the handler's response"), Connection->GetState(), EHttpConnectionState::AwaitingProcessing);

	// No response is written, so these ticks test whether the peer probe preserves an idle connection.
	for (int32 Index = 0; Index < 10; ++Index)
	{
		Connection->Tick(0.016f);
	}
	TestEqual(TEXT("A live parked connection survives being ticked"), Connection->GetState(), EHttpConnectionState::AwaitingProcessing);
	TestTrue(TEXT("Token still valid while the client is connected"), CapturedLiveness.IsValid());

	// The disconnect under test. Cleared so the fixture destructor does not double-destroy it.
	Sockets.SocketSubsystem->DestroySocket(Sockets.ClientSocket);
	Sockets.ClientSocket = nullptr;

	bool bReachedDestroyed = false;
	for (int32 Index = 0; Index < 5000; ++Index)
	{
		Connection->Tick(0.016f);
		if (Connection->GetState() == EHttpConnectionState::Destroyed)
		{
			bReachedDestroyed = true;
			break;
		}
	}

	TestTrue(TEXT("Client close tears down the parked connection without any write"), bReachedDestroyed);
	TestFalse(TEXT("Token expires, so a handler holding it observes the disconnect"), CapturedLiveness.IsValid());

	// Release any remaining socket so failed detection produces a test failure instead of a destructor assertion.
	if (Connection->GetState() != EHttpConnectionState::Destroyed)
	{
		Connection->RequestDestroy(false);
	}

	Router->UnbindRoute(RouteHandle);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerClientDisconnectNotDetectedWithoutOptInTest, "System.Online.HttpServer.ClientDisconnectNotDetectedWithoutOptIn", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerClientDisconnectNotDetectedWithoutOptInTest::RunTest(const FString& Parameters)
{
	using namespace HttpServerTestHelpers;

	FLoopbackSocketPair Sockets;
	if (!TestTrue(TEXT("Socket pair created"), Sockets.Create()))
	{
		return false;
	}

	TSharedPtr<FHttpRouter> Router = MakeShared<FHttpRouter>();
	TSharedPtr<FHttpConnection> Connection = MakeShared<FHttpConnection>(Sockets.ServerSocket, Router, 0, 0);
	// Prevent the socket-pair destructor from double-destroying the server socket now owned by the connection.
	Sockets.ServerSocket = nullptr;

	bool bHandlerInvoked = false;

	// The default binding, standing in for every route in the engine that never opted in.
	FHttpRouteHandle RouteHandle = Router->BindRoute(FHttpPath(TEXT("/park")), EHttpServerRequestVerbs::VERB_GET, FHttpRequestHandler::CreateLambda([&bHandlerInvoked](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) -> bool
	{
		bHandlerInvoked = true;
		return true;
	}));
	TestTrue(TEXT("Route handle valid"), RouteHandle.IsValid());
	// Plain guard rather than the `TestTrue` above, which the MSVC analyzer cannot introspect for C6011.
	if (RouteHandle.IsValid())
	{
		TestFalse(TEXT("Detection is off by default"), RouteHandle->Options.bDetectClientDisconnect);
	}

	const FString HttpRequest = TEXT("GET /park HTTP/1.1\r\nHost: localhost\r\nConnection: keep-alive\r\n\r\n");
	FTCHARToUTF8 RequestUtf8(*HttpRequest);
	int32 BytesSent = 0;
	Sockets.ClientSocket->Send(reinterpret_cast<const uint8*>(RequestUtf8.Get()), RequestUtf8.Length(), BytesSent);

	for (int32 Index = 0; Index < 5000 && !bHandlerInvoked; ++Index)
	{
		Connection->Tick(0.016f);
	}
	TestTrue(TEXT("Handler was invoked"), bHandlerInvoked);

	Sockets.SocketSubsystem->DestroySocket(Sockets.ClientSocket);
	Sockets.ClientSocket = nullptr;

	// Default routes must keep waiting for their handlers when the client closes without a response write.
	for (int32 Index = 0; Index < 200; ++Index)
	{
		Connection->Tick(0.016f);
	}

	TestEqual(TEXT("Without opt-in the parked connection is left alone"), Connection->GetState(), EHttpConnectionState::AwaitingProcessing);

	// The connection deliberately survives the ticks, so release its socket before the destructor checks ownership.
	Connection->RequestDestroy(false);

	Router->UnbindRoute(RouteHandle);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerResponseForcesConnectionCloseTest, "System.Online.HttpServer.SSE.ResponseForcesConnectionClose", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerResponseForcesConnectionCloseTest::RunTest(const FString& Parameters)
{
	using namespace HttpVersion;

	// Truth table for the framing decision the `BeginWrite` <-> `ResetContext` coupling derives from.
	// Each row pins one cell of `(HttpVersion, MultipleWriteStream, StreamingBodyQueue)` against the
	// expected `ResponseForcesConnectionClose` answer. Together they prove:
	//   - HTTP/1.1 streaming stays keep-alive-eligible (the chunked terminator handles EOM).
	//   - HTTP/1.0 streaming forces the connection close (no `Transfer-Encoding: chunked` per
	//     RFC 9112 section 6.1; close-delimited per RFC 9112 section 6.3 rule 8 needs the socket to actually close).
	//   - HTTP_VERSION_UNKNOWN streaming follows the conservative HTTP/1.0 path.
	//   - Non-streaming responses (single-shot `Content-Length`) never force the close, regardless of
	//     version.
	struct FRow
	{
		const TCHAR* Label;
		EHttpServerHttpVersion HttpVersion;
		EHttpServerResponseFlags Flags;
		bool bHasStreamingQueue;
		bool bExpectedForcesClose;
	};

	const FRow Rows[] = {
		{ TEXT("HTTP/1.1 single-shot"),            EHttpServerHttpVersion::HTTP_VERSION_1_1,     EHttpServerResponseFlags::None,                                                                       false, false },
		{ TEXT("HTTP/1.1 MultipleWriteStream"),    EHttpServerHttpVersion::HTTP_VERSION_1_1,     EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites,        false, false },
		{ TEXT("HTTP/1.1 StreamingBodyQueue"),     EHttpServerHttpVersion::HTTP_VERSION_1_1,     EHttpServerResponseFlags::None,                                                                       true,  false },
		{ TEXT("HTTP/1.0 single-shot"),            EHttpServerHttpVersion::HTTP_VERSION_1_0,     EHttpServerResponseFlags::None,                                                                       false, false },
		{ TEXT("HTTP/1.0 MultipleWriteStream"),    EHttpServerHttpVersion::HTTP_VERSION_1_0,     EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites,        false, true  },
		{ TEXT("HTTP/1.0 StreamingBodyQueue"),     EHttpServerHttpVersion::HTTP_VERSION_1_0,     EHttpServerResponseFlags::None,                                                                       true,  true  },
		{ TEXT("HTTP/1.0 MWS + SkipHeaderWrite"),  EHttpServerHttpVersion::HTTP_VERSION_1_0,     EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::SkipHeaderWrite,             false, true  },
		{ TEXT("UNKNOWN single-shot"),             EHttpServerHttpVersion::HTTP_VERSION_UNKNOWN, EHttpServerResponseFlags::None,                                                                       false, false },
		{ TEXT("UNKNOWN MultipleWriteStream"),     EHttpServerHttpVersion::HTTP_VERSION_UNKNOWN, EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites,        false, true  },
	};

	for (const FRow& Row : Rows)
	{
		FHttpServerResponse Response;
		Response.HttpVersion = Row.HttpVersion;
		Response.Code = EHttpServerResponseCodes::Ok;
		Response.Flags = Row.Flags;
		if (Row.bHasStreamingQueue)
		{
			Response.StreamingBodyQueue = MakeShared<TQueue<TArray<uint8>, EQueueMode::Spsc>>();
			Response.StreamingBodyComplete = MakeShared<TAtomic<bool>>(false);
		}

		const bool bActual = FHttpConnectionResponseWriteContext::ResponseForcesConnectionClose(Response, false);
		TestEqual(Row.Label, bActual, Row.bExpectedForcesClose);
	}

	return true;
}
