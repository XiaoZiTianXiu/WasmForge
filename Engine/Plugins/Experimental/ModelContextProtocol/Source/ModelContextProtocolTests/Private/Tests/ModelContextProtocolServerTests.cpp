// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IModelContextProtocolModule.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolServerAccessor.h"
#include "ModelContextProtocolSettings.h"
#include "ModelContextProtocolToolResults.h"
#include "Mocks/MockModelContextProtocolResourceProvider.h"
#include "Mocks/MockModelContextProtocolTool.h"

#include "Async/Async.h"
#include "Containers/Array.h"
#include "Containers/StringConv.h"
#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HttpPath.h"
#include "HttpRequestHandler.h"
#include "HttpResultCallback.h"
#include "HttpServerModule.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "IHttpRouter.h"
#include "IPAddress.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Math/NumericLimits.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/EngineVersion.h"
#include "Misc/Parse.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedSlowTask.h"
#include "Misc/StringOutputDevice.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SocketSubsystem.h"
#include "Sockets.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

#if WITH_DEV_AUTOMATION_TESTS

// ---------------------------------------------------------------------------
// FModelContextProtocolServerScheduleToolsListChangedBroadcastTests
//
// Verifies that `ScheduleToolsListChangedBroadcast` defers its SSE write to the
// next `Tick`, so that callers on the stack of an in-flight tool handler cannot
// reenter the HTTP connection state machine mid-write.
// ---------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FModelContextProtocolServerScheduleToolsListChangedBroadcastTests, "AIAssistant.ModelContextProtocol.Server.ScheduleToolsListChangedBroadcast", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolServerScheduleToolsListChangedBroadcastTests)

void FModelContextProtocolServerScheduleToolsListChangedBroadcastTests::Define()
{
	using namespace UE::ModelContextProtocol;

	It("must not invoke EventStreamWrite synchronously; the write must happen on the next Tick", [this]()
	{
		// Declared before the Server so it outlives the destructor's Stop(), which cancels the injected request and writes a terminating frame through the stored callback.
		int32 SyncWrites = 0;
		int32 TickedWrites = 0;
		bool bTickPhase = false;

		FHttpResultCallback Spy = [&](TUniquePtr<FHttpServerResponse>&& Response)
		{
			if (bTickPhase) { ++TickedWrites; } else { ++SyncWrites; }
		};

		FModelContextProtocolServer Server;

		FServerAccessor::AddInitializedSessionWithEventStream(Server, Spy);

		Server.ScheduleToolsListChangedBroadcast();
		TestEqual("No synchronous write from ScheduleToolsListChangedBroadcast", SyncWrites, 0);
		TestEqual("No ticked write yet", TickedWrites, 0);

		bTickPhase = true;
		FServerAccessor::Tick(Server, 0.016f);
		TestEqual("Synchronous count unchanged after Tick", SyncWrites, 0);
		TestEqual("Ticked write delivered exactly once", TickedWrites, 1);

		// Subsequent ticks must not redeliver the broadcast.
		FServerAccessor::Tick(Server, 0.016f);
		TestEqual("No additional ticked writes from idle ticks", TickedWrites, 1);
	});

	It("must drain the schedule flag on Tick even when there are no sessions", [this]()
	{
		FModelContextProtocolServer Server;

		Server.ScheduleToolsListChangedBroadcast();
		TestTrue("Flag is set after scheduling", FServerAccessor::IsBroadcastScheduled(Server));

		FServerAccessor::Tick(Server, 0.016f);
		TestFalse("Flag is cleared after Tick with no sessions", FServerAccessor::IsBroadcastScheduled(Server));
	});
}

// ---------------------------------------------------------------------------
// FModelContextProtocolServerUrlPathTests
//
// Verifies that `FModelContextProtocolServer::Start` rejects misconfigured
// URL paths before they reach `FHttpRouter::BindRoute` and trip the
// `HttpPath.IsValidPath()` assertion.
// ---------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FModelContextProtocolServerUrlPathTests, "AIAssistant.ModelContextProtocol.Server.UrlPath", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	TUniquePtr<FModelContextProtocolServer> Server;
	// An arbitrary port is safe because every case rejects its invalid path before starting a listener.
	static constexpr uint32 TestPort = 15872;
END_DEFINE_SPEC(FModelContextProtocolServerUrlPathTests)

void FModelContextProtocolServerUrlPathTests::Define()
{
	BeforeEach([this]()
	{
		Server = MakeUnique<FModelContextProtocolServer>();
	});

	AfterEach([this]()
	{
		Server.Reset();
	});

	Describe("Start with an invalid UrlPath", [this]()
	{
		// Each invalid-path case emits a `LogModelContextProtocol: Error: Invalid MCP server URL path ...`
		// from the validation path. That is the expected behaviour; allow-list it so the automation
		// framework doesn't flag the deliberate error log as a test failure. 
		const FString InvalidPathLogPattern = TEXT("Invalid MCP server URL path");

		It("should not start the server when UrlPath is empty", [this, InvalidPathLogPattern]()
		{
			AddExpectedError(InvalidPathLogPattern, EAutomationExpectedErrorFlags::Contains, 1);
			Server->Start(TestPort, TEXT(""));
			TestFalse("IsRunning after empty path", Server->IsRunning());
		});

		It("should not start the server when UrlPath lacks the leading slash", [this, InvalidPathLogPattern]()
		{
			AddExpectedError(InvalidPathLogPattern, EAutomationExpectedErrorFlags::Contains, 1);
			Server->Start(TestPort, TEXT("mcp"));
			TestFalse("IsRunning after path without leading slash", Server->IsRunning());
		});

		It("should not start the server when UrlPath is just root", [this, InvalidPathLogPattern]()
		{
			AddExpectedError(InvalidPathLogPattern, EAutomationExpectedErrorFlags::Contains, 1);
			Server->Start(TestPort, TEXT("/"));
			TestFalse("IsRunning after root path", Server->IsRunning());
		});

		It("should not start the server when UrlPath contains a disallowed character", [this, InvalidPathLogPattern]()
		{
			AddExpectedError(InvalidPathLogPattern, EAutomationExpectedErrorFlags::Contains, 1);
			Server->Start(TestPort, TEXT("/mcp api"));
			TestFalse("IsRunning after path with space", Server->IsRunning());
		});

		It("should not start the server when UrlPath contains a comma", [this, InvalidPathLogPattern]()
		{
			AddExpectedError(InvalidPathLogPattern, EAutomationExpectedErrorFlags::Contains, 1);
			Server->Start(TestPort, TEXT("/mcp,v1"));
			TestFalse("IsRunning after path with comma", Server->IsRunning());
		});
	});
}

// ---------------------------------------------------------------------------
// FModelContextProtocolServerStartupTests
//
// Verifies listener failure, route failure, and restart handling in
// `FModelContextProtocolServer::Start`.
//
// Scope: this pins MCP's handling of a refused listener, not the refusal
// itself. A real port conflict is refused inside `FSocket::Bind`, the port
// below by the port-range guard, and both cause `StartListener` to return
// no router, which is where this spec starts.
// ---------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FModelContextProtocolServerStartupTests, "AIAssistant.ModelContextProtocol.Server.Startup", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	TUniquePtr<FModelContextProtocolServer> Server;
	// One past the widest port a socket address accepts, so StartListener refuses it before listener construction.
	static constexpr uint32 UnbindablePort = TNumericLimits<uint16>::Max() + 1;
	// Distinct from the default 8000 so the editor's own MCP server keeps running while this spec executes.
	static constexpr uint32 ServedPort = 15881;
	static constexpr uint32 DestinationPort = 15882;
END_DEFINE_SPEC(FModelContextProtocolServerStartupTests)

void FModelContextProtocolServerStartupTests::Define()
{
	BeforeEach([this]()
	{
		Server = MakeUnique<FModelContextProtocolServer>();
	});

	AfterEach([this]()
	{
		Server->Stop();
		Server.Reset();
	});

	// The engine's listener and module lines are suppressed rather than required: their wording and severity are not this spec's contract. Only the plugin's own refusal is asserted. The EULA notice rides every successful Start and is suppressed for the same reason.
	const auto ExpectRefusalNotices = [this]()
	{
		AddExpectedError(TEXT("Invalid HTTP listener port"), EAutomationExpectedErrorFlags::Contains, -1);
		AddExpectedError(TEXT("MCP server listener could not start on port"), EAutomationExpectedErrorFlags::Contains, 1);
	};

	const auto ExpectStartupNotices = [this]()
	{
		AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, -1);
		AddExpectedError(TEXT("stopping first"), EAutomationExpectedErrorFlags::Contains, -1);
	};

	It("should report not running when its listener cannot start", [this, ExpectRefusalNotices]()
	{
		ExpectRefusalNotices();

		Server->Start(UnbindablePort, UE::ModelContextProtocol::DefaultServerUrlPath);

		TestFalse("IsRunning after a listener start failure", Server->IsRunning());
		TestEqual("GetPort after a listener start failure", Server->GetPort(), 0u);
		TestTrue("GetUrlPath after a listener start failure", Server->GetUrlPath().IsEmpty());
		TestTrue("GetUrl after a listener start failure", Server->GetUrl().IsEmpty());
		TestFalse("Ticking after a listener start failure", UE::ModelContextProtocol::FServerAccessor::IsTicking(*Server));
	});

	It("should keep serving the port it holds when a restart onto an unbindable port is refused", [this, ExpectRefusalNotices, ExpectStartupNotices]()
	{
		ExpectRefusalNotices();
		ExpectStartupNotices();

		const FString ServedUrlPath = TEXT("/mcp-restart");
		Server->Start(ServedPort, ServedUrlPath);
		if (!TestTrue("Precondition: the server bound its port", Server->IsRunning()))
		{
			return;
		}

		Server->Start(UnbindablePort, UE::ModelContextProtocol::DefaultServerUrlPath);

		// Stop() ends every session and cancels every in-flight call, so a refused restart must not reach it.
		TestTrue("IsRunning after a refused restart", Server->IsRunning());
		TestEqual("GetPort after a refused restart", Server->GetPort(), ServedPort);
		TestEqual("GetUrlPath after a refused restart", Server->GetUrlPath(), ServedUrlPath);
	});

	It("should accept a restart onto the port it is already serving", [this, ExpectStartupNotices]()
	{
		ExpectStartupNotices();

		// Acquiring before the teardown asks the module for a port this same process holds, which must resolve to the listener already serving it rather than read as a conflict.
		Server->Start(ServedPort, TEXT("/mcp-first"));
		if (!TestTrue("Precondition: the server bound its port", Server->IsRunning()))
		{
			return;
		}

		Server->Start(ServedPort, TEXT("/mcp-second"));

		TestTrue("IsRunning after a same-port restart", Server->IsRunning());
		TestEqual("GetPort after a same-port restart", Server->GetPort(), ServedPort);
		TestEqual("GetUrlPath after a same-port restart", Server->GetUrlPath(), FString(TEXT("/mcp-second")));
	});

	It("should move a running server to a different available port", [this, ExpectStartupNotices]()
	{
		ExpectStartupNotices();

		Server->Start(ServedPort, TEXT("/mcp-first"));
		if (!TestTrue("Precondition: the server bound its first port", Server->IsRunning()))
		{
			return;
		}

		Server->Start(DestinationPort, TEXT("/mcp-second"));

		TestTrue("IsRunning after a different-port restart", Server->IsRunning());
		TestEqual("GetPort after a different-port restart", Server->GetPort(), DestinationPort);
		TestEqual("GetUrlPath after a different-port restart", Server->GetUrlPath(), FString(TEXT("/mcp-second")));
	});

	It("should report not running when another server owns its routes", [this]()
	{
		AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("MCP server could not bind all routes"), EAutomationExpectedErrorFlags::Contains, 1);

		FModelContextProtocolServer ExistingServer;
		ExistingServer.Start(ServedPort, UE::ModelContextProtocol::DefaultServerUrlPath);
		if (!TestTrue("Precondition: the existing server bound its routes", ExistingServer.IsRunning()))
		{
			return;
		}

		Server->Start(ServedPort, UE::ModelContextProtocol::DefaultServerUrlPath);

		TestTrue("Existing server remains running after duplicate route refusal", ExistingServer.IsRunning());
		TestFalse("Second server is not running after duplicate route refusal", Server->IsRunning());
		TestEqual("Second server has no port after duplicate route refusal", Server->GetPort(), 0u);
		TestTrue("Second server has no URL path after duplicate route refusal", Server->GetUrlPath().IsEmpty());
	});
}

// ---------------------------------------------------------------------------
// FModelContextProtocolSettingsEnforceValidServerUrlPathTests
//
// Direct coverage for `UModelContextProtocolSettings::EnforceValidServerUrlPath`,
// the shared sanitiser called from the editor-side `PostEditChangeProperty`
// guard. Tests the logic without going through the UObject property machinery.
// ---------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FModelContextProtocolSettingsEnforceValidServerUrlPathTests, "AIAssistant.ModelContextProtocol.Settings.EnforceValidServerUrlPath", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolSettingsEnforceValidServerUrlPathTests)

void FModelContextProtocolSettingsEnforceValidServerUrlPathTests::Define()
{
	const FString InvalidPathLogPattern = TEXT("not a valid HTTP path");
	const FString DefaultPath = UE::ModelContextProtocol::DefaultServerUrlPath;

	Describe("with an invalid path", [this, InvalidPathLogPattern, DefaultPath]()
	{
		It("should replace an empty path with the default", [this, InvalidPathLogPattern, DefaultPath]()
		{
			AddExpectedError(InvalidPathLogPattern, EAutomationExpectedErrorFlags::Contains, 1);
			FString Path = TEXT("");
			UModelContextProtocolSettings::EnforceValidServerUrlPath(Path);
			TestEqual("Empty path reverted to default", Path, DefaultPath);
		});

		It("should replace a path missing the leading slash with the default", [this, InvalidPathLogPattern, DefaultPath]()
		{
			AddExpectedError(InvalidPathLogPattern, EAutomationExpectedErrorFlags::Contains, 1);
			FString Path = TEXT("mcp");
			UModelContextProtocolSettings::EnforceValidServerUrlPath(Path);
			TestEqual("Path without leading slash reverted to default", Path, DefaultPath);
		});

		It("should replace the root path with the default", [this, InvalidPathLogPattern, DefaultPath]()
		{
			AddExpectedError(InvalidPathLogPattern, EAutomationExpectedErrorFlags::Contains, 1);
			FString Path = TEXT("/");
			UModelContextProtocolSettings::EnforceValidServerUrlPath(Path);
			TestEqual("Root path reverted to default", Path, DefaultPath);
		});

		It("should replace a path with a disallowed character with the default", [this, InvalidPathLogPattern, DefaultPath]()
		{
			AddExpectedError(InvalidPathLogPattern, EAutomationExpectedErrorFlags::Contains, 1);
			FString Path = TEXT("/mcp api");
			UModelContextProtocolSettings::EnforceValidServerUrlPath(Path);
			TestEqual("Path with space reverted to default", Path, DefaultPath);
		});
	});

	Describe("with a valid path", [this]()
	{
		It("should leave '/mcp' unchanged", [this]()
		{
			FString Path = TEXT("/mcp");
			UModelContextProtocolSettings::EnforceValidServerUrlPath(Path);
			TestEqual("Valid '/mcp' unchanged", Path, TEXT("/mcp"));
		});

		It("should leave a nested valid path unchanged", [this]()
		{
			FString Path = TEXT("/api/mcp");
			UModelContextProtocolSettings::EnforceValidServerUrlPath(Path);
			TestEqual("Valid nested path unchanged", Path, TEXT("/api/mcp"));
		});
	});
}

BEGIN_DEFINE_SPEC(FModelContextProtocolSettingsEnforceValidAdditionalAllowedOriginsTests, "AIAssistant.ModelContextProtocol.Settings.EnforceValidAdditionalAllowedOrigins", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolSettingsEnforceValidAdditionalAllowedOriginsTests)

void FModelContextProtocolSettingsEnforceValidAdditionalAllowedOriginsTests::Define()
{
	Describe("Additional Allowed Origins Validation", [this]()
	{
		It("should keep an entry the server would accept and drop every entry it would refuse", [this]()
		{
			// The validator and the matcher share TryParseBareOrigin, so an entry stored here is one IsOriginAllowed can match. Storing a shape the matcher refuses would leave the user a silent 403 and no log line.
			TArray<FString> Origins = {
				TEXT("https://tools.example.com"),
				TEXT("  https://spaced.example.com:8080/  "),
				TEXT("https://default.example.com:443"),
				TEXT("https://max.example.com:65535"),
				TEXT(""),
				TEXT("///"),
				TEXT("tools.example.com"),
				TEXT("http://:8080"),
				TEXT("https://tools.example.com:80abc"),
				TEXT("https://tools.example.com:65536"),
				TEXT("http://user@tools.example.com"),
				TEXT("https://tools.example.com/path"),
				TEXT("https://tools.example.com?q=1"),
				// The parser is the only gate in front of a verbatim echo into Access-Control-Allow-Origin, so a scheme carrying a control character must not reach it.
				TEXT("\r\nX-Evil:1://tools.example.com"),
				TEXT("1http://tools.example.com")
			};

			// Matched literally, because AddExpectedError treats its pattern as a regex by default and the `[:port]` in this message would parse as a bracket expression.
			AddExpectedError(TEXT("is not a scheme://host[:port] origin and was removed"), EAutomationExpectedErrorFlags::Contains, /*Occurrences*/ 0, /*IsRegex*/ false);
			UModelContextProtocolSettings::EnforceValidAdditionalAllowedOrigins(Origins);

			TestEqual("Should keep only the four well-formed entries and the blank row", Origins.Num(), 5);
			TestTrue("Should keep a bare origin", Origins.Contains(TEXT("https://tools.example.com")));
			TestTrue("Should normalize a padded entry rather than drop it", Origins.Contains(TEXT("https://spaced.example.com:8080")));
			TestTrue("Should remove the default HTTPS port", Origins.Contains(TEXT("https://default.example.com")));
			TestTrue("Should keep the largest valid port", Origins.Contains(TEXT("https://max.example.com:65535")));
			TestTrue("Should keep the blank row the array add button creates", Origins.Contains(FString()));
		});

		It("should validate settings after config reload", [this]()
		{
			UModelContextProtocolSettings* Settings = NewObject<UModelContextProtocolSettings>();
			Settings->ServerUrlPath = TEXT("not-a-path");
			Settings->AdditionalAllowedOrigins = {TEXT("not-an-origin")};

			AddExpectedError(TEXT("ServerUrlPath"), EAutomationExpectedErrorFlags::Contains, /*Occurrences*/ 0);
			AddExpectedError(TEXT("is not a scheme://host[:port] origin and was removed"), EAutomationExpectedErrorFlags::Contains, /*Occurrences*/ 0, /*IsRegex*/ false);
			Settings->PostReloadConfig(nullptr);

			TestEqual("Should restore the default server path", Settings->ServerUrlPath, UE::ModelContextProtocol::DefaultServerUrlPath);
			TestTrue("Should remove an invalid reloaded Origin", Settings->AdditionalAllowedOrigins.IsEmpty());
		});
	});
}

// ---------------------------------------------------------------------------
// FModelContextProtocolServerToolCallFramingTests
//
// Verifies that `ProcessToolCallJsonRpcCall` chooses its response framing from
// whether the client accepts an event stream and sent a progress token (with heartbeats on, the default):
//   - Without `text/event-stream` in Accept, or without a progress token: a single
//     application/json response, Content-Length framed, with no streaming flags.
//   - With both: one write that opens a text/event-stream response backed by a
//     body queue. The queue receives an SSE comment at once, so headers precede
//     the tool, then the result as the final event, which completes the queue.
//
// Driven at the handler level via FServerAccessor with a synchronous tool, so
// every write and queued frame is captured deterministically without a real
// HTTP/1.1 client round-trip.
// ---------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FModelContextProtocolServerToolCallFramingTests, "AIAssistant.ModelContextProtocol.Server.ToolCallFraming", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolServerToolCallFramingTests)

void FModelContextProtocolServerToolCallFramingTests::Define()
{
	using namespace UE::ModelContextProtocol;

	for (const bool bWithProgressToken : {true, false})
	{
		It(FString::Printf(TEXT("must answer a tools/call %s with a single framed application/json response"), bWithProgressToken ? TEXT("that does not accept an event stream") : TEXT("without a progress token")), [this, bWithProgressToken]()
		{
			FModelContextProtocolServer Server;
			TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();

			const TArray<FCapturedResponse> Responses = FServerAccessor::RunToolCallAndCaptureResponses(Server, Tool, bWithProgressToken, /*bAcceptsEventStream*/ !bWithProgressToken);

			if (TestEqual("A call that isn't streamed writes exactly once", Responses.Num(), 1))
			{
				const FCapturedResponse& Response = Responses[0];
				TestTrue("Content-Type is application/json", Response.ContentType.Contains(TEXT("application/json")));
				TestFalse("Content-Type is not text/event-stream", Response.ContentType.Contains(TEXT("text/event-stream")));
				TestFalse("No MultipleWriteStream flag", EnumHasAnyFlags(Response.Flags, EHttpServerResponseFlags::MultipleWriteStream));
				TestFalse("No HasAdditionalWrites flag", EnumHasAnyFlags(Response.Flags, EHttpServerResponseFlags::HasAdditionalWrites));
				TestFalse("No SkipHeaderWrite flag", EnumHasAnyFlags(Response.Flags, EHttpServerResponseFlags::SkipHeaderWrite));
				// The framed JSON body carries the JSON-RPC envelope inline (no SSE "data:" prefix).
				TestTrue("Body carries the JSON-RPC result", Response.Body.Contains(TEXT("\"result\"")));
				TestFalse("Body is not SSE-framed", Response.Body.Contains(TEXT("data:")));
			}
		});
	}

	It("must stream a tools/call with a progress token through one body-queue response", [this]()
	{
		FModelContextProtocolServer Server;
		TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();

		const TArray<FCapturedResponse> Responses = FServerAccessor::RunToolCallAndCaptureResponses(Server, Tool, /*bWithProgressToken*/ true, /*bAcceptsEventStream*/ true);

		// Later frames go to the queue, so the connection never receives a second write.
		if (TestEqual("A streamed call writes once", Responses.Num(), 1))
		{
			const FCapturedResponse& Open = Responses[0];
			TestTrue("The write is text/event-stream", Open.ContentType.Contains(TEXT("text/event-stream")));
			TestFalse("The write uses no multiple-write flags", EnumHasAnyFlags(Open.Flags, EHttpServerResponseFlags::MultipleWriteStream));
			if (TestTrue("The write carries a body queue", Open.StreamingBodyQueue.IsValid() && Open.StreamingBodyComplete.IsValid()))
			{
				const TArray<FString> Frames = FServerAccessor::DrainStreamingBody(Open.StreamingBodyQueue);
				if (TestEqual("The queue holds the opening comment and the result", Frames.Num(), 2))
				{
					TestTrue("The first frame is an SSE comment", Frames[0].StartsWith(TEXT(":")));
					TestTrue("The last frame carries the JSON-RPC result", Frames[1].Contains(TEXT("data:")) && Frames[1].Contains(TEXT("\"result\"")));
				}
				TestTrue("The result completes the queue", Open.StreamingBodyComplete->Load());
			}
		}
	});


	for (const FString Reason : {TEXT("42"), TEXT("null"), TEXT("false"), TEXT("[]"), TEXT("{}")})
	{
		It(FString::Printf(TEXT("rejects cancellation reason %s without cancelling the tool"), *Reason), [this, Reason]()
		{
			FModelContextProtocolServer Server;
			const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
			const FString SessionId = TEXT("invalid-cancellation-reason");
			const FModelContextProtocolToolRequestId RequestId = FServerAccessor::AddInitializedSessionWithTool(Server, SessionId, Tool);
			const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
			Parameters->SetField(TEXT("requestId"), RequestId.GetRequestId());
			TSharedPtr<FJsonObject> ReasonObject;
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("{\"reason\":") + Reason + TEXT("}")), ReasonObject);
			Parameters->SetField(TEXT("reason"), ReasonObject->TryGetField(TEXT("reason")));
			FHttpServerRequest Request;
			Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
			TUniquePtr<FHttpServerResponse> Response;
			FServerAccessor::ProcessJsonRpcCall(Server, Request, nullptr, TEXT("notifications/cancelled"), Parameters, TOptional<EProtocolVersion>(), [&Response](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); });
			if (!TestTrue("The notification receives a response", Response.IsValid())) { return; }
			TestEqual("Malformed reasons return 400", Response->Code, EHttpServerResponseCodes::BadRequest);
			TestFalse("Malformed reasons do not cancel the tool", Tool->bCancelAsyncCalled);
		});
	}

	It("must send progress to a sessionless 2026-07-28 call that carries a token", [this]()
	{
		TGuardValue<float> ProgressInterval(UE::ModelContextProtocol::ProgressIntervalSeconds, 0.01f);
		FModelContextProtocolServer Server;
		const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
		Tool->Name = TEXT("sessionless_progress_tool");
		Tool->bDeferCompletion = true;
		// Declared before the scope guards, so a completion they drive can still write to it.
		TArray<TUniquePtr<FHttpServerResponse>> Responses;
		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		Module.AddTool(Tool);
		ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
		ON_SCOPE_EXIT { Tool->CompleteAllDeferred(); };

		TestTrue("The sessionless call was handled", FServerAccessor::RunToolCall(Server, nullptr, MakeShared<FJsonValueNumber>(1), Tool->Name, FHttpServerRequest(), nullptr, [&Responses](TUniquePtr<FHttpServerResponse>&& Response) { Responses.Add(MoveTemp(Response)); }, /*bWithProgressToken*/ true));
		FPlatformProcess::Sleep(0.02f);
		FServerAccessor::Tick(Server, 0.016f);

		if (!TestEqual("The sessionless call opens one stream", Responses.Num(), 1) || !Responses[0].IsValid()) { return; }
		bool bProgressSent = false;
		for (const FString& Frame : FServerAccessor::DrainStreamingBody(Responses[0]->StreamingBodyQueue))
		{
			bProgressSent |= Frame.Contains(TEXT("notifications/progress"));
		}
		TestTrue("The heartbeat reaches the sessionless stream", bProgressSent);
	});

	It("must not cancel a progress tool before it starts", [this]()
	{
		FModelContextProtocolServer Server;
		const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
		Tool->Name = TEXT("cancel_before_start_tool");
		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		Module.AddTool(Tool);
		ON_SCOPE_EXIT { Module.RemoveTool(Tool); };

		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("cancel-before-start-session"));
		const TSharedPtr<FJsonValue> RequestId = MakeShared<FJsonValueNumber>(1);
		int32 ResponseCount = 0;
		TSharedPtr<TAtomic<bool>> StreamComplete;
		bool bCancellationAccepted = false;
		FHttpResultCallback OnComplete = [&Server, &Session, &RequestId, &ResponseCount, &StreamComplete, &bCancellationAccepted](TUniquePtr<FHttpServerResponse>&& Response)
		{
			++ResponseCount;
			if (!Response.IsValid() || !Response->StreamingBodyQueue.IsValid())
			{
				return;
			}
			StreamComplete = Response->StreamingBodyComplete;

			FHttpServerRequest CancelRequest;
			CancelRequest.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID});
			const TSharedRef<FJsonObject> CancelParams = MakeShared<FJsonObject>();
			CancelParams->SetField(TEXT("requestId"), RequestId);
			FServerAccessor::ProcessJsonRpcCall(Server, CancelRequest, nullptr, TEXT("notifications/cancelled"), CancelParams, TOptional<EProtocolVersion>(), [&bCancellationAccepted](TUniquePtr<FHttpServerResponse>&& CancelResponse)
			{
				bCancellationAccepted = CancelResponse.IsValid() && CancelResponse->Code == EHttpServerResponseCodes::Accepted;
			});
		};

		TestTrue("The progress request was handled", FServerAccessor::RunToolCall(Server, Session, RequestId, Tool->Name, FHttpServerRequest(), nullptr, OnComplete, /*bWithProgressToken*/true));
		TestTrue("The cancellation notification was accepted", bCancellationAccepted);
		TestEqual("The stream opened with a single write", ResponseCount, 1);
		TestTrue("The cancellation closed the stream", StreamComplete.IsValid() && StreamComplete->Load());
		TestFalse("The tool did not start", Tool->bRunAsyncCalled);
		TestFalse("The server did not cancel a tool that never started", Tool->bCancelAsyncCalled);
		TestTrue("The cancelled request left the active table", Session->RequestState.ActiveRequests.IsEmpty());
	});
}

BEGIN_DEFINE_SPEC(FModelContextProtocolServerNotificationTests, "AIAssistant.ModelContextProtocol.Server.Notifications", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolServerNotificationTests)

void FModelContextProtocolServerNotificationTests::Define()
{
	using namespace UE::ModelContextProtocol;

	const auto Send = [](FModelContextProtocolServer& Server, const FString& SessionId, const TSharedPtr<FJsonValue>& RequestId, const FString& Method)
	{
		FHttpServerRequest Request;
		Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
		TUniquePtr<FHttpServerResponse> Response;
		FServerAccessor::ProcessJsonRpcCall(Server, Request, RequestId, Method, nullptr, TOptional<EProtocolVersion>(), [&Response](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); });
		return Response;
	};

	It("accepts a client notification it has no handler for", [this, Send]()
	{
		FModelContextProtocolServer Server;
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("unhandled-notification"));
		const TUniquePtr<FHttpServerResponse> Response = Send(Server, Session->ID, nullptr, TEXT("notifications/roots/list_changed"));
		if (!TestTrue("The notification receives a response", Response.IsValid())) { return; }
		TestEqual("The notification is accepted", Response->Code, EHttpServerResponseCodes::Accepted);
		TestTrue("The response has no body", Response->Body.IsEmpty());
	});

	It("rejects an unhandled notification for an unknown session", [this, Send]()
	{
		FModelContextProtocolServer Server;
		const TUniquePtr<FHttpServerResponse> Response = Send(Server, TEXT("unknown-session"), nullptr, TEXT("notifications/roots/list_changed"));
		if (!TestTrue("The notification receives a response", Response.IsValid())) { return; }
		TestEqual("An unknown session returns 404 so the client can reinitialize", Response->Code, EHttpServerResponseCodes::NotFound);
	});

	It("rejects a request for an unknown notification method", [this, Send]()
	{
		FModelContextProtocolServer Server;
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("notification-method-request"));
		const TUniquePtr<FHttpServerResponse> Response = Send(Server, Session->ID, MakeShared<FJsonValueNumber>(1), TEXT("notifications/roots/list_changed"));
		if (!TestTrue("The request receives a response", Response.IsValid())) { return; }
		TestEqual("A request with an id is not treated as a notification", Response->Code, EHttpServerResponseCodes::BadRequest);
	});

	It("rejects a request without an id whose method is not a notification", [this, Send]()
	{
		FModelContextProtocolServer Server;
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("idless-request"));
		const TUniquePtr<FHttpServerResponse> Response = Send(Server, Session->ID, nullptr, TEXT("tools/list"));
		if (!TestTrue("The request receives a response", Response.IsValid())) { return; }
		TestEqual("Only notifications/ methods may omit the id", Response->Code, EHttpServerResponseCodes::BadRequest);
	});
}

BEGIN_DEFINE_SPEC(FModelContextProtocolServerToolProtocolVersionTests, "AIAssistant.ModelContextProtocol.Server.ToolProtocolVersion", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	bool bPreviousToolSearch = false;
END_DEFINE_SPEC(FModelContextProtocolServerToolProtocolVersionTests)

void FModelContextProtocolServerToolProtocolVersionTests::Define()
{
	using namespace UE::ModelContextProtocol;

	struct FProtocolVersionCapturingTool : FMockModelContextProtocolTool
	{
		using FMockModelContextProtocolTool::RunAsync;

		TOptional<EProtocolVersion> LastProtocolVersion;

		virtual void RunAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, EProtocolVersion Version, const FResultCallback& OnComplete) override
		{
			LastProtocolVersion = Version;
			FMockModelContextProtocolTool::RunAsync(RequestId, Params, OnComplete);
		}
	};

	BeforeEach([this]()
	{
		UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
		bPreviousToolSearch = Settings->bEnableToolSearch;
		Settings->bEnableToolSearch = true;
		OnToolSearchEnabledChanged().Broadcast();
	});

	AfterEach([this]()
	{
		GetMutableDefault<UModelContextProtocolSettings>()->bEnableToolSearch = bPreviousToolSearch;
		OnToolSearchEnabledChanged().Broadcast();
	});

	It("keeps tools that override the version-independent RunAsync compatible", [this]()
	{
		const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
		const FModelContextProtocolToolRequestId RequestId(MakeShared<FJsonValueNumber>(1));
		bool bCompleted = false;

		static_cast<IModelContextProtocolTool&>(*Tool).RunAsync(RequestId, MakeShared<FJsonObject>(), EProtocolVersion::Version2025_06_18, [&bCompleted](const FModelContextProtocolToolResult&)
		{
			bCompleted = true;
		});

		TestTrue("The version-independent overload ran", Tool->bRunAsyncCalled);
		TestTrue("The tool completed", bCompleted);
	});

	It("passes the selected version to a direct tool", [this]()
	{
		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		const TSharedRef<FProtocolVersionCapturingTool> Tool = MakeShared<FProtocolVersionCapturingTool>();
		Tool->Name = TEXT("direct_protocol_version");
		Module.AddTool(Tool);
		ON_SCOPE_EXIT { Module.RemoveTool(Tool); };

		FModelContextProtocolServer Server;
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("direct-version"), EProtocolVersion::Version2025_06_18);
		FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueNumber>(1), Tool->Name, FHttpServerRequest());

		if (TestTrue("The direct tool received a protocol version", Tool->LastProtocolVersion.IsSet()))
		{
			TestEqual("The direct tool received the selected version", Tool->LastProtocolVersion.GetValue(), EProtocolVersion::Version2025_06_18);
		}
	});

	It("passes the selected version through call_tool", [this]()
	{
		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		if (!TestTrue("Tool search registered call_tool", Module.FindTool(TEXT("call_tool")).IsValid()))
		{
			return;
		}

		const TSharedRef<FProtocolVersionCapturingTool> Tool = MakeShared<FProtocolVersionCapturingTool>();
		Tool->Name = TEXT("wrapped_protocol_version");
		Module.AddTool(Tool);
		ON_SCOPE_EXIT { Module.RemoveTool(Tool); };

		const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
		Arguments->SetStringField(TEXT("tool_name"), Tool->Name);

		FModelContextProtocolServer Server;
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("wrapped-version"), EProtocolVersion::Version2024_11_05);
		FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueNumber>(1), TEXT("call_tool"), FHttpServerRequest(), Arguments);

		if (TestTrue("The wrapped tool received a protocol version", Tool->LastProtocolVersion.IsSet()))
		{
			TestEqual("The wrapped tool received the selected version", Tool->LastProtocolVersion.GetValue(), EProtocolVersion::Version2024_11_05);
		}
	});
}

// ---------------------------------------------------------------------------
// FModelContextProtocolServerGetUrlTests
//
// Pins `FModelContextProtocolServer::GetUrl`'s empty/non-empty contract directly
// rather than relying on the live-HTTP specs to exercise it transitively.
// ---------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FModelContextProtocolServerGetUrlTests, "AIAssistant.ModelContextProtocol.Server.GetUrl", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	TUniquePtr<FModelContextProtocolServer> Server;
	// Distinct from the default 8000 so the editor's own MCP server can keep running while this spec executes.
	static constexpr uint32 TestPort = 15880;
END_DEFINE_SPEC(FModelContextProtocolServerGetUrlTests)

void FModelContextProtocolServerGetUrlTests::Define()
{
	BeforeEach([this]()
	{
		Server = MakeUnique<FModelContextProtocolServer>();
	});

	AfterEach([this]()
	{
		Server->Stop();
		Server.Reset();
	});

	It("should return an empty string when the server has never started", [this]()
	{
		TestTrue("GetUrl() returns empty before Start", Server->GetUrl().IsEmpty());
	});

	It("should return an empty string after Stop", [this]()
	{
		Server->Start(TestPort, TEXT("/mcp-test"));
		Server->Stop();
		TestTrue("GetUrl() returns empty after Stop", Server->GetUrl().IsEmpty());
	});

	It("should compose http://127.0.0.1:<port><path> from the live port and URL path", [this]()
	{
		const FString TestUrlPath = TEXT("/mcp-test");
		Server->Start(TestPort, TestUrlPath);
		const FString ExpectedUrl = FString::Printf(TEXT("http://127.0.0.1:%u%s"), TestPort, *TestUrlPath);
		TestEqual("GetUrl() composes from GetPort() + GetUrlPath()", Server->GetUrl(), ExpectedUrl);
	});
}

// Releasing the connection token lets these tests signal teardown without relying on a failed response write.

BEGIN_DEFINE_SPEC(FModelContextProtocolServerDisconnectSweepTests, "AIAssistant.ModelContextProtocol.Server.DisconnectSweep", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	bool bPreviousToolSearch = false;
END_DEFINE_SPEC(FModelContextProtocolServerDisconnectSweepTests)

void FModelContextProtocolServerDisconnectSweepTests::Define()
{
	using namespace UE::ModelContextProtocol;
	BeforeEach([this]()
	{
		UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
		bPreviousToolSearch = Settings->bEnableToolSearch;
		Settings->bEnableToolSearch = true;
		OnToolSearchEnabledChanged().Broadcast();
	});
	AfterEach([this]()
	{
		GetMutableDefault<UModelContextProtocolSettings>()->bEnableToolSearch = bPreviousToolSearch;
		OnToolSearchEnabledChanged().Broadcast();
	});

	It("cancels a tool whose connection died, and not before it dies", [this]()
	{
		FModelContextProtocolServer Server;

		TSharedPtr<FHttpConnectionLiveness> ConnectionLiveness = MakeShared<FHttpConnectionLiveness>();
		const TSharedPtr<FMockModelContextProtocolTool> MockTool = MakeShared<FMockModelContextProtocolTool>();
		const FModelContextProtocolToolRequestId InjectedRequestId = FServerAccessor::AddInitializedSessionWithTool(Server, TEXT("disconnect-sweep-session"), MockTool, FHttpResultCallback(), FHttpResultCallback(), ConnectionLiveness);

		FServerAccessor::Tick(Server, 0.016f);
		TestFalse("CancelAsync not called while the connection is alive", MockTool->bCancelAsyncCalled);

		// Releasing the only strong reference is what `FHttpConnection::Destroy` does on a failed write.
		ConnectionLiveness.Reset();

		FServerAccessor::Tick(Server, 0.016f);

		TestTrue("CancelAsync fired once the token expired", MockTool->bCancelAsyncCalled);
		TestTrue("CancelAsync received the injected request id", MockTool->LastCancelledRequestId == InjectedRequestId);
		TestTrue("Session outlives the request, because the connection died and not the session", FServerAccessor::HasSession(Server, TEXT("disconnect-sweep-session")));
	});

	It("leaves a request alone when it carries no connection liveness token", [this]()
	{
		FModelContextProtocolServer Server;

		const TSharedPtr<FMockModelContextProtocolTool> MockTool = MakeShared<FMockModelContextProtocolTool>();
		FServerAccessor::AddInitializedSessionWithTool(Server, TEXT("no-token-session"), MockTool);

		FServerAccessor::Tick(Server, 0.016f);

		TestFalse("A synthesised context is not mistaken for a dead connection", MockTool->bCancelAsyncCalled);
	});

	It("carries the token from a real request through dispatch, not just from an injected context", [this]()
	{
		FModelContextProtocolServer Server;

		// The other cases write the context directly, so only this one covers the dispatch-time copy that joins the two modules.
		const TSharedRef<FMockModelContextProtocolTool> MockTool = MakeShared<FMockModelContextProtocolTool>();

		// Without this the call completes inside RunAsync and leaves the sweep nothing to find, passing regardless.
		MockTool->bDeferCompletion = true;

		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		Module.AddTool(MockTool);
		ON_SCOPE_EXIT
		{
			Module.RemoveTool(MockTool);
			MockTool->CompleteAllDeferred();
		};
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("accessor-connection-join-session"));
		const TSharedPtr<FJsonValue> RequestId = MakeShared<FJsonValueString>(TEXT("connection-join-call"));

		// Stamped the way `FHttpConnection::CompleteRead` stamps it, so the dispatch-time copy is what is under test.
		TSharedPtr<FHttpConnectionLiveness> Liveness = MakeShared<FHttpConnectionLiveness>();
		FHttpServerRequest Request;
		Request.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(Liveness);
		TestTrue("The real request dispatched", FServerAccessor::RunToolCall(Server, Session, RequestId, MockTool->GetName(), Request));
		TestEqual("The tool started one invocation", MockTool->DeferredCompletions.Num(), 1);
		TestEqual("The request is active before disconnect", Session->RequestState.ActiveRequests.Num(), 1);
		Request.ConnectionLiveness.Reset();
		FServerAccessor::Tick(Server, 0.016f);
		TestFalse("Resetting the request leaves its copied token alive", MockTool->bCancelAsyncCalled);

		// The connection going away is the only signal, so nothing else tells the server this call is abandoned.
		Liveness.Reset();
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue("The request left ActiveRequests after the connection dropped", Session->RequestState.ActiveRequests.IsEmpty());

		// The proof of cancellation, because a call that merely completed would also leave `ActiveRequests`.
		TestTrue("CancelAsync reached a tool dispatched from a real request", MockTool->bCancelAsyncCalled);
		MockTool->CompleteDeferredByOrder(0);
		TestTrue("Completion drained the cancellation marker", Session->RequestState.CancelledRequestsPendingCompletion.IsEmpty());
	});

	It(TEXT("discards a disconnected worker result before the sweep and releases invocation ownership"), [this]()
	{
		int32 ResponseCount = 0;
		FModelContextProtocolServer Server;
		const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
		Tool->Name = TEXT("disconnected_worker_completion");
		Tool->bDeferCompletion = true;
		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		Module.AddTool(Tool);
		ON_SCOPE_EXIT
		{
			Module.RemoveTool(Tool);
			Tool->CompleteAllDeferred();
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		};
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("disconnected-worker-session"));
		const TSharedPtr<FJsonValue> RequestId = MakeShared<FJsonValueNumber>(1);
		TSharedPtr<FHttpConnectionLiveness> Connection = MakeShared<FHttpConnectionLiveness>();
		FHttpServerRequest Request;
		Request.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(Connection);
		const FHttpResultCallback OnComplete = [&ResponseCount](TUniquePtr<FHttpServerResponse>&&) { ++ResponseCount; };
		TestTrue(TEXT("The connection-backed request dispatched"), FServerAccessor::RunToolCall(Server, Session, RequestId, Tool->Name, Request, nullptr, OnComplete));
		if (!TestEqual(TEXT("The tool started one deferred invocation"), Tool->DeferredCompletions.Num(), 1))
		{
			return;
		}
		IModelContextProtocolTool::FResultCallback RetainedCompletion = Tool->DeferredCompletions[0].Completion;
		Async(EAsyncExecution::ThreadPool, [&Tool]() { Tool->CompleteDeferredByOrder(0); }).Wait();
		TestEqual(TEXT("Worker completion has not delivered its result"), ResponseCount, 0);
		TestEqual(TEXT("The invocation still awaits game-thread completion"), Session->RequestState.ActiveRequests.Num(), 1);
		Module.RemoveTool(Tool);
		Connection.Reset();
		const FModelContextProtocolToolContext* Context = Session->RequestState.ActiveRequests.Find(FModelContextProtocolToolRequestId(RequestId));
		if (!TestNotNull(TEXT("The queued invocation remains active"), Context) || !TestTrue(TEXT("The queued invocation carries its connection token"), Context->ConnectionLiveness.IsSet()))
		{
			return;
		}
		TestFalse(TEXT("The copied connection token expired"), Context->ConnectionLiveness.GetValue().IsValid());
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		TestEqual(TEXT("The disconnected result produces no response"), ResponseCount, 0);
		TestTrue(TEXT("Completion removes the active invocation before the sweep"), Session->RequestState.ActiveRequests.IsEmpty());
		TestTrue(TEXT("Completion leaves no cancellation reservation"), Session->RequestState.CancelledRequestsPendingCompletion.IsEmpty());
		TestFalse(TEXT("Completed work receives no cancellation"), Tool->bCancelAsyncCalled);
		TestTrue(TEXT("Completion releases the tool while a callback copy remains"), Tool.IsUnique());
		FServerAccessor::Tick(Server, 0.016f);
		TestFalse(TEXT("The later sweep does not cancel completed work"), Tool->bCancelAsyncCalled);
		Async(EAsyncExecution::ThreadPool, [RetainedCompletion = MoveTemp(RetainedCompletion)]() mutable { RetainedCompletion = nullptr; }).Wait();
		Module.AddTool(Tool);
		Tool->bDeferCompletion = false;
		Tool->bRunAsyncCalled = false;
		TestTrue(TEXT("The client can reuse its completed request id"), FServerAccessor::RunToolCall(Server, Session, RequestId, Tool->Name, FHttpServerRequest(), nullptr, OnComplete));
		TestTrue(TEXT("The reused request id starts another invocation"), Tool->bRunAsyncCalled);
		TestEqual(TEXT("A request without a connection still receives its result"), ResponseCount, 1);
		Connection = MakeShared<FHttpConnectionLiveness>();
		Request.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(Connection);
		TestTrue(TEXT("A connected request still dispatches"), FServerAccessor::RunToolCall(Server, Session, RequestId, Tool->Name, Request, nullptr, OnComplete));
		TestEqual(TEXT("A connected request still receives its result"), ResponseCount, 2);
		TestTrue(TEXT("All completed invocations leave the active map"), Session->RequestState.ActiveRequests.IsEmpty());
	});

	It("cancels a tool without progress when its actual POST client disconnects", [this]()
	{
		ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		TestNotNull("The socket subsystem is available", SocketSubsystem);
		if (SocketSubsystem == nullptr)
		{
			return;
		}
		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
		Tool->Name = TEXT("disconnect_post_socket_tool");
		Tool->bCompleteOnCancel = true;
		Module.AddTool(Tool);
		ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
		FModelContextProtocolServer Server;
		ON_SCOPE_EXIT { Tool->CompleteAllDeferred(); };
		AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, 1);
		Server.Start(15883, TEXT("/mcp-disconnect-test"));
		if (!TestTrue("The test server started", Server.IsRunning()))
		{
			return;
		}
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("disconnect-post-socket"));
		FUniqueSocket ClientSocket = SocketSubsystem->CreateUniqueSocket(NAME_Stream, TEXT("McpDisconnectTestClient"));
		TestTrue("The client socket was created", ClientSocket.IsValid());
		if (!ClientSocket)
		{
			return;
		}
		const TSharedRef<FInternetAddr> Address = SocketSubsystem->CreateInternetAddr();
		Address->SetLoopbackAddress();
		Address->SetPort(Server.GetPort());
		if (!TestTrue("The client connected to the actual listener", ClientSocket->Connect(*Address)))
		{
			return;
		}
		const FString Body = FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"arguments\":{}}}"), *Tool->Name);
		const FTCHARToUTF8 BodyUtf8(*Body);
		const FString Request = FString::Printf(TEXT("POST /mcp-disconnect-test HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\nMcp-Session-Id: %s\r\nContent-Length: %d\r\n\r\n%s"), *Session->ID, BodyUtf8.Length(), *Body);
		const FTCHARToUTF8 RequestUtf8(*Request);
		int32 BytesSent = 0;
		if (!TestTrue("The client sent its POST request", ClientSocket->Send(reinterpret_cast<const uint8*>(RequestUtf8.Get()), RequestUtf8.Length(), BytesSent)) || !TestEqual("The complete POST request was sent", BytesSent, RequestUtf8.Length()))
		{
			return;
		}
		const auto TickUntil = [&Server](TFunctionRef<bool()> IsComplete)
		{
			const double Deadline = FPlatformTime::Seconds() + 5.0;
			while (!IsComplete() && FPlatformTime::Seconds() < Deadline)
			{
				FHttpServerModule::Get().Tick(0.001f);
				FServerAccessor::Tick(Server, 0.001f);
				FPlatformProcess::Sleep(0.001f);
			}
		};
		TickUntil([&Tool]() { return Tool->bRunAsyncCalled; });
		if (!TestEqual("The actual POST route dispatched one deferred call", Tool->DeferredCompletions.Num(), 1))
		{
			return;
		}
		TestEqual("The tool stays active while its client is connected", Session->RequestState.ActiveRequests.Num(), 1);
		TestFalse("The connected tool receives no cancellation", Tool->bCancelAsyncCalled);
		ClientSocket.Reset();
		TickUntil([&Tool]() { return Tool->bCancelAsyncCalled; });
		TestTrue("Disconnect cancels the tool before server teardown", Tool->bCancelAsyncCalled);
		TestTrue("The disconnected request retired", Session->RequestState.ActiveRequests.IsEmpty());
		TestTrue("The cancelled tool completed and drained its marker", Session->RequestState.CancelledRequestsPendingCompletion.IsEmpty());
		TestTrue("The session survives its connection", FServerAccessor::HasSession(Server, Session->ID));
	});

	It("does not cancel a live replacement dispatched during another cancellation", [this]()
	{
		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		const TSharedRef<FMockModelContextProtocolTool> FirstTool = MakeShared<FMockModelContextProtocolTool>();
		const TSharedRef<FMockModelContextProtocolTool> SecondTool = MakeShared<FMockModelContextProtocolTool>();
		FirstTool->Name = TEXT("disconnect_reentry_first");
		SecondTool->Name = TEXT("disconnect_reentry_second");
		FirstTool->bDeferCompletion = true;
		SecondTool->bDeferCompletion = true;
		Module.AddTool(FirstTool);
		Module.AddTool(SecondTool);
		ON_SCOPE_EXIT
		{
			Module.RemoveTool(FirstTool);
			Module.RemoveTool(SecondTool);
		};
		FModelContextProtocolServer Server;
		ON_SCOPE_EXIT
		{
			FirstTool->CompleteAllDeferred();
			SecondTool->CompleteAllDeferred();
		};
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("disconnect-reentry"));
		TSharedPtr<FHttpConnectionLiveness> Disconnected = MakeShared<FHttpConnectionLiveness>();
		const TSharedPtr<FHttpConnectionLiveness> Connected = MakeShared<FHttpConnectionLiveness>();
		FHttpServerRequest OldRequest;
		OldRequest.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(Disconnected);
		FHttpServerRequest NewRequest;
		NewRequest.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(Connected);
		const TSharedPtr<FJsonValue> FirstId = MakeShared<FJsonValueNumber>(1);
		const TSharedPtr<FJsonValue> SecondId = MakeShared<FJsonValueNumber>(2);
		FServerAccessor::RunToolCall(Server, Session, FirstId, FirstTool->Name, OldRequest);
		FServerAccessor::RunToolCall(Server, Session, SecondId, SecondTool->Name, OldRequest);
		if (!TestEqual("First request reached its tool", FirstTool->DeferredCompletions.Num(), 1) || !TestEqual("Second request reached its tool", SecondTool->DeferredCompletions.Num(), 1))
		{
			return;
		}
		const uint64 OldSerial = SecondTool->LastRunAsyncRequestId.InvocationSerial;
		// The first cancellation must replace the other request before the sweep reaches its captured entry.
		Session->RequestState.ActiveRequests.KeySort([](const FModelContextProtocolToolRequestId& Left, const FModelContextProtocolToolRequestId& Right)
		{
			return Left.GetRequestId()->AsNumber() < Right.GetRequestId()->AsNumber();
		});
		FirstTool->CancelFunction = [&](const FModelContextProtocolToolRequestId&)
		{
			SecondTool->CompleteDeferredByOrder(0);
			FServerAccessor::RunToolCall(Server, Session, SecondId, SecondTool->Name, NewRequest);
		};
		ON_SCOPE_EXIT { FirstTool->CancelFunction = nullptr; };
		Disconnected.Reset();
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue("First disconnected request was cancelled", FirstTool->bCancelAsyncCalled);
		TestEqual("Second tool ran its replacement", SecondTool->DeferredCompletions.Num(), 2);
		TestTrue("The replacement has a new invocation serial", SecondTool->LastRunAsyncRequestId.InvocationSerial != OldSerial);
		TestFalse("The sweep leaves the replacement running", SecondTool->bCancelAsyncCalled);
		TestTrue("The live replacement remains active", Session->RequestState.ActiveRequests.Contains(FModelContextProtocolToolRequestId(SecondId)));
		SecondTool->CompleteDeferredByOrder(1);
		FirstTool->CompleteDeferredByOrder(0);
	});

	It("forwards cancellation through call_tool to the original invocation", [this]()
	{
		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		if (!TestTrue("Tool search registered call_tool", Module.FindTool(TEXT("call_tool")).IsValid()))
		{
			return;
		}
		const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
		Tool->Name = TEXT("disconnect_wrapped_tool");
		Tool->bCompleteOnCancel = true;
		const TSharedRef<FMockModelContextProtocolTool> ReplacementTool = MakeShared<FMockModelContextProtocolTool>();
		ReplacementTool->Name = Tool->Name;
		Module.AddTool(Tool);
		ON_SCOPE_EXIT
		{
			Module.RemoveTool(Tool);
			Module.RemoveTool(ReplacementTool);
		};
		FModelContextProtocolServer Server;
		ON_SCOPE_EXIT { Tool->CompleteAllDeferred(); };
		const TSharedRef<FModelContextProtocolSession> FirstSession = FServerAccessor::AddInitializedSession(Server, TEXT("wrapped-first"));
		const TSharedRef<FModelContextProtocolSession> SecondSession = FServerAccessor::AddInitializedSession(Server, TEXT("wrapped-second"));
		const TSharedPtr<FJsonValue> ClientId = MakeShared<FJsonValueNumber>(1);
		const TSharedPtr<FJsonObject> Arguments = MakeShared<FJsonObject>();
		Arguments->SetStringField(TEXT("tool_name"), Tool->Name);
		TSharedPtr<FHttpConnectionLiveness> Disconnected = MakeShared<FHttpConnectionLiveness>();
		FHttpServerRequest SecondRequest;
		SecondRequest.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(Disconnected);
		FServerAccessor::RunToolCall(Server, FirstSession, ClientId, TEXT("call_tool"), FHttpServerRequest(), Arguments);
		FServerAccessor::RunToolCall(Server, SecondSession, ClientId, TEXT("call_tool"), SecondRequest, Arguments);
		if (!TestEqual("Both wrapped calls reached the inner tool", Tool->DeferredCompletions.Num(), 2))
		{
			return;
		}
		const FModelContextProtocolToolRequestId SecondInvocation = Tool->DeferredCompletions[1].RequestId;
		Module.RemoveTool(Tool);
		Module.AddTool(ReplacementTool);
		Disconnected.Reset();
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue("Cancellation reached the original inner tool", Tool->bCancelAsyncCalled);
		TestTrue("Cancellation selected the disconnected session", Tool->LastCancelledRequestId == SecondInvocation);
		TestTrue("The first session's inner call remains pending", static_cast<bool>(Tool->DeferredCompletions[0].Completion));
		TestFalse("The second session completed during cancellation", static_cast<bool>(Tool->DeferredCompletions[1].Completion));
		TestFalse("A replacement registration receives no cancellation", ReplacementTool->bCancelAsyncCalled);
		TestTrue("The synchronous completion drained the cancellation marker", SecondSession->RequestState.CancelledRequestsPendingCompletion.IsEmpty());
		Tool->CompleteDeferredByOrder(0);
		TestTrue("The first session completed normally", FirstSession->RequestState.ActiveRequests.IsEmpty());
	});

	It("cleans up a wrapped call completed on a worker thread", [this]()
	{
		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		const TSharedPtr<IModelContextProtocolTool> CallTool = Module.FindTool(TEXT("call_tool"));
		if (!TestTrue("Tool search registered call_tool", CallTool.IsValid()))
		{
			return;
		}
		const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
		Tool->Name = TEXT("wrapped_worker_completion");
		Tool->bDeferCompletion = true;
		Module.AddTool(Tool);
		ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
		const FModelContextProtocolToolRequestId RequestId(MakeShared<FJsonValueNumber>(1), TEXT("worker-session"), 1);
		const TSharedPtr<FJsonObject> Arguments = MakeShared<FJsonObject>();
		Arguments->SetStringField(TEXT("tool_name"), Tool->Name);
		bool bCompleted = false;
		bool bCompletedOnGameThread = false;
		FString ResolvedName;
		ON_SCOPE_EXIT { Tool->CompleteAllDeferred(); };
		CallTool->RunAsync(RequestId, Arguments, [&](const FModelContextProtocolToolResult& Result)
		{
			bCompleted = true;
			bCompletedOnGameThread = IsInGameThread();
			ResolvedName = Result.ResolvedInnerToolName;
		});
		if (!TestEqual(TEXT("The wrapped call reached the inner tool"), Tool->DeferredCompletions.Num(), 1))
		{
			return;
		}
		IModelContextProtocolTool::FResultCallback RetainedCompletion = Tool->DeferredCompletions[0].Completion;
		Async(EAsyncExecution::ThreadPool, [&Tool]() { Tool->CompleteDeferredByOrder(0); }).Wait();
		TestFalse(TEXT("The worker result still waits for the game thread"), bCompleted);
		CallTool->CancelAsync(RequestId);
		TestFalse(TEXT("An inner call with a queued result receives no cancellation"), Tool->bCancelAsyncCalled);
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		TestTrue("The wrapped result was delivered", bCompleted);
		TestTrue("The wrapper completed on the game thread", bCompletedOnGameThread);
		TestEqual("The result retains the inner tool name", ResolvedName, Tool->Name);
		CallTool->CancelAsync(RequestId);
		TestFalse("A completed inner call receives no cancellation", Tool->bCancelAsyncCalled);
		Module.RemoveTool(Tool);
		TestTrue(TEXT("Completion releases the tool while a callback copy remains"), Tool.IsUnique());
		Async(EAsyncExecution::ThreadPool, [RetainedCompletion = MoveTemp(RetainedCompletion)]() mutable { RetainedCompletion = nullptr; }).Wait();
	});

	It("returns safely when cancellation destroys the server", [this]()
	{
		TGuardValue<float> ProgressInterval(UE::ModelContextProtocol::ProgressIntervalSeconds, 0.01f);
		const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
		TUniquePtr<FModelContextProtocolServer> Server = MakeUnique<FModelContextProtocolServer>();
		TSharedPtr<FHttpConnectionLiveness> Disconnected = MakeShared<FHttpConnectionLiveness>();
		FServerAccessor::AddInitializedSessionWithTool(*Server, TEXT("destroy-during-cancel"), Tool, FHttpResultCallback(), FHttpResultCallback(), Disconnected);
		Tool->CancelFunction = [&](const FModelContextProtocolToolRequestId&) { Server.Reset(); };
		ON_SCOPE_EXIT { Tool->CancelFunction = nullptr; };
		Disconnected.Reset();
		FServerAccessor::Tick(*Server, 0.016f);
		TestFalse("The cancellation callback destroyed the server", Server.IsValid());
		TestTrue("Cancellation reached the tool", Tool->bCancelAsyncCalled);
	});

	It("sweeps every session, not just the first", [this]()
	{
		FModelContextProtocolServer Server;

		TSharedPtr<FHttpConnectionLiveness> LivenessA = MakeShared<FHttpConnectionLiveness>();
		TSharedPtr<FHttpConnectionLiveness> LivenessB = MakeShared<FHttpConnectionLiveness>();
		const TSharedPtr<FMockModelContextProtocolTool> ToolA = MakeShared<FMockModelContextProtocolTool>();
		const TSharedPtr<FMockModelContextProtocolTool> ToolB = MakeShared<FMockModelContextProtocolTool>();
		FServerAccessor::AddInitializedSessionWithTool(Server, TEXT("sweep-session-a"), ToolA, FHttpResultCallback(), FHttpResultCallback(), LivenessA);
		FServerAccessor::AddInitializedSessionWithTool(Server, TEXT("sweep-session-b"), ToolB, FHttpResultCallback(), FHttpResultCallback(), LivenessB);

		LivenessA.Reset();
		LivenessB.Reset();

		FServerAccessor::Tick(Server, 0.016f);

		TestTrue("ToolA cancelled", ToolA->bCancelAsyncCalled);
		TestTrue("ToolB cancelled", ToolB->bCancelAsyncCalled);
	});
}

// ---------------------------------------------------------------------------
// FModelContextProtocolServerSessionTeardownTests
//
// Teardown used to drop the session without notifying any active tool, leaking whatever external state those
// tools held across RunAsync / CancelAsync.
// ---------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FModelContextProtocolServerSessionTeardownTests, "AIAssistant.ModelContextProtocol.Server.SessionTeardown", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolServerSessionTeardownTests)

void FModelContextProtocolServerSessionTeardownTests::Define()
{
	using namespace UE::ModelContextProtocol;

	It("ProcessDeleteRequest cancels every active tool and removes the session", [this]()
	{
		FModelContextProtocolServer Server;

		const TSharedPtr<FMockModelContextProtocolTool> MockTool = MakeShared<FMockModelContextProtocolTool>();
		const FString SessionId = TEXT("delete-teardown-session");
		const FModelContextProtocolToolRequestId InjectedRequestId = FServerAccessor::AddInitializedSessionWithTool(Server, SessionId, MockTool);

		TestTrue("Session present before DELETE", FServerAccessor::HasSession(Server, SessionId));
		TestFalse("CancelAsync not called before DELETE", MockTool->bCancelAsyncCalled);

		FServerAccessor::ProcessDeleteRequestForSession(Server, SessionId);

		TestTrue("CancelAsync fired on the bound tool", MockTool->bCancelAsyncCalled);
		TestTrue("CancelAsync received the injected request id", MockTool->LastCancelledRequestId == InjectedRequestId);
		TestFalse("Session removed after DELETE", FServerAccessor::HasSession(Server, SessionId));
	});

	It("Stop cancels every active tool across every session", [this]()
	{
		FModelContextProtocolServer Server;

		const TSharedPtr<FMockModelContextProtocolTool> ToolA = MakeShared<FMockModelContextProtocolTool>();
		const TSharedPtr<FMockModelContextProtocolTool> ToolB = MakeShared<FMockModelContextProtocolTool>();
		const FModelContextProtocolToolRequestId InjectedRequestIdA = FServerAccessor::AddInitializedSessionWithTool(Server, TEXT("stop-session-a"), ToolA);
		const FModelContextProtocolToolRequestId InjectedRequestIdB = FServerAccessor::AddInitializedSessionWithTool(Server, TEXT("stop-session-b"), ToolB);

		TestFalse("ToolA CancelAsync not called before Stop", ToolA->bCancelAsyncCalled);
		TestFalse("ToolB CancelAsync not called before Stop", ToolB->bCancelAsyncCalled);

		FServerAccessor::StopServer(Server);

		TestTrue("ToolA CancelAsync fired on Stop", ToolA->bCancelAsyncCalled);
		TestTrue("ToolA received the correct request id", ToolA->LastCancelledRequestId == InjectedRequestIdA);
		TestTrue("ToolB CancelAsync fired on Stop", ToolB->bCancelAsyncCalled);
		TestTrue("ToolB received the correct request id", ToolB->LastCancelledRequestId == InjectedRequestIdB);
	});

	It("Unary async cancellation writes a JSON-RPC cancellation error so the client HTTP POST unblocks", [this]()
	{
		int32 CaptureCount = 0;
		FString CapturedBody;
		FString CapturedContentType;
		EHttpServerResponseFlags CapturedFlags = EHttpServerResponseFlags::None;
		FHttpResultCallback Spy = [&](TUniquePtr<FHttpServerResponse>&& Response)
		{
			++CaptureCount;
			if (Response.IsValid())
			{
				// A bodyless terminator has an empty Body whose GetData() is null; only convert with bytes.
				if (Response->Body.Num() > 0)
				{
					CapturedBody = FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response->Body.GetData()), Response->Body.Num()));
				}
				CapturedFlags = Response->Flags;
				if (const TArray<FString>* ContentTypeValues = Response->Headers.Find(TEXT("content-type")))
				{
					if (!ContentTypeValues->IsEmpty())
					{
						CapturedContentType = (*ContentTypeValues)[0];
					}
				}
			}
		};

		FModelContextProtocolServer Server;

		const TSharedPtr<FMockModelContextProtocolTool> MockTool = MakeShared<FMockModelContextProtocolTool>();
		const FString SessionId = TEXT("unary-cancel-session");
		FServerAccessor::AddInitializedSessionWithTool(Server, SessionId, MockTool, Spy);

		FServerAccessor::ProcessDeleteRequestForSession(Server, SessionId);

		TestEqual("OnComplete invoked exactly once for the unary async cancel", CaptureCount, 1);
		TestTrue("Response body identifies as a JSON-RPC error", CapturedBody.Contains(TEXT("\"error\"")));
		TestTrue("Response body carries the InternalError code", CapturedBody.Contains(TEXT("-32603")));
		TestTrue("Response body identifies the cancellation reason", CapturedBody.Contains(TEXT("cancelled by the server")));
		TestTrue("Content-Type is application/json", CapturedContentType.Contains(TEXT("application/json")));
		TestFalse("Unary reply carries no streaming flags", EnumHasAnyFlags(CapturedFlags, EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites | EHttpServerResponseFlags::SkipHeaderWrite));
	});

	It("Streaming async cancellation writes a final SSE frame carrying the cancellation error", [this]()
	{
		int32 CaptureCount = 0;
		FString CapturedBody;
		FString CapturedContentType;
		EHttpServerResponseFlags CapturedFlags = EHttpServerResponseFlags::None;
		FHttpResultCallback Spy = [&](TUniquePtr<FHttpServerResponse>&& Response)
		{
			++CaptureCount;
			if (Response.IsValid())
			{
				// A bodyless terminator has an empty Body whose GetData() is null; only convert with bytes.
				if (Response->Body.Num() > 0)
				{
					CapturedBody = FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response->Body.GetData()), Response->Body.Num()));
				}
				CapturedFlags = Response->Flags;
				if (const TArray<FString>* ContentTypeValues = Response->Headers.Find(TEXT("content-type")))
				{
					if (!ContentTypeValues->IsEmpty())
					{
						CapturedContentType = (*ContentTypeValues)[0];
					}
				}
			}
		};

		FModelContextProtocolServer Server;

		const TSharedPtr<FMockModelContextProtocolTool> MockTool = MakeShared<FMockModelContextProtocolTool>();
		const FString SessionId = TEXT("streaming-cancel-session");
		// Bind both channels to one spy, since both reach the same client connection on a streaming call: were the
		// mutual exclusion in CancelActiveRequest regressed into two independent writes, this counts them.
		FServerAccessor::AddInitializedSessionWithTool(Server, SessionId, MockTool, Spy, Spy);

		FServerAccessor::ProcessDeleteRequestForSession(Server, SessionId);

		TestEqual("Exactly one write across both channels for the streaming async cancel", CaptureCount, 1);
		TestTrue("Final SSE frame is an event: message data frame", CapturedBody.Contains(TEXT("data:")));
		TestTrue("Final SSE frame carries the InternalError code", CapturedBody.Contains(TEXT("-32603")));
		TestTrue("Final SSE frame identifies the cancellation reason", CapturedBody.Contains(TEXT("cancelled by the server")));
		TestTrue("Content-Type is text/event-stream", CapturedContentType.Contains(TEXT("text/event-stream")));
		// No HasAdditionalWrites marks the stream's last frame, so the event-stream writer completes the body queue.
		TestTrue("Final SSE frame has MultipleWriteStream", EnumHasAnyFlags(CapturedFlags, EHttpServerResponseFlags::MultipleWriteStream));
		TestTrue("Final SSE frame has SkipHeaderWrite", EnumHasAnyFlags(CapturedFlags, EHttpServerResponseFlags::SkipHeaderWrite));
		TestFalse("Final SSE frame does not request more writes", EnumHasAnyFlags(CapturedFlags, EHttpServerResponseFlags::HasAdditionalWrites));
	});

	// A streamed call opens its body queue with the one write, so the cancellation and any stale result can only arrive as queued frames.
	const auto TestStreamedCancellation = [this](const FCapturedResponse& Open, const TCHAR* ExpectedFrameText)
	{
		if (!TestTrue("The write opens a body-queue stream", Open.StreamingBodyQueue.IsValid() && Open.StreamingBodyComplete.IsValid()))
		{
			return;
		}
		const TArray<FString> Frames = FServerAccessor::DrainStreamingBody(Open.StreamingBodyQueue);
		TestTrue("The cancellation completes the queue", Open.StreamingBodyComplete->Load());
		TestFalse("The stale result is not streamed", Frames.ContainsByPredicate([](const FString& Frame) { return Frame.Contains(TEXT("mock result")); }));
		const int32 ExpectedFrameCount = ExpectedFrameText ? 2 : 1;
		if (TestEqual("The stream carries the opening comment and only the expected cancellation frame", Frames.Num(), ExpectedFrameCount) && ExpectedFrameText)
		{
			TestTrue("The cancellation frame identifies the reason", Frames[1].Contains(ExpectedFrameText));
		}
	};

	for (const bool bStreamed : {false, true})
	{
		It(bStreamed ? TEXT("Server-initiated teardown of a synchronously-completing streamed tool writes exactly one cancellation terminator") : TEXT("Server-initiated teardown of a synchronously-completing tool writes exactly one cancellation terminator"), [this, bStreamed, TestStreamedCancellation]()
		{
			FModelContextProtocolServer Server;

			const TSharedRef<FMockModelContextProtocolTool> MockTool = MakeShared<FMockModelContextProtocolTool>();
			MockTool->bCompleteOnCancel = true;
			ON_SCOPE_EXIT { MockTool->CompleteAllDeferred(); };

			// The double-write hazard: the synchronous completion re-enters HandleToolResult (bailing, since DELETE unregisters the session first and FindSession fails) while the primitive also writes the terminator.
			const TArray<FCapturedResponse> Responses =
				FServerAccessor::RunDeferredToolCallThenCancel(Server, MockTool, /*bWithProgressToken*/bStreamed, /*bCancelViaDelete*/true, /*bAcceptsEventStream*/bStreamed);

			TestTrue("CancelAsync fired", MockTool->bCancelAsyncCalled);
			TestEqual("Exactly one write despite the tool completing inside CancelAsync", Responses.Num(), 1);
			if (Responses.Num() == 1)
			{
				if (bStreamed)
				{
					TestStreamedCancellation(Responses[0], TEXT("cancelled by the server"));
				}
				else
				{
					TestTrue("The single write identifies the cancellation reason", Responses[0].Body.Contains(TEXT("cancelled by the server")));
				}
			}
		});

		It(bStreamed ? TEXT("Client-initiated notifications/cancelled ends a streamed call without a JSON-RPC response") : TEXT("Client-initiated notifications/cancelled closes the connection without a JSON-RPC response"), [this, bStreamed, TestStreamedCancellation]()
		{
			FModelContextProtocolServer Server;

			const TSharedRef<FMockModelContextProtocolTool> MockTool = MakeShared<FMockModelContextProtocolTool>();
			MockTool->bCompleteOnCancel = true;
			ON_SCOPE_EXIT { MockTool->CompleteAllDeferred(); };

			// The same hazard on the client-cancel path, where the session stays registered so HandleToolResult bails on the removed entry instead, and the MCP spec allows only a bodyless terminator.
			const TArray<FCapturedResponse> Responses =
				FServerAccessor::RunDeferredToolCallThenCancel(Server, MockTool, /*bWithProgressToken*/bStreamed, /*bCancelViaDelete*/false, /*bAcceptsEventStream*/bStreamed);

			TestTrue("CancelAsync fired", MockTool->bCancelAsyncCalled);
			TestEqual("Exactly one transport terminator written", Responses.Num(), 1);
			if (Responses.Num() == 1)
			{
				if (bStreamed)
				{
					TestStreamedCancellation(Responses[0], nullptr);
				}
				else
				{
					// The accessor leaves Body empty when the response has no bytes, so a double-write regression's payload fails here.
					TestTrue("Terminator carries no JSON-RPC body", Responses[0].Body.IsEmpty());
				}
			}
		});
	}

	It("Rejects reissue of a cancelled request id until its tool completes, then allows it", [this]()
	{
		FModelContextProtocolServer Server;

		// No AddExpectedError here: the mid-drain rejection logs at Verbose, which the automation framework never captures.
		const TSharedRef<FMockModelContextProtocolTool> MockTool = MakeShared<FMockModelContextProtocolTool>();
		// The invocations must park in-flight so cancellation leaves the id draining and completions are driven late.
		MockTool->bDeferCompletion = true;
		ON_SCOPE_EXIT { MockTool->CompleteAllDeferred(); };

		// Reissued while draining it must be rejected, keeping CancelAsync unambiguous at the tool; reissued after the marker drains it must be accepted.
		const FReissuedRequestIdRaceResult Result =
			FServerAccessor::RunReissuedRequestIdRace(Server, MockTool, [&MockTool](int32 InvocationIndex)
			{
				MockTool->CompleteDeferredByOrder(InvocationIndex);
			});

		TestTrue("Reissue during drain is rejected with no new active entry", Result.bReissueDuringDrainRejected);
		TestTrue("Reissue after the tool completes is accepted", Result.bReissueAfterDrainAccepted);
		TestEqual("The cancelled connection is written only its terminator, not the stale late result", Result.FirstConnectionWrites, 1);
	});

	It("Does not answer a reissued request id with the cancelled invocation's result once the id is untracked", [this]()
	{
		FModelContextProtocolServer Server;

		const TSharedRef<FMockModelContextProtocolTool> MockTool = MakeShared<FMockModelContextProtocolTool>();
		MockTool->bDeferCompletion = true;
		ON_SCOPE_EXIT { MockTool->CompleteAllDeferred(); };

		// Past the cap a cancelled id goes untracked, so two invocations coexist under one id and only the serial keeps the cancelled one's result from answering the new call.
		const FUntrackedReissueStaleCompletionResult Result =
			FServerAccessor::RunUntrackedReissueStaleCompletion(Server, MockTool, [&MockTool](int32 InvocationIndex)
			{
				MockTool->CompleteDeferredByOrder(InvocationIndex);
			});

		TestTrue("An untracked cancelled id can be reissued", Result.bReissueAccepted);
		TestEqual("The cancelled invocation's late result is not written to the reissued call", Result.ReissuedWritesAfterStaleCompletion, 0);
		TestEqual("The reissued call is answered by its own completion", Result.ReissuedWritesAfterOwnCompletion, 1);
	});
}

BEGIN_DEFINE_SPEC(FModelContextProtocolServerCancellationCapacityTests, "AIAssistant.ModelContextProtocol.Server.CancellationCapacity", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolServerCancellationCapacityTests)

void FModelContextProtocolServerCancellationCapacityTests::Define()
{
	using namespace UE::ModelContextProtocol;

	It(TEXT("reserves 1024 cancelled IDs, handles overflow, and recovers capacity after completion"), [this]()
	{
		int32 CancellationCount = 0;
		int32 ReissuedResponseCount = 0;
		bool bReservedIdRejected = false;
		bool bOverflowReplacementRejected = false;
		FModelContextProtocolServer Server;
		const TSharedRef<FMockModelContextProtocolTool> MockTool = MakeShared<FMockModelContextProtocolTool>();
		MockTool->Name = TEXT("cancellation_capacity_test_tool");
		MockTool->bDeferCompletion = true;
		MockTool->CancelFunction = [&CancellationCount](const FModelContextProtocolToolRequestId&) { ++CancellationCount; };

		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		Module.AddTool(MockTool);
		ON_SCOPE_EXIT
		{
			MockTool->CompleteAllDeferred();
			Module.RemoveTool(MockTool);
		};
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("cancellation-capacity-session"));
		const auto DispatchAndDisconnect = [&](int32 RequestNumber)
		{
			TSharedPtr<FHttpConnectionLiveness> ConnectionLiveness = MakeShared<FHttpConnectionLiveness>();
			FHttpServerRequest Request;
			Request.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(ConnectionLiveness);
			FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueNumber>(RequestNumber), MockTool->GetName(), Request);
			ConnectionLiveness.Reset();
			FServerAccessor::Tick(Server, 0.0f);
		};

		for (int32 RequestNumber = 1; RequestNumber < 1024; ++RequestNumber)
		{
			DispatchAndDisconnect(RequestNumber);
		}
		TestEqual(TEXT("The table holds 1023 reservations before the boundary"), Session->RequestState.CancelledRequestsPendingCompletion.Num(), 1023);

		DispatchAndDisconnect(1024);
		const TSharedPtr<FJsonValue> LastReservedId = MakeShared<FJsonValueNumber>(1024);
		TestEqual(TEXT("The 1024th cancellation fills the table"), Session->RequestState.CancelledRequestsPendingCompletion.Num(), 1024);
		TestTrue(TEXT("The 1024th ID is reserved"), Session->RequestState.CancelledRequestsPendingCompletion.Contains(FModelContextProtocolToolRequestId(LastReservedId)));
		TestEqual(TEXT("All 1024 invocations received cancellation"), CancellationCount, 1024);

		FServerAccessor::RunToolCall(Server, Session, LastReservedId, MockTool->GetName(), FHttpServerRequest(), nullptr, [&bReservedIdRejected](TUniquePtr<FHttpServerResponse>&& Response)
		{
			bReservedIdRejected = Response.IsValid() && Response->Code == EHttpServerResponseCodes::BadRequest;
		});
		TestTrue(TEXT("Reuse of the 1024th ID is rejected before completion"), bReservedIdRejected);
		TestEqual(TEXT("The rejected call does not start another invocation"), MockTool->DeferredCompletions.Num(), 1024);

		DispatchAndDisconnect(1025);
		const TSharedPtr<FJsonValue> OverflowId = MakeShared<FJsonValueNumber>(1025);
		TestEqual(TEXT("The 1025th cancellation does not grow the table"), Session->RequestState.CancelledRequestsPendingCompletion.Num(), 1024);
		TestFalse(TEXT("The overflow ID is unreserved"), Session->RequestState.CancelledRequestsPendingCompletion.Contains(FModelContextProtocolToolRequestId(OverflowId)));
		TestEqual(TEXT("The overflow invocation still receives cancellation"), CancellationCount, 1025);
		TestEqual(TEXT("All 1025 invocations started"), MockTool->DeferredCompletions.Num(), 1025);
		TestTrue(TEXT("All cancelled requests leave the active table"), Session->RequestState.ActiveRequests.IsEmpty());

		FServerAccessor::RunToolCall(Server, Session, OverflowId, MockTool->GetName(), FHttpServerRequest(), nullptr, [&ReissuedResponseCount](TUniquePtr<FHttpServerResponse>&&) { ++ReissuedResponseCount; });
		TestEqual(TEXT("The unreserved ID starts a replacement invocation"), MockTool->DeferredCompletions.Num(), 1026);
		MockTool->CompleteDeferredByOrder(1024);
		TestEqual(TEXT("The stale overflow completion does not answer the replacement"), ReissuedResponseCount, 0);
		TestTrue(TEXT("The replacement remains active after the stale completion"), Session->RequestState.ActiveRequests.Contains(FModelContextProtocolToolRequestId(OverflowId)));
		TestEqual(TEXT("The unreserved completion leaves existing reservations intact"), Session->RequestState.CancelledRequestsPendingCompletion.Num(), 1024);
		MockTool->CompleteDeferredByOrder(1025);
		TestEqual(TEXT("The replacement receives its own result"), ReissuedResponseCount, 1);

		MockTool->CompleteDeferredByOrder(1023);
		TestEqual(TEXT("A reserved completion frees one table entry"), Session->RequestState.CancelledRequestsPendingCompletion.Num(), 1023);
		TestFalse(TEXT("Completion releases the 1024th ID"), Session->RequestState.CancelledRequestsPendingCompletion.Contains(FModelContextProtocolToolRequestId(LastReservedId)));
		DispatchAndDisconnect(1024);
		TestEqual(TEXT("The released ID starts another invocation"), MockTool->DeferredCompletions.Num(), 1027);
		TestEqual(TEXT("Cancellation uses the recovered table entry"), Session->RequestState.CancelledRequestsPendingCompletion.Num(), 1024);
		TestTrue(TEXT("The recovered entry reserves the new invocation's ID"), Session->RequestState.CancelledRequestsPendingCompletion.Contains(FModelContextProtocolToolRequestId(LastReservedId)));
		TestEqual(TEXT("The new invocation receives cancellation"), CancellationCount, 1026);

		const int32 UnreservedInvocationIndex = MockTool->DeferredCompletions.Num();
		DispatchAndDisconnect(1025);
		TestFalse(TEXT("The next overflow invocation has no reservation"), Session->RequestState.CancelledRequestsPendingCompletion.Contains(FModelContextProtocolToolRequestId(OverflowId)));
		MockTool->CompleteDeferredByOrder(0);
		TestEqual(TEXT("Completion frees space before the overflow ID is reused"), Session->RequestState.CancelledRequestsPendingCompletion.Num(), 1023);
		const int32 ReservedReplacementIndex = MockTool->DeferredCompletions.Num();
		DispatchAndDisconnect(1025);
		TestTrue(TEXT("The overflow replacement now holds a reservation"), Session->RequestState.CancelledRequestsPendingCompletion.Contains(FModelContextProtocolToolRequestId(OverflowId)));
		TestEqual(TEXT("The replacement fills the recovered slot"), Session->RequestState.CancelledRequestsPendingCompletion.Num(), 1024);
		MockTool->CompleteDeferredByOrder(UnreservedInvocationIndex);
		TestTrue(TEXT("The old overflow completion preserves the replacement reservation"), Session->RequestState.CancelledRequestsPendingCompletion.Contains(FModelContextProtocolToolRequestId(OverflowId)));
		TestEqual(TEXT("The old completion does not free the replacement slot"), Session->RequestState.CancelledRequestsPendingCompletion.Num(), 1024);
		FServerAccessor::RunToolCall(Server, Session, OverflowId, MockTool->GetName(), FHttpServerRequest(), nullptr, [&bOverflowReplacementRejected](TUniquePtr<FHttpServerResponse>&& Response)
		{
			bOverflowReplacementRejected = Response.IsValid() && Response->Code == EHttpServerResponseCodes::BadRequest;
		});
		TestTrue(TEXT("Reuse stays blocked until the reserved replacement completes"), bOverflowReplacementRejected);
		TestEqual(TEXT("The rejected reuse starts no invocation"), MockTool->DeferredCompletions.Num(), ReservedReplacementIndex + 1);
		MockTool->CompleteDeferredByOrder(ReservedReplacementIndex);
		TestFalse(TEXT("The replacement completion releases its own reservation"), Session->RequestState.CancelledRequestsPendingCompletion.Contains(FModelContextProtocolToolRequestId(OverflowId)));
		TestEqual(TEXT("The replacement completion frees its own slot"), Session->RequestState.CancelledRequestsPendingCompletion.Num(), 1023);

		MockTool->CompleteAllDeferred();
		TestTrue(TEXT("All completions drain the reservation table"), Session->RequestState.CancelledRequestsPendingCompletion.IsEmpty());
		TestTrue(TEXT("No active requests remain"), Session->RequestState.ActiveRequests.IsEmpty());
		TestEqual(TEXT("Later completions do not send another replacement response"), ReissuedResponseCount, 1);
	});
}

// ---------------------------------------------------------------------------
// FModelContextProtocolServerInitializeInstructionsTests
//
// Verifies that `initialize` joins listener, project, and user instructions into the result's `instructions` field, and omits the field when none are present.
// ---------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(FModelContextProtocolServerInitializeInstructionsTests, "AIAssistant.ModelContextProtocol.Server.InitializeInstructions", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)

	TSharedPtr<FJsonObject> RunInitializeAndGetResult()
	{
		FModelContextProtocolServer Server;
		const UE::ModelContextProtocol::FCapturedResponse Response = UE::ModelContextProtocol::FServerAccessor::RunInitializeAndCaptureResponse(Server);

		TSharedPtr<FJsonObject> Envelope;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response.Body), Envelope) || !Envelope.IsValid())
		{
			AddError(FString::Printf(TEXT("initialize response is not a JSON object: %s"), *Response.Body));
			return nullptr;
		}

		const TSharedPtr<FJsonObject>* Result = nullptr;
		if (!Envelope->TryGetObjectField(TEXT("result"), Result))
		{
			AddError(FString::Printf(TEXT("initialize response has no result: %s"), *Response.Body));
			return nullptr;
		}
		return *Result;
	}

	// The live listeners, e.g. the ToolsetRegistry adapter in LUF axis display, are moved out for each test so that it controls every instruction.
	IModelContextProtocolModule::FOnGatherInstructions LiveListeners;
	FString SavedProjectInstructions;
	FString SavedUserInstructions;

END_DEFINE_SPEC(FModelContextProtocolServerInitializeInstructionsTests)

void FModelContextProtocolServerInitializeInstructionsTests::Define()
{
	BeforeEach([this]()
	{
		LiveListeners = MoveTemp(IModelContextProtocolModule::GetChecked().OnGatherInstructions());
		UModelContextProtocolProjectSettings* ProjectSettings = GetMutableDefault<UModelContextProtocolProjectSettings>();
		SavedProjectInstructions = MoveTemp(ProjectSettings->Instructions);
		ProjectSettings->Instructions.Reset();
		UModelContextProtocolSettings* UserSettings = GetMutableDefault<UModelContextProtocolSettings>();
		SavedUserInstructions = MoveTemp(UserSettings->Instructions);
		UserSettings->Instructions.Reset();
	});

	AfterEach([this]()
	{
		IModelContextProtocolModule::GetChecked().OnGatherInstructions() = MoveTemp(LiveListeners);
		GetMutableDefault<UModelContextProtocolProjectSettings>()->Instructions = MoveTemp(SavedProjectInstructions);
		GetMutableDefault<UModelContextProtocolSettings>()->Instructions = MoveTemp(SavedUserInstructions);
	});

	It("must expose project and user instructions under AgenticWorkflows", [this]()
	{
		const UModelContextProtocolProjectSettings* ProjectSettings = GetDefault<UModelContextProtocolProjectSettings>();
		const UModelContextProtocolSettings* UserSettings = GetDefault<UModelContextProtocolSettings>();
		TestEqual("Project container", ProjectSettings->GetContainerName(), FName(TEXT("Project")));
		TestEqual("User container", UserSettings->GetContainerName(), FName(TEXT("Editor")));
		TestEqual("Project category", ProjectSettings->GetCategoryName(), FName("AgenticWorkflows"));
		TestEqual("User category", UserSettings->GetCategoryName(), FName("AgenticWorkflows"));
		TestEqual("Shared section", ProjectSettings->GetSectionName(), UserSettings->GetSectionName());
	});

	It("must append project and multiline user instructions after listener instructions", [this]()
	{
		IModelContextProtocolModule::GetChecked().OnGatherInstructions().AddLambda([](TArray<FString>& OutInstructions)
		{
			OutInstructions.Add(TEXT("Listener instruction"));
		});
		GetMutableDefault<UModelContextProtocolProjectSettings>()->Instructions = TEXT("Project instruction");
		GetMutableDefault<UModelContextProtocolSettings>()->Instructions = TEXT("User instruction\nSecond line");
		const TSharedPtr<FJsonObject> Result = RunInitializeAndGetResult();
		FString Instructions;
		if (TestTrue("Result is present", Result.IsValid()) && TestTrue("Instructions are present", Result->TryGetStringField(TEXT("instructions"), Instructions)))
		{
			TestEqual("Instruction order and line breaks", Instructions, FString(TEXT("Listener instruction\n\nProject instruction\n\nUser instruction\nSecond line")));
		}
	});

	It("must read current settings and omit cleared instructions on new connections", [this]()
	{
		UModelContextProtocolProjectSettings* ProjectSettings = GetMutableDefault<UModelContextProtocolProjectSettings>();
		UModelContextProtocolSettings* UserSettings = GetMutableDefault<UModelContextProtocolSettings>();
		const auto CheckInstructions = [this](const TCHAR* Expected)
		{
			const TSharedPtr<FJsonObject> Result = RunInitializeAndGetResult();
			FString Instructions;
			if (TestTrue("Result is present", Result.IsValid()) && TestTrue("Instructions are present", Result->TryGetStringField(TEXT("instructions"), Instructions)))
			{
				TestEqual("Current instructions", Instructions, FString(Expected));
			}
		};
		ProjectSettings->Instructions = TEXT("Project instruction");
		CheckInstructions(TEXT("Project instruction"));
		UserSettings->Instructions = TEXT("User instruction");
		CheckInstructions(TEXT("Project instruction\n\nUser instruction"));
		ProjectSettings->Instructions = TEXT("Updated project instruction");
		UserSettings->Instructions = TEXT("Updated user instruction");
		CheckInstructions(TEXT("Updated project instruction\n\nUpdated user instruction"));
		ProjectSettings->Instructions.Reset();
		CheckInstructions(TEXT("Updated user instruction"));
		UserSettings->Instructions.Reset();
		const TSharedPtr<FJsonObject> Result = RunInitializeAndGetResult();
		if (TestTrue("Result is present", Result.IsValid()))
		{
			TestFalse("Cleared instructions are absent", Result->HasField(TEXT("instructions")));
		}
	});

	It("must add the instructions of a bound listener to the initialize result", [this]()
	{
		IModelContextProtocolModule::GetChecked().OnGatherInstructions().AddLambda([](TArray<FString>& OutInstructions)
		{
			OutInstructions.Add(TEXT("Listener instruction"));
		});

		const TSharedPtr<FJsonObject> Result = RunInitializeAndGetResult();
		FString Instructions;
		if (TestTrue("Result is present", Result.IsValid()) && TestTrue("Instructions are present", Result->TryGetStringField(TEXT("instructions"), Instructions)))
		{
			TestEqual("Instructions", Instructions, FString(TEXT("Listener instruction")));
		}
	});

	It("must leave instructions unset when no listener adds any", [this]()
	{
		const TSharedPtr<FJsonObject> Result = RunInitializeAndGetResult();
		if (TestTrue("Result is present", Result.IsValid()))
		{
			TestFalse("Instructions are present", Result->HasField(TEXT("instructions")));
		}
	});
}


BEGIN_DEFINE_SPEC(FModelContextProtocolServerInitializeServerInfoTests, "AIAssistant.ModelContextProtocol.Server.InitializeServerInfo", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolServerInitializeServerInfoTests)

void FModelContextProtocolServerInitializeServerInfoTests::Define()
{
	using namespace UE::ModelContextProtocol;

	for (const EProtocolVersion Version : {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25})
	{
		It(FString::Printf(TEXT("returns server name and version for %s"), ToString(Version)), [this, Version]()
		{
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const EProtocolVersion PreviousMaximumProtocolVersion = Settings->MaximumProtocolVersion;
			ON_SCOPE_EXIT { Settings->MaximumProtocolVersion = PreviousMaximumProtocolVersion; };
			Settings->MaximumProtocolVersion = DefaultMaximumProtocolVersion;
			TUniquePtr<FHttpServerResponse> Response;
			FModelContextProtocolServer Server;
			const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
			Params->SetStringField(TEXT("protocolVersion"), ToString(Version));
			Params->SetObjectField(TEXT("capabilities"), MakeShared<FJsonObject>());
			const TSharedRef<FJsonObject> ClientInfo = MakeShared<FJsonObject>();
			ClientInfo->SetStringField(TEXT("name"), TEXT("server-info-test"));
			ClientInfo->SetStringField(TEXT("version"), TEXT("1"));
			Params->SetObjectField(TEXT("clientInfo"), ClientInfo);
			FServerAccessor::ProcessJsonRpcCall(Server, FHttpServerRequest(), MakeShared<FJsonValueNumber>(1), TEXT("initialize"), Params, TOptional<EProtocolVersion>(), [&Response](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); });
			if (!TestTrue("Initialization returns a response", Response.IsValid())) { return; }
			const FString Body = FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response->Body.GetData()), Response->Body.Num()));
			TSharedPtr<FJsonObject> Envelope;
			if (!TestTrue("The response parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Envelope)) || !TestTrue("The envelope exists", Envelope.IsValid())) { return; }
			const TSharedPtr<FJsonObject>* Result = nullptr;
			if (!TestTrue("Initialization succeeds", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
			TestEqual("The requested version is negotiated", (*Result)->GetStringField(TEXT("protocolVersion")), FString(ToString(Version)));
			const TSharedPtr<FJsonObject>* ServerInfo = nullptr;
			if (!TestTrue("Server information is present", (*Result)->TryGetObjectField(TEXT("serverInfo"), ServerInfo))) { return; }
			FString Name;
			if (TestTrue("The server name is present", (*ServerInfo)->TryGetStringField(TEXT("name"), Name))) { TestEqual("The server name matches modern metadata", Name, FString(DefaultServerName)); }
			FString EngineVersion;
			if (TestTrue("The server version is present", (*ServerInfo)->TryGetStringField(TEXT("version"), EngineVersion))) { TestFalse("The server version is not empty", EngineVersion.IsEmpty()); TestEqual("The server version matches modern metadata", EngineVersion, FEngineVersion::Current().ToString(EVersionComponent::Changelist)); }
		});
	}
}


BEGIN_DEFINE_SPEC(FModelContextProtocolServerPreflightHeaderTests, "AIAssistant.ModelContextProtocol.Server.PreflightHeaders", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolServerPreflightHeaderTests)

void FModelContextProtocolServerPreflightHeaderTests::Define()
{
	using namespace UE::ModelContextProtocol;

	It("allows valid requested parameter headers", [this]()
	{
		FHttpServerRequest Request;
		Request.Headers.Add(TEXT("Origin"), {TEXT("http://localhost:3000")});
		Request.Headers.Add(TEXT("Access-Control-Request-Method"), {TEXT("POST")});
		Request.Headers.Add(TEXT("Access-Control-Request-Headers"), {TEXT("content-type, Mcp-Param-Region"), TEXT("MCP-PARAM-Count, mcp-param-region, Mcp-Param-Count, Mcp-Param-Bad Header")});
		TUniquePtr<FHttpServerResponse> Response;
		FModelContextProtocolServer Server;
		TestTrue("The preflight request is handled", FServerAccessor::ProcessOptionsRequest(Server, Request, [&Response](TUniquePtr<FHttpServerResponse>&& InResponse) { Response = MoveTemp(InResponse); }));
		if (!TestTrue("The preflight has a response", Response.IsValid())) { return; }
		const TArray<FString>* AllowedHeaderValues = Response->Headers.Find(TEXT("Access-Control-Allow-Headers"));
		if (!TestNotNull("The response has allowed headers", AllowedHeaderValues)) { return; }
		if (!TestEqual("The response has one allowed-header value", AllowedHeaderValues->Num(), 1)) { return; }
		TestTrue("The response allows the first parameter header", (*AllowedHeaderValues)[0].Contains(TEXT("Mcp-Param-Region"), ESearchCase::CaseSensitive));
		TestTrue("The response allows the second parameter header", (*AllowedHeaderValues)[0].Contains(TEXT("MCP-PARAM-Count"), ESearchCase::CaseSensitive));
		TestEqual("The response includes each parameter header once", (*AllowedHeaderValues)[0], TEXT("Content-Type, Accept, Mcp-Session-Id, Mcp-Protocol-Version, Mcp-Method, Mcp-Name, Mcp-Param-Region, MCP-PARAM-Count"));
		TestFalse("The response rejects an invalid parameter header", (*AllowedHeaderValues)[0].Contains(TEXT("Mcp-Param-Bad Header"), ESearchCase::CaseSensitive));
	});
}

#if !NO_LOGGING

BEGIN_DEFINE_SPEC(FModelContextProtocolDiagnosticLoggingTests, "AIAssistant.ModelContextProtocol.Server.DiagnosticLogging", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolDiagnosticLoggingTests)

void FModelContextProtocolDiagnosticLoggingTests::Define()
{
	using namespace UE::ModelContextProtocol;

	for (const bool bDirect : {false, true})
	{
		It(FString::Printf(TEXT("returns bodyless 404 for stale sessions through %s dispatch"), bDirect ? TEXT("direct") : TEXT("POST")), [this, bDirect]()
		{
			FModelContextProtocolServer Server;
			FHttpServerRequest Request;
			Request.Verb = EHttpServerRequestVerbs::VERB_POST;
			Request.Headers.Add(TEXT("Mcp-Session-Id"), {TEXT("stale-session")});
			Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2025-11-25")});
			const FString Body = TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"stale-session\",\"method\":\"tools/list\",\"params\":{}}");
			const FTCHARToUTF8 EncodedBody(*Body);
			Request.Body.Append(reinterpret_cast<const uint8*>(EncodedBody.Get()), EncodedBody.Length());
			TUniquePtr<FHttpServerResponse> Response;
			int32 ResponseCount = 0;
			const FHttpResultCallback OnComplete = [&Response, &ResponseCount](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); ++ResponseCount; };
			const bool bHandled = bDirect ? FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("stale-session")), TEXT("tools/list"), MakeShared<FJsonObject>(), TOptional<EProtocolVersion>(), OnComplete) : FServerAccessor::ProcessPostRequest(Server, Request, OnComplete);
			TestTrue(TEXT("stale-session request is handled"), bHandled);
			TestEqual(TEXT("stale-session request writes once"), ResponseCount, 1);
			if (!TestTrue(TEXT("stale-session response exists"), Response.IsValid())) { return; }
			TestEqual(TEXT("stale session returns HTTP 404"), Response->Code, EHttpServerResponseCodes::NotFound);
			TestTrue(TEXT("stale-session response has no body"), Response->Body.IsEmpty());
		});
	}

	It("escapes method controls in logs but preserves the response", [this]()
	{
		FString Method = TEXT("unknown");
		Method.AppendChar(TEXT('\r'));
		Method.AppendChar(TEXT('\n'));
		Method += TEXT("method");
		const FString ErrorMessage = FString::Printf(TEXT("Call to unknown method \"%s\""), *Method);
		TUniquePtr<FHttpServerResponse> Response;
		FStringOutputDevice LogOutput;
		{
			FLogScopedVerbosityOverride VerbosityOverride(&LogModelContextProtocol, ELogVerbosity::VeryVerbose);
			GLog->AddOutputDevice(&LogOutput);
			ON_SCOPE_EXIT { GLog->RemoveOutputDevice(&LogOutput); };
			FModelContextProtocolServer Server;
			FServerAccessor::ProcessJsonRpcCall(Server, FHttpServerRequest(), MakeShared<FJsonValueString>(TEXT("diagnostic-method")), Method, MakeShared<FJsonObject>(), TOptional<EProtocolVersion>(), [&Response](TUniquePtr<FHttpServerResponse>&& InResponse) { Response = MoveTemp(InResponse); });
			GLog->FlushThreadedLogs();
		}
		TestTrue("The log escapes both line breaks", LogOutput.Contains(TEXT("Call to unknown method \"unknown\\u000D\\u000Amethod\"")));
		if (!TestTrue("The request has a response", Response.IsValid())) { return; }
		FString Body(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response->Body.GetData()), Response->Body.Num()));
		TSharedPtr<FJsonObject> Envelope;
		if (!TestTrue("The response is JSON", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Envelope)) || !Envelope.IsValid()) { return; }
		const TSharedPtr<FJsonObject>* Error = nullptr;
		if (!TestTrue("The response has an error", Envelope->TryGetObjectField(TEXT("error"), Error)) || Error == nullptr || !Error->IsValid()) { return; }
		TestEqual("The response keeps the original message", (*Error)->GetStringField(TEXT("message")), ErrorMessage);
	});

	It("escapes tool controls in logs", [this]()
	{
		FString ToolName = TEXT("unknown");
		ToolName.AppendChar(TEXT('\t'));
		ToolName += TEXT("tool");
		FStringOutputDevice LogOutput;
		AddExpectedError(TEXT("Unknown tool"), EAutomationExpectedErrorFlags::Contains, 1);
		{
			FLogScopedVerbosityOverride VerbosityOverride(&LogModelContextProtocol, ELogVerbosity::VeryVerbose);
			GLog->AddOutputDevice(&LogOutput);
			ON_SCOPE_EXIT { GLog->RemoveOutputDevice(&LogOutput); };
			FModelContextProtocolServer Server;
			FServerAccessor::RunToolCall(Server, nullptr, MakeShared<FJsonValueString>(TEXT("diagnostic-tool")), ToolName, FHttpServerRequest());
			GLog->FlushThreadedLogs();
		}
		TestTrue("The log escapes the tab", LogOutput.Contains(TEXT("Unknown tool: unknown\\u0009tool")));
	});

	It("rejects resource controls before logging the value", [this]()
	{
		FString ResourceUri = TEXT("test:");
		ResourceUri.AppendChar(TCHAR(0x001F));
		ResourceUri += TEXT("resource");
		FStringOutputDevice LogOutput;
		TUniquePtr<FHttpServerResponse> Response;
		{
			FLogScopedVerbosityOverride VerbosityOverride(&LogModelContextProtocol, ELogVerbosity::VeryVerbose);
			GLog->AddOutputDevice(&LogOutput);
			ON_SCOPE_EXIT { GLog->RemoveOutputDevice(&LogOutput); };
			FModelContextProtocolServer Server;
			const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("diagnostic-resource"));
			FHttpServerRequest Request;
			Request.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID});
			const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
			Params->SetStringField(TEXT("uri"), ResourceUri);
			FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("diagnostic-resource")), TEXT("resources/read"), Params, TOptional<EProtocolVersion>(), [&Response](TUniquePtr<FHttpServerResponse>&& InResponse) { Response = MoveTemp(InResponse); });
			GLog->FlushThreadedLogs();
		}
		TestTrue("The log records the rejection", LogOutput.Contains(TEXT("Expected a valid uri param for call to resources/read")));
		TestFalse("The log omits the raw invalid resource value", LogOutput.Contains(ResourceUri));
		TestFalse("The log omits the invalid resource value", LogOutput.Contains(TEXT("test:\\u001Fresource")));
		if (TestTrue("The request has a response", Response.IsValid()))
		{
			TestEqual("The invalid resource returns 400", Response->Code, EHttpServerResponseCodes::BadRequest);
		}
	});

	It("escapes Origin controls in logs", [this]()
	{
		AddExpectedError(TEXT("Rejected request with disallowed Origin"), EAutomationExpectedErrorFlags::Contains, 1);
		FString Origin = TEXT("http://evil.example.com");
		Origin.AppendChar(TEXT('\r'));
		Origin += TEXT("injected");
		TUniquePtr<FHttpServerResponse> Response;
		FStringOutputDevice LogOutput;
		{
			FLogScopedVerbosityOverride VerbosityOverride(&LogModelContextProtocol, ELogVerbosity::VeryVerbose);
			GLog->AddOutputDevice(&LogOutput);
			ON_SCOPE_EXIT { GLog->RemoveOutputDevice(&LogOutput); };
			FHttpServerRequest Request;
			Request.Headers.Add(TEXT("Origin"), {Origin});
			FModelContextProtocolServer Server;
			FServerAccessor::ProcessPostRequest(Server, Request, [&Response](TUniquePtr<FHttpServerResponse>&& InResponse) { Response = MoveTemp(InResponse); });
			GLog->FlushThreadedLogs();
		}
		TestTrue("The log escapes the carriage return", LogOutput.Contains(TEXT("http://evil.example.com\\u000Dinjected")));
		if (TestTrue("The request has a response", Response.IsValid()))
		{
			TestEqual("The request remains forbidden", Response->Code, EHttpServerResponseCodes::Forbidden);
		}
	});

	It("escapes request identifier and session controls in disconnect logs", [this]()
	{
		FString SessionId = TEXT("diagnostic");
		SessionId.AppendChar(TEXT('\n'));
		SessionId += TEXT("session");
		FStringOutputDevice LogOutput;
		{
			FLogScopedVerbosityOverride VerbosityOverride(&LogModelContextProtocol, ELogVerbosity::VeryVerbose);
			GLog->AddOutputDevice(&LogOutput);
			ON_SCOPE_EXIT { GLog->RemoveOutputDevice(&LogOutput); };
			FModelContextProtocolServer Server;
			const TSharedPtr<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
			TSharedPtr<FHttpConnectionLiveness> ConnectionLiveness = MakeShared<FHttpConnectionLiveness>();
			FServerAccessor::AddInitializedSessionWithTool(Server, SessionId, Tool, FHttpResultCallback(), FHttpResultCallback(), ConnectionLiveness);
			ConnectionLiveness.Reset();
			FServerAccessor::Tick(Server, 0.016f);
			GLog->FlushThreadedLogs();
		}
		TestTrue("The log escapes the request identifier", LogOutput.Contains(TEXT("request 'test-request-diagnostic\\u000Asession'")));
		TestTrue("The log escapes the session identifier", LogOutput.Contains(TEXT("session 'diagnostic\\u000Asession'")));
	});
}

#endif

namespace
{
	// A raw HTTP/1.1 client on a loopback socket; Received accumulates every byte read so far.
	struct FLoopbackHttpClient
	{
		FUniqueSocket Socket;
		FString Received;

		bool Connect(ISocketSubsystem& SocketSubsystem, uint32 Port)
		{
			Socket = SocketSubsystem.CreateUniqueSocket(NAME_Stream, TEXT("McpModalLoopTestClient"));
			if (!Socket)
			{
				return false;
			}
			const TSharedRef<FInternetAddr> Address = SocketSubsystem.CreateInternetAddr();
			Address->SetLoopbackAddress();
			Address->SetPort(Port);
			return Socket->Connect(*Address) && Socket->SetNonBlocking(true);
		}

		bool Send(const TCHAR* Verb, const TCHAR* Path, const FString& SessionId, const FString& Body, const FString& AdditionalHeaders = FString())
		{
			const FTCHARToUTF8 BodyUtf8(*Body);
			const FString SessionHeader = SessionId.IsEmpty() ? FString() : FString::Printf(TEXT("Mcp-Session-Id: %s\r\n"), *SessionId);
			const FString Request = FString::Printf(TEXT("%s %s HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\n%s%sContent-Length: %d\r\n\r\n%s"), Verb, Path, *SessionHeader, *AdditionalHeaders, BodyUtf8.Length(), *Body);
			const FTCHARToUTF8 RequestUtf8(*Request);
			int32 BytesSent = 0;
			return Socket->Send(reinterpret_cast<const uint8*>(RequestUtf8.Get()), RequestUtf8.Length(), BytesSent) && BytesSent == RequestUtf8.Length();
		}

		void Receive()
		{
			uint32 PendingBytes = 0;
			while (Socket && Socket->HasPendingData(PendingBytes) && PendingBytes > 0)
			{
				TArray<uint8> Buffer;
				Buffer.SetNumUninitialized(PendingBytes);
				int32 BytesRead = 0;
				if (!Socket->Recv(Buffer.GetData(), Buffer.Num(), BytesRead) || BytesRead <= 0)
				{
					return;
				}
				Received += FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Buffer.GetData()), BytesRead));
			}
		}
	};

	// Pumps until IsComplete holds or the timeout passes, then reports IsComplete.
	bool PumpUntil(TFunctionRef<void()> Pump, TFunctionRef<bool()> IsComplete, double TimeoutSeconds = 5.0)
	{
		const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		while (!IsComplete() && FPlatformTime::Seconds() < Deadline)
		{
			Pump();
			FPlatformProcess::Sleep(0.001f);
		}
		return IsComplete();
	}

	FString MakeToolCallBody(const FString& ToolName)
	{
		return FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"arguments\":{}}}"), *ToolName);
	}

	/** How one JSON-RPC method must behave while a modal dialog is open. */
	struct FModalLoopMethodCase
	{
		const TCHAR* Method;
		/** The params object as JSON text, or empty for none. */
		const TCHAR* Params;
		bool bIsNotification;
		bool bIsServedDuringModalLoop;
	};

	// Every JSON-RPC method the server dispatches; a new method needs a row here.
	const FModalLoopMethodCase ModalLoopMethodCases[] = {
		{TEXT("ping"), TEXT(""), false, true},
		{TEXT("initialize"), TEXT("{\"protocolVersion\":\"2025-06-18\",\"capabilities\":{},\"clientInfo\":{\"name\":\"ModalLoopTest\",\"version\":\"1.0\"}}"), false, true},
		{TEXT("notifications/initialized"), TEXT(""), true, true},
		{TEXT("notifications/cancelled"), TEXT("{\"requestId\":99}"), true, true},
		{TEXT("notifications/roots/list_changed"), TEXT(""), true, true},
		{TEXT("tools/list"), TEXT(""), false, true},
		{TEXT("tools/call"), TEXT("{\"name\":\"modal_loop_tool\",\"arguments\":{}}"), false, false},
		{TEXT("resources/list"), TEXT(""), false, false},
		{TEXT("resources/read"), TEXT("{\"uri\":\"test://modal-loop\"}"), false, false},
	};

	FString MakeJsonRpcBody(const FModalLoopMethodCase& Case)
	{
		const FString IdField = Case.bIsNotification ? FString() : FString(TEXT("\"id\":1,"));
		const FString ParamsField = FCString::Strlen(Case.Params) > 0 ? FString::Printf(TEXT(",\"params\":%s"), Case.Params) : FString();
		return FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",%s\"method\":\"%s\"%s}"), *IdField, Case.Method, *ParamsField);
	}

	/** Parses the JSON body of a single, non-chunked HTTP response, or returns null if it has not fully arrived. */
	static TSharedPtr<FJsonObject> ParseResponseBody(const FString& Received)
	{
		TSharedPtr<FJsonObject> Body;
		const int32 HeaderEnd = Received.Find(TEXT("\r\n\r\n"));
		if (HeaderEnd != INDEX_NONE)
		{
			const FString BodyText = Received.Mid(HeaderEnd + 4);
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(BodyText), Body);
		}
		return Body;
	}
}

BEGIN_DEFINE_SPEC(FModelContextProtocolServerListenerStateTests, "AIAssistant.ModelContextProtocol.Server.ListenerState", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	static constexpr uint32 GlobalRestartPort = 15883;
	static constexpr uint32 SelectiveStartPort = 15889;
	static constexpr uint32 OtherListenerPort = 15887;
	static constexpr uint32 SharedListenerPort = 15888;
END_DEFINE_SPEC(FModelContextProtocolServerListenerStateTests)

void FModelContextProtocolServerListenerStateTests::Define()
{
	const TFunction<void()> GlobalListenerRegression = [this]()
	{
		AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, 1);
		FHttpServerModule& Module = FHttpServerModule::Get();
		ON_SCOPE_EXIT { Module.StartAllListeners(); Module.StopListener(GlobalRestartPort); };
		FModelContextProtocolServer Server;
		Server.Start(GlobalRestartPort, TEXT("/mcp-listener-state"));
		if (!TestTrue("The MCP listener starts", Server.IsRunning()))
		{
			return;
		}
		const FString Url = Server.GetUrl();
		TestFalse("The active endpoint has a URL", Url.IsEmpty());
		Module.StopAllListeners();
		TestFalse("MCP detects shutdown before another tick", Server.IsRunning());
		TestTrue("The stopped endpoint has no URL", Server.GetUrl().IsEmpty());
		Module.StartAllListeners();
		TestTrue("MCP detects the restored listener before another tick", Server.IsRunning());
		TestEqual("The restored endpoint has its original URL", Server.GetUrl(), Url);
		ISocketSubsystem* const SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		if (!TestNotNull("The socket subsystem is available", SocketSubsystem))
		{
			return;
		}
		FLoopbackHttpClient Client;
		if (!TestTrue("The client connects after recovery", Client.Connect(*SocketSubsystem, GlobalRestartPort)) || !TestTrue("The request is sent after recovery", Client.Send(TEXT("OPTIONS"), TEXT("/mcp-listener-state"), FString(), FString())))
		{
			return;
		}
		TestTrue("The original MCP route serves requests after recovery", PumpUntil([&Module]() { Module.Tick(0.001f); }, [&Client]() { Client.Receive(); return Client.Received.StartsWith(TEXT("HTTP/1.1 200")); }));
		Server.Stop();
		TestFalse("MCP stop removes its routes", Server.IsRunning());
		TestTrue("MCP stop removes its URL", Server.GetUrl().IsEmpty());
	};
	if (FParse::Param(FCommandLine::Get(), TEXT("AllowGlobalHttpListenerTests")))
	{
		It("reports listener shutdown and recovery without replacing its routes", GlobalListenerRegression);
	}

	It("starts only its own listener and detects per-port stop and recovery", [this]()
	{
		AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, 1);
		FHttpServerModule& Module = FHttpServerModule::Get();
		const TSharedPtr<IHttpRouter> OtherRouter = Module.StartListener(OtherListenerPort);
		if (!TestTrue("The unrelated router is available", OtherRouter.IsValid()))
		{
			return;
		}
		Module.StopListener(OtherListenerPort);
		ON_SCOPE_EXIT { Module.StopListener(SelectiveStartPort); Module.StopListener(OtherListenerPort); };
		FModelContextProtocolServer Server;
		Server.Start(SelectiveStartPort, TEXT("/mcp-selective-start"));
		if (!TestTrue("The MCP listener starts", Server.IsRunning()))
		{
			return;
		}
		TestFalse("MCP start leaves the unrelated listener stopped", Module.IsListening(OtherListenerPort, OtherRouter));
		Module.StopListener(SelectiveStartPort);
		TestFalse("MCP detects per-port stop immediately", Server.IsRunning());
		TestTrue("The stopped endpoint has no URL", Server.GetUrl().IsEmpty());
		Module.StartListener(SelectiveStartPort);
		TestTrue("MCP detects per-port recovery immediately", Server.IsRunning());
		TestFalse("Per-port recovery leaves the unrelated listener stopped", Module.IsListening(OtherListenerPort, OtherRouter));
	});

	It("pairs route and ticker setup with cleanup while preserving shared routes", [this]()
	{
		AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, 2);
		FHttpServerModule& Module = FHttpServerModule::Get();
		ON_SCOPE_EXIT { Module.StopListener(SharedListenerPort); };
		FModelContextProtocolServer Server;
		Server.Start(SharedListenerPort, TEXT("/mcp-lifecycle"));
		if (!TestTrue("The MCP listener starts", Server.IsRunning()))
		{
			return;
		}
		TestTrue("MCP start adds its ticker", UE::ModelContextProtocol::FServerAccessor::IsTicking(Server));
		const TSharedPtr<IHttpRouter> Router = Module.GetHttpRouter(Server.GetPort(), true);
		if (!TestTrue("The shared router is available", Router.IsValid()))
		{
			return;
		}
		const FHttpRouteHandle SharedRoute = Router->BindRoute(FHttpPath(TEXT("/shared-route")), EHttpServerRequestVerbs::VERB_GET, FHttpRequestHandler::CreateLambda([](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
		{
			OnComplete(FHttpServerResponse::Create(FString(TEXT("shared")), TEXT("text/plain")));
			return true;
		}));
		if (!TestTrue("The shared route binds", SharedRoute.IsValid()))
		{
			return;
		}
		ON_SCOPE_EXIT { Router->UnbindRoute(SharedRoute); };
		Server.Stop();
		Server.Stop();
		TestFalse("Repeated MCP stop leaves no active server", Server.IsRunning());
		TestFalse("MCP stop removes its ticker", UE::ModelContextProtocol::FServerAccessor::IsTicking(Server));
		const TSharedRef<FHttpServerRequest> Request = MakeShared<FHttpServerRequest>();
		Request->RelativePath = FHttpPath(TEXT("/mcp-lifecycle"));
		const FHttpResultCallback IgnoreResponse = [](TUniquePtr<FHttpServerResponse> Response) {};
		for (const EHttpServerRequestVerbs Verb : { EHttpServerRequestVerbs::VERB_POST, EHttpServerRequestVerbs::VERB_GET, EHttpServerRequestVerbs::VERB_DELETE, EHttpServerRequestVerbs::VERB_OPTIONS })
		{
			Request->Verb = Verb;
			TestFalse("MCP stop removes each MCP route", Router->Query(Request, IgnoreResponse));
		}
		Request->RelativePath = FHttpPath(TEXT("/shared-route"));
		Request->Verb = EHttpServerRequestVerbs::VERB_GET;
		bool bSharedResponseReceived = false;
		TestTrue("The shared route remains available", Router->Query(Request, [&bSharedResponseReceived](TUniquePtr<FHttpServerResponse> Response) { bSharedResponseReceived = Response.IsValid(); }));
		TestTrue("The shared route completes its response", bSharedResponseReceived);
		ISocketSubsystem* const SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		if (!TestNotNull("The socket subsystem is available", SocketSubsystem))
		{
			return;
		}
		FLoopbackHttpClient SharedClient;
		if (!TestTrue("The client connects after MCP stop", SharedClient.Connect(*SocketSubsystem, SharedListenerPort)) || !TestTrue("The shared request is sent after MCP stop", SharedClient.Send(TEXT("GET"), TEXT("/shared-route"), FString(), FString())))
		{
			return;
		}
		TestTrue("The shared listener serves its route after MCP stop", PumpUntil([&Module]() { Module.Tick(0.001f); }, [&SharedClient]() { SharedClient.Receive(); return SharedClient.Received.StartsWith(TEXT("HTTP/1.1 200")) && SharedClient.Received.Contains(TEXT("shared")); }));
		Server.Start(SharedListenerPort, TEXT("/mcp-lifecycle"));
		TestTrue("MCP starts again after route cleanup", Server.IsRunning());
		TestTrue("MCP start restores its ticker", UE::ModelContextProtocol::FServerAccessor::IsTicking(Server));
		Server.Stop();
		TestFalse("The final MCP stop removes its ticker", UE::ModelContextProtocol::FServerAccessor::IsTicking(Server));
	});
}

BEGIN_DEFINE_SPEC(FModelContextProtocolServerModalLoopTests, "AIAssistant.ModelContextProtocol.Server.ModalLoop", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	static constexpr uint32 TestPort = 15884;
	static constexpr uint32 OtherListenerPort = 15885;
	static constexpr const TCHAR* TestUrlPath = TEXT("/mcp-modal-loop-test");

	ISocketSubsystem* SocketSubsystem = nullptr;
	TSharedPtr<FMockModelContextProtocolTool> Tool;
	TSharedPtr<FMockModelContextProtocolResourceProvider> ResourceProvider;
	TUniquePtr<FModelContextProtocolServer> Server;

	void PumpModalLoop()
	{
		Server->TickDuringModalLoop(0.001f);
	}

	void PumpOrdinaryTick()
	{
		FHttpServerModule::Get().Tick(0.001f);
		UE::ModelContextProtocol::FServerAccessor::Tick(*Server, 0.001f);
	}

	void TestExecutionBlockedToolError(const FString& Received, int32 ExpectedRequestId, const FString* ExpectedSessionId)
	{
		TestTrue("A refused tools/call gets HTTP 200", Received.StartsWith(TEXT("HTTP/1.1 200")));
		TestFalse("A refused tools/call is not streamed", Received.Contains(TEXT("text/event-stream")));

		const TSharedPtr<FJsonObject> Body = ParseResponseBody(Received);
		if (!TestTrue("A refused tools/call has a JSON body", Body.IsValid()))
		{
			return;
		}
		TestFalse("A refused tools/call is not a JSON-RPC error", Body->HasField(TEXT("error")));
		int32 ResponseRequestId = 0;
		TestTrue("The refusal answers the request id", Body->TryGetNumberField(TEXT("id"), ResponseRequestId) && ResponseRequestId == ExpectedRequestId);

		const TSharedPtr<FJsonObject>* Result = nullptr;
		if (!TestTrue("A refused tools/call has a result", Body->TryGetObjectField(TEXT("result"), Result) && Result) || !Result)
		{
			return;
		}
		bool bIsError = false;
		TestTrue("The result is a tool error", (*Result)->TryGetBoolField(TEXT("isError"), bIsError) && bIsError);

		const TArray<TSharedPtr<FJsonValue>>* Content = nullptr;
		FString ContentType;
		FString ContentText;
		const bool bHasOneTextItem = (*Result)->TryGetArrayField(TEXT("content"), Content) && Content && Content->Num() == 1
			&& (*Content)[0].IsValid() && (*Content)[0]->Type == EJson::Object
			&& (*Content)[0]->AsObject()->TryGetStringField(TEXT("type"), ContentType) && ContentType == TEXT("text")
			&& (*Content)[0]->AsObject()->TryGetStringField(TEXT("text"), ContentText);
		TestTrue("The result has one text item", bHasOneTextItem);
		TestTrue("The text says the call did not run, made no changes, and must wait for the dialog to close",
			ContentText.StartsWith(TEXT("Not run:")) && ContentText.Contains(TEXT("This call made no changes"))
			&& ContentText.Contains(TEXT("The dialog must close before this call can run")));

		if (ExpectedSessionId)
		{
			TestTrue("A refused tools/call returns the session id", Received.Contains(FString::Printf(TEXT("Mcp-Session-Id: %s\r\n"), **ExpectedSessionId)));
		}
	}

	// Leaves a tool call parked in flight on Client, dispatched by an ordinary tick as it would be before the modal opened.
	bool StartToolCall(FLoopbackHttpClient& Client, const FString& SessionId)
	{
		return TestTrue("The tool-call client connected", Client.Connect(*SocketSubsystem, TestPort))
			&& TestTrue("The tool-call request was sent", Client.Send(TEXT("POST"), TestUrlPath, SessionId, MakeToolCallBody(Tool->Name)))
			&& TestTrue("An ordinary tick dispatched the tool call", PumpUntil([this]()
			{
				PumpOrdinaryTick();
			}, [this]()
			{
				return Tool->bRunAsyncCalled;
			}));
	}
	TSharedPtr<FJsonObject> ExchangeModern(const FString& Method, const TSharedRef<FJsonObject>& Parameters, bool bDuringModalLoop, bool bDeclaresTasks = true)
	{
		auto Metadata = MakeShared<FJsonObject>();
		Metadata->SetStringField(TEXT("io.modelcontextprotocol/protocolVersion"), TEXT("2026-07-28"));
		auto Extensions = MakeShared<FJsonObject>();
		if (bDeclaresTasks) { Extensions->SetObjectField(TEXT("io.modelcontextprotocol/tasks"), MakeShared<FJsonObject>()); }
		auto Capabilities = MakeShared<FJsonObject>();
		Capabilities->SetObjectField(TEXT("extensions"), Extensions);
		Metadata->SetObjectField(TEXT("io.modelcontextprotocol/clientCapabilities"), Capabilities);
		Parameters->SetObjectField(TEXT("_meta"), Metadata);
		auto Request = MakeShared<FJsonObject>();
		Request->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
		Request->SetNumberField(TEXT("id"), 901);
		Request->SetStringField(TEXT("method"), Method);
		Request->SetObjectField(TEXT("params"), Parameters);
		FString Body;
		FJsonSerializer::Serialize(Request, TJsonWriterFactory<>::Create(&Body));
		FString Headers = FString::Printf(TEXT("Mcp-Protocol-Version: 2026-07-28\r\nMcp-Method: %s\r\n"), *Method);
		if (Method == TEXT("tools/call")) { Headers += FString::Printf(TEXT("Mcp-Name: %s\r\n"), *Tool->Name); }
		if (Method == TEXT("resources/read")) { Headers += FString::Printf(TEXT("Mcp-Name: %s\r\n"), *Parameters->GetStringField(TEXT("uri"))); }
		if (Method.StartsWith(TEXT("tasks/"))) { Headers += FString::Printf(TEXT("Mcp-Name: %s\r\n"), *Parameters->GetStringField(TEXT("taskId"))); }
		FLoopbackHttpClient Client;
		if (!TestTrue(TEXT("The modern client connects"), Client.Connect(*SocketSubsystem, TestPort)) || !TestTrue(TEXT("The modern request is sent"), Client.Send(TEXT("POST"), TestUrlPath, FString(), Body, Headers)))
		{
			return nullptr;
		}
		TestTrue(TEXT("The modern response arrives"), PumpUntil([this, bDuringModalLoop]()
		{
			if (bDuringModalLoop) { PumpModalLoop(); }
			else { FHttpServerModule::Get().Tick(0.001f); }
		}, [&Client]()
		{
			Client.Receive();
			return ParseResponseBody(Client.Received).IsValid();
		}));
		return ParseResponseBody(Client.Received);
	}

	// Sends a tools/call without a session that the server streams: it accepts an event stream and carries a progress token.
	bool SendSessionlessStreamedToolCall(FLoopbackHttpClient& Client)
	{
		const FString Body = FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"arguments\":{},\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{},\"progressToken\":\"sessionless-progress\"}}}"), *Tool->Name);
		const FString Headers = FString::Printf(TEXT("Accept: application/json, text/event-stream\r\nMcp-Protocol-Version: 2026-07-28\r\nMcp-Method: tools/call\r\nMcp-Name: %s\r\n"), *Tool->Name);
		return TestTrue("The tool-call client connected", Client.Connect(*SocketSubsystem, TestPort))
			&& TestTrue("The tool-call request was sent", Client.Send(TEXT("POST"), TestUrlPath, FString(), Body, Headers));
	}
END_DEFINE_SPEC(FModelContextProtocolServerModalLoopTests)

void FModelContextProtocolServerModalLoopTests::Define()
{
	using namespace UE::ModelContextProtocol;

	BeforeEach([this]()
	{
		SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		TestNotNull("The socket subsystem is available", SocketSubsystem);

		Tool = MakeShared<FMockModelContextProtocolTool>();
		Tool->Name = TEXT("modal_loop_tool");
		Tool->bCompleteOnCancel = true;
		IModelContextProtocolModule::GetChecked().AddTool(Tool.ToSharedRef());

		ResourceProvider = MakeShared<FMockModelContextProtocolResourceProvider>();
		ResourceProvider->AddTextResource(TEXT("test://modal-loop"), TEXT("modal loop resource"));
		IModelContextProtocolModule::GetChecked().AddResourceProvider(ResourceProvider.ToSharedRef());

		Server = MakeUnique<FModelContextProtocolServer>();
		AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, 1);
		Server->Start(TestPort, TestUrlPath);
		TestTrue("The test server started", Server->IsRunning());
	});

	AfterEach([this]()
	{
		Tool->CompleteAllDeferred();
		Server.Reset();
		IModelContextProtocolModule::GetChecked().RemoveResourceProvider(ResourceProvider.ToSharedRef());
		ResourceProvider.Reset();
		IModelContextProtocolModule::GetChecked().RemoveTool(Tool.ToSharedRef());
		Tool.Reset();
	});

	It("serves Tasks state during modal transport pumping and defers tool callbacks", [this]()
	{
		if (!SocketSubsystem || !Server->IsRunning()) { return; }
		const auto PreviousMaximum = GetDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion;
		GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion = DefaultMaximumProtocolVersion;
		ON_SCOPE_EXIT { GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion = PreviousMaximum; };
		Tool->bDeferCompletion = true;
		Tool->bCompleteOnCancel = false;
		int32 Cancellations = 0;
		Tool->CancelFunction = [&Cancellations](const auto&) { ++Cancellations; };
		auto ToolParams = MakeShared<FJsonObject>();
		ToolParams->SetStringField(TEXT("name"), Tool->Name);
		ToolParams->SetObjectField(TEXT("arguments"), MakeShared<FJsonObject>());
		const auto First = ExchangeModern(TEXT("tools/call"), ToolParams, false);
		if (!TestTrue(TEXT("The first HTTP call returns a handle"), First.IsValid() && First->HasField(TEXT("result")))) { Tool->CancelFunction = nullptr; return; }
		const FString StartedId = First->GetObjectField(TEXT("result"))->GetStringField(TEXT("taskId"));
		TestEqual(TEXT("Transport-only pumping leaves the first task queued"), Tool->DeferredCompletions.Num(), 0);
		PumpOrdinaryTick();
		TestEqual(TEXT("An ordinary tick starts the first task"), Tool->DeferredCompletions.Num(), 1);
		const auto Second = ExchangeModern(TEXT("tools/call"), ToolParams, false);
		if (!TestTrue(TEXT("The second HTTP call returns a handle"), Second.IsValid() && Second->HasField(TEXT("result")))) { Tool->CancelFunction = nullptr; return; }
		const FString QueuedId = Second->GetObjectField(TEXT("result"))->GetStringField(TEXT("taskId"));
		TestEqual(TEXT("The second task stays queued before modal pumping"), Tool->DeferredCompletions.Num(), 1);
		for (const FString& TaskId : { StartedId, QueuedId })
		{
			auto StateParams = MakeShared<FJsonObject>();
			StateParams->SetStringField(TEXT("taskId"), TaskId);
			StateParams->SetObjectField(TEXT("inputResponses"), MakeShared<FJsonObject>());
			for (const TCHAR* Method : { TEXT("tasks/get"), TEXT("tasks/update"), TEXT("tasks/cancel") })
			{
				const auto Reply = ExchangeModern(Method, StateParams, true);
				TestTrue(FString::Printf(TEXT("Modal transport serves %s"), Method), Reply.IsValid() && Reply->HasField(TEXT("result")));
			}
		}
		TestEqual(TEXT("Modal cancellation cannot call tool code"), Cancellations, 0);
		TestEqual(TEXT("Modal pumping cannot start queued work"), Tool->DeferredCompletions.Num(), 1);
		TestEqual(TEXT("Queued cancellation releases its execution slot"), FServerAccessor::GetUnfinishedTaskCount(*Server), 1);
		const int32 PreviousLists = ResourceProvider->ListResourcesCallCount;
		auto Notifications = MakeShared<FJsonObject>();
		Notifications->SetArrayField(TEXT("resourceSubscriptions"), { MakeShared<FJsonValueString>(TEXT("test://modal-loop")) });
		auto ListenParams = MakeShared<FJsonObject>();
		ListenParams->SetObjectField(TEXT("notifications"), Notifications);
		const auto ModalListen = ExchangeModern(TEXT("subscriptions/listen"), ListenParams, true);
		if (TestTrue(TEXT("Modal listen returns an error"), ModalListen.IsValid() && ModalListen->HasField(TEXT("error"))))
		{
			TestEqual(TEXT("Modal listen names the modal reason"), ModalListen->GetObjectField(TEXT("error"))->GetObjectField(TEXT("data"))->GetStringField(TEXT("reason")), FString(TEXT("modalDialogOpen")));
		}
		Notifications->SetArrayField(TEXT("taskIds"), {});
		const auto MissingCapability = ExchangeModern(TEXT("subscriptions/listen"), ListenParams, true, false);
		const TSharedPtr<FJsonObject>* CapabilityError = nullptr;
		if (MissingCapability.IsValid() && MissingCapability->TryGetObjectField(TEXT("error"), CapabilityError) && CapabilityError && CapabilityError->IsValid())
		{
			TestEqual(TEXT("Missing Tasks capability takes precedence during a modal loop"), (*CapabilityError)->GetNumberField(TEXT("code")), -32021.0);
		}
		else
		{
			AddError(TEXT("Modal listen did not return a capability error"));
		}
		Notifications->RemoveField(TEXT("taskIds"));
		if (GIsEditor && !IsRunningCommandlet())
		{
			FScopedSlowTask SlowTask(1.0f);
			const auto SlowListen = ExchangeModern(TEXT("subscriptions/listen"), ListenParams, true);
			if (TestTrue(TEXT("Combined slow-task and modal listen returns an error"), SlowListen.IsValid() && SlowListen->HasField(TEXT("error"))))
			{
				TestEqual(TEXT("The combined gate names the slow-task reason"), SlowListen->GetObjectField(TEXT("error"))->GetObjectField(TEXT("data"))->GetStringField(TEXT("reason")), FString(TEXT("slowTaskInProgress")));
			}
			const auto SlowTool = ExchangeModern(TEXT("tools/call"), ToolParams, true);
			if (TestTrue(TEXT("A slow task returns an ordinary tool refusal"), SlowTool.IsValid() && SlowTool->HasField(TEXT("result"))))
			{
				const auto Result = SlowTool->GetObjectField(TEXT("result"));
				TestTrue(TEXT("A slow task marks the tool result as an error"), Result->GetBoolField(TEXT("isError")));
				TestEqual(TEXT("A slow task retains ordinary tool formatting"), Result->GetStringField(TEXT("resultType")), FString(TEXT("complete")));
			}
			auto ReadParams = MakeShared<FJsonObject>();
			ReadParams->SetStringField(TEXT("uri"), TEXT("test://modal-loop"));
			const auto SlowRead = ExchangeModern(TEXT("resources/read"), ReadParams, true);
			if (TestTrue(TEXT("A slow task rejects resource reads"), SlowRead.IsValid() && SlowRead->HasField(TEXT("error"))))
			{
				TestEqual(TEXT("The resource refusal names the slow-task reason"), SlowRead->GetObjectField(TEXT("error"))->GetObjectField(TEXT("data"))->GetStringField(TEXT("reason")), FString(TEXT("slowTaskInProgress")));
			}
			TestEqual(TEXT("A refused slow-task tool call starts no work"), Tool->DeferredCompletions.Num(), 1);
			TestFalse(TEXT("A refused slow-task resource read invokes no provider"), ResourceProvider->bReadResourceCalled);
			PumpOrdinaryTick();
			TestEqual(TEXT("The ordinary slow-task tick still defers cancellation"), Cancellations, 0);
		}
		TestEqual(TEXT("Blocked listens never call the resource provider"), ResourceProvider->ListResourcesCallCount, PreviousLists);
		PumpOrdinaryTick();
		TestEqual(TEXT("The first unblocked tick issues cancellation once"), Cancellations, 1);
		PumpOrdinaryTick();
		TestEqual(TEXT("Later ticks do not repeat cancellation"), Cancellations, 1);
		TestEqual(TEXT("Cancelled queued work never enters the tool"), Tool->DeferredCompletions.Num(), 1);
		Tool->CompleteDeferredByOrder(0);
		auto FinalParams = MakeShared<FJsonObject>();
		FinalParams->SetStringField(TEXT("taskId"), StartedId);
		const auto Final = ExchangeModern(TEXT("tasks/get"), FinalParams, false);
		if (TestTrue(TEXT("The started task stays recoverable"), Final.IsValid() && Final->HasField(TEXT("result"))))
		{
			TestEqual(TEXT("Late tool completion supplies the final result"), Final->GetObjectField(TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("completed")));
		}
		FinalParams->SetStringField(TEXT("taskId"), QueuedId);
		const auto QueuedFinal = ExchangeModern(TEXT("tasks/get"), FinalParams, false);
		if (TestTrue(TEXT("Queued cancellation stays recoverable"), QueuedFinal.IsValid() && QueuedFinal->HasField(TEXT("result"))))
		{
			TestEqual(TEXT("The queued task remains cancelled"), QueuedFinal->GetObjectField(TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("cancelled")));
		}
		Tool->CancelFunction = nullptr;
	});

	for (const FModalLoopMethodCase& Case : ModalLoopMethodCases)
	{
		It(FString::Printf(TEXT("%s %s without running tool or resource-provider code"), Case.bIsServedDuringModalLoop ? TEXT("serves") : TEXT("refuses"), Case.Method), [this, Case]()
		{
			if (!SocketSubsystem || !Server->IsRunning())
			{
				return;
			}

			const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(*Server, FString(Case.Method).Replace(TEXT("/"), TEXT("-")));
			FLoopbackHttpClient Client;
			if (!TestTrue("The client connected", Client.Connect(*SocketSubsystem, TestPort))
				|| !TestTrue("The request was sent", Client.Send(TEXT("POST"), TestUrlPath, Session->ID, MakeJsonRpcBody(Case))))
			{
				return;
			}

			const TCHAR* ExpectedResponse = !Case.bIsServedDuringModalLoop ? (FCString::Strcmp(Case.Method, TEXT("tools/call")) == 0 ? TEXT("\"isError\"") : TEXT("\"modalDialogOpen\""))
				: Case.bIsNotification ? TEXT("HTTP/1.1 202")
				: TEXT("\"result\"");
			TestTrue(FString::Printf(TEXT("%s gets the expected response"), Case.Method), PumpUntil([this]()
			{
				PumpModalLoop();
			}, [&Client, ExpectedResponse]()
			{
				Client.Receive();
				return Client.Received.Contains(ExpectedResponse);
			}));
			if (FCString::Strcmp(Case.Method, TEXT("tools/call")) == 0)
			{
				TestExecutionBlockedToolError(Client.Received, 1, &Session->ID);
			}
			if (FCString::Strcmp(Case.Method, TEXT("tools/list")) == 0)
			{
				TestTrue("The returned catalogue includes the registered tool", Client.Received.Contains(Tool->Name));
			}
			if (Case.bIsServedDuringModalLoop)
			{
				TestFalse("A served method returns no error", Client.Received.Contains(TEXT("\"error\"")));
			}
			TestFalse("No tool code ran", Tool->bRunAsyncCalled || Tool->bCancelAsyncCalled);
			TestFalse("No resource-provider code ran", ResourceProvider->bListResourcesCalled || ResourceProvider->bReadResourceCalled);
		});
	}

	It("refuses a sessionless tools/call without running tool code", [this]()
	{
		if (!SocketSubsystem || !Server->IsRunning())
		{
			return;
		}

		TGuardValue<EProtocolVersion> MaximumProtocolVersion(GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion, EProtocolVersion::Version2026_07_28);
		const FString Body = TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"modal_loop_tool\",\"arguments\":{},\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}}}}");
		const FString Headers = TEXT("Mcp-Protocol-Version: 2026-07-28\r\nMcp-Method: tools/call\r\nMcp-Name: modal_loop_tool\r\n");
		FLoopbackHttpClient Client;
		if (!TestTrue("The sessionless client connected", Client.Connect(*SocketSubsystem, TestPort)) || !TestTrue("The sessionless request was sent", Client.Send(TEXT("POST"), TestUrlPath, FString(), Body, Headers)))
		{
			return;
		}

		TestTrue("The sessionless tool call gets a retryable refusal", PumpUntil([this]() { PumpModalLoop(); }, [&Client]() { Client.Receive(); return ParseResponseBody(Client.Received).IsValid(); }));
		TestExecutionBlockedToolError(Client.Received, 1, nullptr);

		TestFalse("No tool code ran", Tool->bRunAsyncCalled || Tool->bCancelAsyncCalled);
	});

	It("gives a stale session 404 rather than a refusal, so the client can reinitialize", [this]()
	{
		if (!SocketSubsystem || !Server->IsRunning())
		{
			return;
		}

		const FString StaleSessionId = TEXT("modal-stale-session");
		FLoopbackHttpClient StaleClient;
		if (!TestTrue("The stale client connected", StaleClient.Connect(*SocketSubsystem, TestPort))
			|| !TestTrue("The stale request was sent", StaleClient.Send(TEXT("POST"), TestUrlPath, StaleSessionId, TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}"))))
		{
			return;
		}

		TestTrue("A request on an unknown session gets 404", PumpUntil([this]()
		{
			PumpModalLoop();
		}, [&StaleClient]()
		{
			StaleClient.Receive();
			return StaleClient.Received.Contains(TEXT("HTTP/1.1 404"));
		}));
		TestFalse("The stale session is not told a modal is open", StaleClient.Received.Contains(TEXT("\"modalDialogOpen\"")));

		FLoopbackHttpClient InitializeClient;
		if (!TestTrue("The reinitializing client connected", InitializeClient.Connect(*SocketSubsystem, TestPort))
			|| !TestTrue("The initialize request was sent", InitializeClient.Send(TEXT("POST"), TestUrlPath, StaleSessionId, TEXT("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-06-18\",\"capabilities\":{},\"clientInfo\":{\"name\":\"ModalLoopTest\",\"version\":\"1.0\"}}}"))))
		{
			return;
		}

		TestTrue("The client reinitializes inside the modal loop", PumpUntil([this]()
		{
			PumpModalLoop();
		}, [&InitializeClient]()
		{
			InitializeClient.Receive();
			return InitializeClient.Received.Contains(TEXT("\"result\""));
		}));
		TestFalse("Reinitializing returns no error", InitializeClient.Received.Contains(TEXT("\"error\"")));
	});

	It("accepts a client cancellation and defers it to the next ordinary tick", [this]()
	{
		if (!SocketSubsystem || !Server->IsRunning())
		{
			return;
		}

		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(*Server, TEXT("modal-client-cancel"));
		FLoopbackHttpClient ToolCallClient;
		if (!StartToolCall(ToolCallClient, Session->ID))
		{
			return;
		}

		FLoopbackHttpClient CancelClient;
		if (!TestTrue("The cancelling client connected", CancelClient.Connect(*SocketSubsystem, TestPort))
			|| !TestTrue("The cancellation was sent", CancelClient.Send(TEXT("POST"), TestUrlPath, Session->ID, TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":1}}"))))
		{
			return;
		}

		TestTrue("notifications/cancelled is accepted inside the modal loop", PumpUntil([this]()
		{
			PumpModalLoop();
		}, [&CancelClient]()
		{
			CancelClient.Receive();
			return CancelClient.Received.Contains(TEXT("HTTP/1.1 202"));
		}));
		TestTrue("The cancelled call is no longer active", Session->RequestState.ActiveRequests.IsEmpty());
		TestFalse("No tool code runs inside the modal loop", Tool->bCancelAsyncCalled);

		FServerAccessor::Tick(*Server, 0.001f);
		TestTrue("The next ordinary tick cancels the tool", Tool->bCancelAsyncCalled);
	});

	It("ends a session on DELETE and defers its tool cancellation to the next ordinary tick", [this]()
	{
		if (!SocketSubsystem || !Server->IsRunning())
		{
			return;
		}

		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(*Server, TEXT("modal-delete"));
		FLoopbackHttpClient ToolCallClient;
		if (!StartToolCall(ToolCallClient, Session->ID))
		{
			return;
		}

		FLoopbackHttpClient DeleteClient;
		if (!TestTrue("The DELETE client connected", DeleteClient.Connect(*SocketSubsystem, TestPort))
			|| !TestTrue("The DELETE request was sent", DeleteClient.Send(TEXT("DELETE"), TestUrlPath, Session->ID, FString())))
		{
			return;
		}

		TestTrue("DELETE is accepted inside the modal loop", PumpUntil([this]()
		{
			PumpModalLoop();
		}, [&DeleteClient]()
		{
			DeleteClient.Receive();
			return DeleteClient.Received.Contains(TEXT("HTTP/1.1 202"));
		}));
		TestFalse("The session ended", FServerAccessor::HasSession(*Server, Session->ID));
		TestTrue("The tool call's client is told it was cancelled", PumpUntil([this]()
		{
			PumpModalLoop();
		}, [&ToolCallClient]()
		{
			ToolCallClient.Receive();
			return ToolCallClient.Received.Contains(TEXT("cancelled by the server"));
		}));
		TestFalse("No tool code runs inside the modal loop", Tool->bCancelAsyncCalled);

		FServerAccessor::Tick(*Server, 0.001f);
		TestTrue("The next ordinary tick cancels the tool", Tool->bCancelAsyncCalled);
	});

	It("retires a disconnected tool call and defers its cancellation to the next ordinary tick", [this]()
	{
		if (!SocketSubsystem || !Server->IsRunning())
		{
			return;
		}

		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(*Server, TEXT("modal-disconnect"));
		FLoopbackHttpClient ToolCallClient;
		if (!StartToolCall(ToolCallClient, Session->ID))
		{
			return;
		}

		ToolCallClient.Socket.Reset();
		TestTrue("The modal loop retires the disconnected call", PumpUntil([this]()
		{
			PumpModalLoop();
		}, [&Session]()
		{
			return Session->RequestState.ActiveRequests.IsEmpty();
		}));
		TestFalse("No tool code runs inside the modal loop", Tool->bCancelAsyncCalled);

		FServerAccessor::Tick(*Server, 0.001f);
		TestTrue("The next ordinary tick cancels the tool", Tool->bCancelAsyncCalled);
		TestTrue("The cancelled tool completed and drained its marker", Session->RequestState.CancelledRequestsPendingCompletion.IsEmpty());
	});

	It("retires a disconnected stream without a session and defers its cancellation to the next ordinary tick", [this]()
	{
		if (!SocketSubsystem || !Server->IsRunning())
		{
			return;
		}

		TGuardValue<EProtocolVersion> MaximumProtocolVersion(GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion, EProtocolVersion::Version2026_07_28);
		// A streamed call notices a lost client only when a write fails, so the heartbeats must come often enough to fail within the pump timeout.
		TGuardValue<float> ProgressInterval(UE::ModelContextProtocol::ProgressIntervalSeconds, 0.05f);
		FLoopbackHttpClient ToolCallClient;
		if (!SendSessionlessStreamedToolCall(ToolCallClient)
			|| !TestTrue("The client receives the open stream of the dispatched call", PumpUntil([this]()
			{
				PumpOrdinaryTick();
			}, [this, &ToolCallClient]()
			{
				ToolCallClient.Receive();
				return Tool->bRunAsyncCalled && ToolCallClient.Received.Contains(TEXT("text/event-stream"));
			})))
		{
			return;
		}
		TestEqual("The call is in the server's own table", FServerAccessor::GetSessionlessActiveRequestCount(*Server), 1);

		// The HTTP server logs the failed write to the closed socket as an error.
		AddExpectedError(TEXT("errors.com.epicgames.httpserver.socket_send_failure"), EAutomationExpectedErrorFlags::Contains, 0);
		ToolCallClient.Socket.Reset();
		TestTrue("The modal loop retires the disconnected call", PumpUntil([this]()
		{
			PumpModalLoop();
		}, [this]()
		{
			return FServerAccessor::GetSessionlessActiveRequestCount(*Server) == 0;
		}));
		TestFalse("No tool code runs inside the modal loop", Tool->bCancelAsyncCalled);

		FServerAccessor::Tick(*Server, 0.001f);
		TestTrue("The next ordinary tick cancels the tool", Tool->bCancelAsyncCalled);
	});

	const bool RestartModes[] = {false, true};
	for (const bool bRestart : RestartModes)
	{
		It(bRestart
			? "finishes cancellations when a deferred callback destroys the server during restart"
			: "finishes cancellations when a deferred callback destroys the server during Stop", [this, bRestart]()
		{
			TSharedPtr<FHttpConnectionLiveness> ConnectionLiveness = MakeShared<FHttpConnectionLiveness>();
			FServerAccessor::AddInitializedSessionWithTool(*Server, TEXT("modal-stop-first"), Tool, FHttpResultCallback(), FHttpResultCallback(), ConnectionLiveness);
			FServerAccessor::AddInitializedSessionWithTool(*Server, TEXT("modal-stop-second"), Tool, FHttpResultCallback(), FHttpResultCallback(), ConnectionLiveness);
			ConnectionLiveness.Reset();
			PumpModalLoop();
			TestFalse("The modal loop deferred both cancellations", Tool->bCancelAsyncCalled);

			FServerAccessor::AddInitializedSessionWithTool(*Server, TEXT("modal-stop-active"), Tool, FHttpResultCallback(), FHttpResultCallback(), nullptr);
			TArray<FString> CancelledSessionIds;
			Tool->CancelFunction = [this, &CancelledSessionIds](const FModelContextProtocolToolRequestId& RequestId) //-V1047
			{
				CancelledSessionIds.Add(RequestId.SessionId);
				if (Server)
				{
					const bool bStopped = !Server->IsRunning();
					TestTrue("Transport stops before tool cancellation", bStopped);
					TestEqual("The port is cleared before tool cancellation", Server->GetPort(), 0u);
					TestTrue("The URL path is cleared before tool cancellation", Server->GetUrlPath().IsEmpty());
					TestFalse("Sessions are detached before tool cancellation", FServerAccessor::HasSession(*Server, TEXT("modal-stop-active")));

					// Only destroy a stopped server so a teardown-order regression reports assertions instead of crashing.
					if (bStopped && RequestId.SessionId == TEXT("modal-stop-first"))
					{
						Server.Reset();
					}
				}
			};
			ON_SCOPE_EXIT
			{
				Tool->CancelFunction = nullptr;
			};

			if (bRestart)
			{
				AddExpectedError(TEXT("MCP server retains routes"), EAutomationExpectedErrorFlags::Contains, 1);
				Server->Start(TestPort, TestUrlPath);
			}
			else
			{
				Server->Stop();
			}

			TestFalse("A deferred cancellation destroyed the server", Server.IsValid());
			TestEqual("Every pending request was cancelled exactly once", CancelledSessionIds.Num(), 3);
			TestTrue("The active request was cancelled", CancelledSessionIds.Contains(TEXT("modal-stop-active")));
			TestTrue("The first deferred request was cancelled", CancelledSessionIds.Contains(TEXT("modal-stop-first")));
			TestTrue("The second deferred request was cancelled", CancelledSessionIds.Contains(TEXT("modal-stop-second")));
		});
	}

	It("leaves other listeners untouched", [this]()
	{
		if (!SocketSubsystem || !Server->IsRunning())
		{
			return;
		}

		const TSharedPtr<IHttpRouter> OtherRouter = FHttpServerModule::Get().StartListener(OtherListenerPort);
		if (!TestTrue("The other listener started", OtherRouter.IsValid()))
		{
			return;
		}

		const TSharedRef<bool> bOtherHandlerRan = MakeShared<bool>(false);
		const FHttpRouteHandle OtherRoute = OtherRouter->BindRoute(FHttpPath(TEXT("/other-listener")), EHttpServerRequestVerbs::VERB_GET,
			FHttpRequestHandler::CreateLambda([bOtherHandlerRan](const FHttpServerRequest&, const FHttpResultCallback& OnComplete)
			{
				*bOtherHandlerRan = true;
				OnComplete(FHttpServerResponse::Ok());
				return true;
			}));
		ON_SCOPE_EXIT
		{
			OtherRouter->UnbindRoute(OtherRoute);
			FHttpServerModule::Get().StopListener(OtherListenerPort);
		};

		FLoopbackHttpClient Client;
		if (!TestTrue("The client connected to the other listener", Client.Connect(*SocketSubsystem, OtherListenerPort))
			|| !TestTrue("The request to the other listener was sent", Client.Send(TEXT("GET"), TEXT("/other-listener"), FString(), FString())))
		{
			return;
		}

		PumpUntil([this]()
		{
			PumpModalLoop();
		}, [&bOtherHandlerRan]()
		{
			return *bOtherHandlerRan;
		}, 0.25);
		TestFalse("The modal loop does not tick another listener", *bOtherHandlerRan);

		TestTrue("An ordinary tick serves the other listener", PumpUntil([]()
		{
			FHttpServerModule::Get().Tick(0.001f);
		}, [&bOtherHandlerRan]()
		{
			return *bOtherHandlerRan;
		}));
	});

	It("answers ping from a modal opened by a tool running inside a route handler", [this]()
	{
		if (!SocketSubsystem || !Server->IsRunning())
		{
			return;
		}

		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(*Server, TEXT("modal-nested"));
		Tool->bCompleteOnCancel = false;

		// Stands in for a tool that opens a modal dialog: Slate would broadcast the modal-loop tick from inside this route handler, and automation cancels a real modal.
		FLoopbackHttpClient PingClient;
		bool bPingAnsweredInsideModal = false;
		Tool->RunFunction = [this, &PingClient, &bPingAnsweredInsideModal](const TSharedPtr<FJsonObject>&) //-V1047
		{
			bPingAnsweredInsideModal = PingClient.Connect(*SocketSubsystem, TestPort)
				&& PingClient.Send(TEXT("POST"), TestUrlPath, FString(), TEXT("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}"))
				&& PumpUntil([this]()
				{
					PumpModalLoop();
				}, [&PingClient]()
				{
					PingClient.Receive();
					return PingClient.Received.Contains(TEXT("\"result\""));
				});
			return MakeTextResult(TEXT("the modal closed"));
		};
		ON_SCOPE_EXIT { Tool->RunFunction = nullptr; };

		FLoopbackHttpClient ToolCallClient;
		if (!TestTrue("The tool-call client connected", ToolCallClient.Connect(*SocketSubsystem, TestPort))
			|| !TestTrue("The tool-call request was sent", ToolCallClient.Send(TEXT("POST"), TestUrlPath, Session->ID, MakeToolCallBody(Tool->Name))))
		{
			return;
		}

		TestTrue("The tool call completes after its modal closes", PumpUntil([this]()
		{
			PumpOrdinaryTick();
		}, [&ToolCallClient]()
		{
			ToolCallClient.Receive();
			return ToolCallClient.Received.Contains(TEXT("the modal closed"));
		}));
		TestTrue("ping is answered inside the nested modal loop", bPingAnsweredInsideModal);
	});

	for (const bool bDuringModalLoop : { false, true })
	{
		It(bDuringModalLoop ? TEXT("keeps subscription heartbeats active during modal ticks") : TEXT("keeps subscription heartbeats active during an interactive slow task"), [this, bDuringModalLoop]()
		{
			if (!GIsEditor || IsRunningCommandlet()) { AddInfo(TEXT("Subscription heartbeat coverage requires an editor process")); return; }
			if (!SocketSubsystem || !Server->IsRunning()) { return; }
			TGuardValue<EProtocolVersion> MaximumProtocolVersion(GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion, EProtocolVersion::Version2026_07_28);
			FLoopbackHttpClient Client;
			const FString Body = TEXT("{\"jsonrpc\":\"2.0\",\"id\":71,\"method\":\"subscriptions/listen\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}},\"notifications\":{\"toolsListChanged\":true,\"resourceSubscriptions\":[\"test://modal-loop\"]}}}");
			const FString Headers = TEXT("Accept: application/json, text/event-stream\r\nMcp-Protocol-Version: 2026-07-28\r\nMcp-Method: subscriptions/listen\r\n");
			if (!TestTrue(TEXT("The subscription client connects"), Client.Connect(*SocketSubsystem, TestPort)) || !TestTrue(TEXT("The subscription request is sent"), Client.Send(TEXT("POST"), TestUrlPath, FString(), Body, Headers))) { return; }
			if (!TestTrue(TEXT("The subscription accepts the resource before execution blocks"), PumpUntil([this]() { PumpOrdinaryTick(); }, [&Client]() { Client.Receive(); return Client.Received.Contains(TEXT("notifications/subscriptions/acknowledged")) && Client.Received.Contains(TEXT("test://modal-loop")); }))) { return; }
			const int32 PreviousLists = ResourceProvider->ListResourcesCallCount;
			const auto VerifyHeartbeat = [this, &Client, bDuringModalLoop, PreviousLists]()
			{
				Server->ScheduleToolsListChangedBroadcast();
				ResourceProvider->OnResourceChanged().Broadcast(TEXT("test://modal-loop"));
				FServerAccessor::MakeSubscriptionHeartbeatsDue(*Server);
				TestTrue(TEXT("The existing stream receives a heartbeat while execution is blocked"), PumpUntil([this, bDuringModalLoop]()
				{
					if (bDuringModalLoop) { PumpModalLoop(); }
					else { PumpOrdinaryTick(); }
				}, [&Client]() { Client.Receive(); return Client.Received.Contains(TEXT(": keepalive")); }));
				TestFalse(TEXT("Blocked execution still defers catalog notifications"), Client.Received.Contains(TEXT("notifications/tools/list_changed")));
				TestFalse(TEXT("Blocked execution still defers resource notifications"), Client.Received.Contains(TEXT("notifications/resources/updated")));
				TestFalse(TEXT("Heartbeat delivery invokes no tool code"), Tool->bRunAsyncCalled || Tool->bCancelAsyncCalled);
				TestEqual(TEXT("Heartbeat delivery does not list resources"), ResourceProvider->ListResourcesCallCount, PreviousLists);
				TestFalse(TEXT("Heartbeat delivery does not read resources"), ResourceProvider->bReadResourceCalled);
			};
			if (bDuringModalLoop) { VerifyHeartbeat(); }
			else
			{
				FScopedSlowTask SlowTask(1.0f);
				VerifyHeartbeat();
			}
			Client.Received.Reset();
			TestTrue(TEXT("The pending catalog notification arrives after execution resumes"), PumpUntil([this]() { PumpOrdinaryTick(); }, [&Client]() { Client.Receive(); return Client.Received.Contains(TEXT("notifications/tools/list_changed")); }));
			TestTrue(TEXT("The pending resource notification arrives after execution resumes"), PumpUntil([this]() { PumpOrdinaryTick(); }, [&Client]() { Client.Receive(); return Client.Received.Contains(TEXT("notifications/resources/updated")) && Client.Received.Contains(TEXT("test://modal-loop")); }));
			TestTrue(TEXT("Publishing the resource notification checks the provider"), ResourceProvider->ListResourcesCallCount > PreviousLists);
			Server->Stop();
			TestTrue(TEXT("Stopping the server terminates the subscription"), PumpUntil([this]() { FHttpServerModule::Get().TickListener(TestPort, 0.001f); }, [&Client]() { Client.Receive(); return Client.Received.EndsWith(TEXT("0\r\n\r\n")); }));
		});
	}

	It("streams progress heartbeats from a modal opened by a tool running inside a route handler", [this]()
	{
		if (!SocketSubsystem || !Server->IsRunning())
		{
			return;
		}

		TGuardValue<float> ProgressInterval(UE::ModelContextProtocol::ProgressIntervalSeconds, 0.05f);
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(*Server, TEXT("modal-progress"));
		Tool->bCompleteOnCancel = false;

		FLoopbackHttpClient ToolCallClient;
		const auto CountHeartbeats = [&ToolCallClient]()
		{
			int32 Count = 0;
			for (int32 Index = ToolCallClient.Received.Find(TEXT("notifications/progress")); Index != INDEX_NONE; Index = ToolCallClient.Received.Find(TEXT("notifications/progress"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Index + 1))
			{
				++Count;
			}
			return Count;
		};

		// Each heartbeat writes to this tool call's connection while its handler is still on the stack.
		bool bHeartbeatsStreamedInsideModal = false;
		Tool->RunFunction = [this, &ToolCallClient, &CountHeartbeats, &bHeartbeatsStreamedInsideModal](const TSharedPtr<FJsonObject>&) //-V1047
		{
			bHeartbeatsStreamedInsideModal = PumpUntil([this]()
			{
				PumpModalLoop();
			}, [&ToolCallClient, &CountHeartbeats]()
			{
				ToolCallClient.Receive();
				return CountHeartbeats() >= 4;
			});
			return MakeTextResult(TEXT("the modal closed"));
		};
		ON_SCOPE_EXIT { Tool->RunFunction = nullptr; };

		const FString Body = FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"arguments\":{},\"_meta\":{\"progressToken\":\"modal-progress\"}}}"), *Tool->Name);
		if (!TestTrue("The tool-call client connected", ToolCallClient.Connect(*SocketSubsystem, TestPort))
			|| !TestTrue("The tool-call request was sent", ToolCallClient.Send(TEXT("POST"), TestUrlPath, Session->ID, Body, TEXT("Accept: application/json, text/event-stream\r\n"))))
		{
			return;
		}

		TestTrue("The tool call completes after its modal closes", PumpUntil([this]()
		{
			PumpOrdinaryTick();
		}, [&ToolCallClient]()
		{
			ToolCallClient.Receive();
			return ToolCallClient.Received.Contains(TEXT("the modal closed"));
		}));
		TestTrue("Progress heartbeats stream inside the modal loop", bHeartbeatsStreamedInsideModal);
	});

	It("survives a route handler on its port destroying the server, and still cancels the tool it was running", [this]()
	{
		if (!SocketSubsystem || !Server->IsRunning())
		{
			return;
		}

		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(*Server, TEXT("modal-destroy"));
		FLoopbackHttpClient ToolCallClient;
		if (!StartToolCall(ToolCallClient, Session->ID))
		{
			return;
		}

		// The router for a shared port is the one MCP bound to, so TickDuringModalLoop runs this route too.
		const TSharedPtr<IHttpRouter> SharedRouter = FHttpServerModule::Get().GetHttpRouter(TestPort);
		if (!TestTrue("The shared router is available", SharedRouter.IsValid()))
		{
			return;
		}

		const FHttpRouteHandle DestroyRoute = SharedRouter->BindRoute(FHttpPath(TEXT("/destroy-mcp-server")), EHttpServerRequestVerbs::VERB_GET,
			FHttpRequestHandler::CreateLambda([this](const FHttpServerRequest&, const FHttpResultCallback& OnComplete)
			{
				Server.Reset();
				OnComplete(FHttpServerResponse::Ok());
				return true;
			}));
		ON_SCOPE_EXIT
		{
			SharedRouter->UnbindRoute(DestroyRoute);
		};

		FLoopbackHttpClient DestroyClient;
		if (!TestTrue("The destroying client connected", DestroyClient.Connect(*SocketSubsystem, TestPort))
			|| !TestTrue("The destroying request was sent", DestroyClient.Send(TEXT("GET"), TEXT("/destroy-mcp-server"), FString(), FString())))
		{
			return;
		}

		// PumpUntil checks completion before each pump, so the destroyed server is never ticked again.
		TestTrue("The route handler destroys the server inside the modal loop", PumpUntil([this]()
		{
			PumpModalLoop();
		}, [this]()
		{
			return !Server.IsValid();
		}));
		TestTrue("Destroying the server inside the modal loop still cancels its in-flight tool", Tool->bCancelAsyncCalled);
		TestTrue("The tool call's client is told it was cancelled", PumpUntil([]()
		{
			FHttpServerModule::Get().Tick(0.001f);
		}, [&ToolCallClient]()
		{
			ToolCallClient.Receive();
			return ToolCallClient.Received.Contains(TEXT("cancelled by the server"));
		}));
	});
}

#endif
