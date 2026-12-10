// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "MCPClientToolset/MCPClientToolset.h"
#include "Misc/AutomationTest.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "HAL/FileManager.h"
#include "HttpManager.h"
#include "HttpModule.h"
#include "HttpPath.h"
#include "Interfaces/IHttpRequest.h"
#include "HttpServerModule.h"
#include "HttpServerResponse.h"
#include "IHttpRouter.h"
#include "Misc/Guid.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "IPAddress.h"
#include "Sockets.h"
#include "SocketSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS


namespace
{
static constexpr const TCHAR* ToolCallRefusalMetadata = TEXT("com.epicgames.unrealengine/toolCallRefusal");

struct FMCPRecoveryTestServer : TSharedFromThis<FMCPRecoveryTestServer>
{
	TSharedPtr<IHttpRouter> Router;
	FHttpRouteHandle Route;
	FString Path;
	uint32 Port = 18091;
	FString SessionId = TEXT("session-a");
	FString Catalog = TEXT("{\"tools\":[{\"name\":\"updated\",\"inputSchema\":{\"type\":\"object\"}}]}");
	EHttpServerResponseCodes CatalogCode = EHttpServerResponseCodes::Ok;
	bool bInitialized = false;
	bool bFailInitialized = false;
	// notifications/initialized is held unanswered until the test responds or Stop() runs.
	bool bHoldInitialized = false;
	bool bFailInitialize = false;
	bool bHoldLateFailure = false;
	bool bLateSuccess = false;
	bool bRejectInitializeOnce = false;
	bool bSessionless = false;
	bool bCaseOnlyReplacement = false;
	bool bDoubleRecovery = false;
	// JSON object returned as the initialize result's _meta. Omitted when empty.
	FString InitializeMetadata;
	// Number of tools/call requests refused before one runs.
	int32 RefusalsRemaining = 0;
	// Refusals leave out the toolCallRefusal proof.
	bool bOmitRefusalProof = false;
	FHttpResultCallback HeldCatalogCallback;
	int32 HeldCatalogId = 0;
	int32 TokenRefreshCount = 0;
	FHttpResultCallback InitializeCallback;
	int32 InitializeId = 0;
	double InitializeResponseAt = 0.0;
	int32 InitializationCount = 0;
	int32 CatalogCount = 0;
	int32 PrematureRequestCount = 0;
	int32 WrongSessionCount = 0;
	int32 ReplayedCallCount = 0;
	TArray<FString> Methods;
	FHttpResultCallback InitializedCallback;
	FHttpResultCallback LateFailureCallback;
	int32 LateFailureId = 0;
	double InitializedAt = 0.0;

	static void Respond(const FHttpResultCallback& Callback, EHttpServerResponseCodes Code, const FString& Body, const FString& Session = FString())
	{
		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(Body, TEXT("application/json"));
		Response->Code = Code;
		if (!Session.IsEmpty())
		{
			Response->Headers.Add(TEXT("Mcp-Session-Id"), {Session});
		}
		Callback(MoveTemp(Response));
	}

	bool Start()
	{
		Path = TEXT("/mcp-recovery-") + FGuid::NewGuid().ToString();
		for (; Port < 18101 && !Router.IsValid(); ++Port)
		{
			Router = FHttpServerModule::Get().GetHttpRouter(Port, true);
		}
		--Port;
		if (!Router.IsValid())
		{
			return false;
		}
		Route = Router->BindRoute(FHttpPath(Path), EHttpServerRequestVerbs::VERB_POST, FHttpRequestHandler::CreateLambda([WeakThis = AsWeak()](const FHttpServerRequest& Request, const FHttpResultCallback& Callback)
		{
			const TSharedPtr<FMCPRecoveryTestServer> Server = WeakThis.Pin();
			if (!Server.IsValid())
			{
				return false;
			}
			FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Request.Body.GetData()), Request.Body.Num());
			if (Request.Headers.Contains(TEXT("content-type")) && Request.Headers[TEXT("content-type")].Contains(TEXT("application/x-www-form-urlencoded")))
			{
				++Server->TokenRefreshCount;
				Respond(Callback, EHttpServerResponseCodes::Ok, TEXT("{\"access_token\":\"fresh-token\",\"refresh_token\":\"refresh-token\",\"expires_in\":3600}"));
				return true;
			}
			TSharedPtr<FJsonObject> Json;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(FString::ConstructFromPtrSize(Converted.Get(), Converted.Length()));
			if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
			{
				return false;
			}
			FString Method;
			Json->TryGetStringField(TEXT("method"), Method);
			int32 Id = 0;
			Json->TryGetNumberField(TEXT("id"), Id);
			Server->Methods.Add(Method);
			if (Method == TEXT("initialize"))
			{
				++Server->InitializationCount;
				if (Server->bRejectInitializeOnce && Request.Headers.FindRef(TEXT("authorization")).Contains(TEXT("Bearer expired-token")))
				{
					Respond(Callback, EHttpServerResponseCodes::Denied, TEXT("{}"));
					return true;
				}
				Server->SessionId = Server->bSessionless ? FString() : FString(Server->bDoubleRecovery && Server->InitializationCount > 1 ? TEXT("session-c") : TEXT("session-b"));
				if (Server->bCaseOnlyReplacement)
				{
					Server->SessionId = TEXT("SESSION-A");
				}
				Server->bInitialized = false;
				if (Server->bLateSuccess)
				{
					Server->InitializeCallback = Callback;
					Server->InitializeId = Id;
				}
				else
				{
					const FString Metadata = Server->InitializeMetadata.IsEmpty() ? FString() : TEXT(",\"_meta\":") + Server->InitializeMetadata;
					Respond(Callback, Server->bFailInitialize ? EHttpServerResponseCodes::ServiceUnavail : EHttpServerResponseCodes::Ok, FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},\"serverInfo\":{\"name\":\"test\",\"version\":\"1\"}%s}}"), Id, *Metadata), Server->SessionId);
				}
			}
			else if (Method == TEXT("notifications/initialized"))
			{
				if (Request.Headers.FindRef(TEXT("mcp-session-id")).Contains(Server->SessionId) == false && !Server->SessionId.IsEmpty())
				{
					++Server->WrongSessionCount;
					Respond(Callback, EHttpServerResponseCodes::BadRequest, TEXT("{}"));
					return true;
				}
				Server->InitializedCallback = Callback;
				Server->InitializedAt = FPlatformTime::Seconds() + 0.1;
			}
			else
			{
				const TArray<FString>* Header = Request.Headers.Find(TEXT("mcp-session-id"));
				const FString RequestSession = Header && Header->Num() > 0 ? (*Header)[0] : FString();
				if (RequestSession.Equals(TEXT("session-a"), ESearchCase::CaseSensitive))
				{
					if (Server->bHoldLateFailure && !Server->LateFailureCallback)
					{
						Server->LateFailureCallback = Callback;
						Server->LateFailureId = Id;
					}
					else
					{
						Respond(Callback, EHttpServerResponseCodes::NotFound, FString::Printf(TEXT("{\"id\":%d,\"error\":{\"code\":-32600,\"message\":\"Unknown session\"}}"), Id));
					}
				}
				else if (Server->bDoubleRecovery && Server->InitializationCount == 1 && Server->CatalogCount == 1 && Method == TEXT("tools/call"))
				{
					Respond(Callback, EHttpServerResponseCodes::NotFound, TEXT("{\"error\":{\"code\":-32000,\"message\":\"Unknown session\"}}"));
				}
				else if (!RequestSession.Equals(Server->SessionId, ESearchCase::CaseSensitive))
				{
					++Server->WrongSessionCount;
					Respond(Callback, EHttpServerResponseCodes::BadRequest, TEXT("{}"));
				}
				else if (!Server->bInitialized)
				{
					++Server->PrematureRequestCount;
					Respond(Callback, EHttpServerResponseCodes::BadRequest, TEXT("{}"));
				}
				else if (Method == TEXT("tools/call") && Server->RefusalsRemaining > 0)
				{
					--Server->RefusalsRemaining;
					const FString Proof = Server->bOmitRefusalProof ? FString() : FString::Printf(TEXT(R"(,"_meta":{"%s":{"version":1}})"), ToolCallRefusalMetadata);
					Respond(Callback, EHttpServerResponseCodes::Ok, FString::Printf(TEXT(R"({"jsonrpc":"2.0","id":%d,"result":{"isError":true,"content":[{"type":"text","text":"Not run: a modal dialog is open."}]%s}})"), Id, *Proof));
				}
				else if (Method == TEXT("tools/list"))
				{
					++Server->CatalogCount;
					if (Server->bDoubleRecovery && Server->CatalogCount == 1)
					{
						Server->HeldCatalogCallback = Callback;
						Server->HeldCatalogId = Id;
						return true;
					}
					Respond(Callback, Server->CatalogCode, FString::Printf(TEXT("{\"id\":%d,\"result\":%s}"), Id, *Server->Catalog));
				}
				else
				{
					++Server->ReplayedCallCount;
					Respond(Callback, EHttpServerResponseCodes::Ok, FString::Printf(TEXT("{\"id\":%d,\"result\":{\"content\":[]}}"), Id));
				}
			}
			return true;
		}));
		FHttpServerModule::Get().StartAllListeners();
		return Route.IsValid();
	}

	void Tick()
	{
		if (bLateSuccess && InitializeCallback && LateFailureCallback)
		{
			Respond(LateFailureCallback, EHttpServerResponseCodes::Ok, FString::Printf(TEXT("{\"id\":%d,\"result\":{\"content\":[]}}"), LateFailureId), TEXT("session-a"));
			LateFailureCallback = nullptr;
			InitializeResponseAt = FPlatformTime::Seconds() + 0.1;
		}
		if (InitializeCallback && InitializeResponseAt > 0.0 && FPlatformTime::Seconds() >= InitializeResponseAt)
		{
			Respond(InitializeCallback, EHttpServerResponseCodes::Ok, FString::Printf(TEXT("{\"id\":%d,\"result\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},\"serverInfo\":{\"name\":\"test\",\"version\":\"1\"}}}"), InitializeId), SessionId);
			InitializeCallback = nullptr;
		}
		if (!bHoldInitialized && InitializedCallback && FPlatformTime::Seconds() >= InitializedAt)
		{
			bInitialized = true;
			Respond(InitializedCallback, bFailInitialized ? EHttpServerResponseCodes::ServiceUnavail : EHttpServerResponseCodes::Accepted, FString());
			InitializedCallback = nullptr;
		}
		if (!bLateSuccess && LateFailureCallback && CatalogCount > 0 && ReplayedCallCount > 0)
		{
			Respond(LateFailureCallback, EHttpServerResponseCodes::NotFound, FString::Printf(TEXT("{\"id\":%d,\"error\":{\"code\":-32600}}"), LateFailureId));
			LateFailureCallback = nullptr;
		}
	}

	void Stop()
	{
		if (HeldCatalogCallback)
		{
			Respond(HeldCatalogCallback, EHttpServerResponseCodes::ServiceUnavail, TEXT("{}"));
			HeldCatalogCallback = nullptr;
		}
		if (InitializeCallback)
		{
			Respond(InitializeCallback, EHttpServerResponseCodes::ServiceUnavail, TEXT("{}"));
			InitializeCallback = nullptr;
		}
		if (InitializedCallback)
		{
			Respond(InitializedCallback, EHttpServerResponseCodes::ServiceUnavail, TEXT("{}"));
			InitializedCallback = nullptr;
		}
		if (LateFailureCallback)
		{
			Respond(LateFailureCallback, EHttpServerResponseCodes::ServiceUnavail, TEXT("{}"));
			LateFailureCallback = nullptr;
		}
		if (Router.IsValid() && Route.IsValid())
		{
			Router->UnbindRoute(Route);
			Route.Reset();
		}
	}
};
}

BEGIN_DEFINE_SPEC(FMCPClientToolsetSpec,
	"Editor.Plugins.MCPClientToolset.MCPClientToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::ProductFilter)

	static TArray<uint8> Utf8Bytes(const FString& Text)
	{
		FTCHARToUTF8 Converted(*Text);
		TArray<uint8> Bytes;
		Bytes.Append(reinterpret_cast<const uint8*>(Converted.Get()), Converted.Length());
		return Bytes;
	}

	// Parse `Json` and return its root object. Used by the schema/result tests to inspect
	// the helper's output structurally rather than via brittle string compare.
	static TSharedPtr<FJsonObject> ParseObject(const FString& Json)
	{
		TSharedPtr<FJsonObject> Out;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		FJsonSerializer::Deserialize(Reader, Out);
		return Out;
	}

	// A schema is already parsed, so this hands back its object directly.
	static TSharedPtr<FJsonObject> ParseObject(const UE::ToolsetRegistry::FToolsetJsonSchema& Schema)
	{
		return Schema.GetJsonObject();
	}

	static TSharedPtr<FJsonObject> ToolAnnotations(const UE::ToolsetRegistry::FToolsetJsonSchema& Schema, int32 Index)
	{
		const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
		const TSharedPtr<FJsonObject>* Annotations = nullptr;
		if (!Schema.IsEmpty() && Schema.GetJsonObject()->TryGetArrayField(TEXT("tools"), Tools)
			&& Tools->IsValidIndex(Index)
			&& (*Tools)[Index]->AsObject()->TryGetObjectField(TEXT("annotations"), Annotations))
		{
			return *Annotations;
		}
		return nullptr;
	}

	// Convenience: build an MCP-style tool descriptor `{name, inputSchema:{...extras}, execution:{}}`
	// for the schema-stripping tests.
	static TSharedPtr<FJsonValue> MakeToolWithSchemaExtras(const FString& Name)
	{
		TSharedPtr<FJsonObject> InputSchema = MakeShared<FJsonObject>();
		InputSchema->SetStringField(TEXT("type"),                 TEXT("object"));
		InputSchema->SetStringField(TEXT("title"),                TEXT("should-be-stripped"));
		InputSchema->SetStringField(TEXT("$schema"),              TEXT("should-be-stripped"));
		InputSchema->SetBoolField  (TEXT("additionalProperties"), false);

		TSharedPtr<FJsonObject> Tool = MakeShared<FJsonObject>();
		Tool->SetStringField (TEXT("name"),        Name);
		Tool->SetObjectField (TEXT("inputSchema"), InputSchema);
		Tool->SetObjectField (TEXT("execution"),   MakeShared<FJsonObject>());
		return MakeShared<FJsonValueObject>(Tool);
	}

	// "ba78..." for "abc" et al. Helpers for the SHA-256 spec.
	static FString HashHex(const FString& Input)
	{
		FTCHARToUTF8 Utf8(*Input);
		uint8 Hash[32];
		UE::ToolsetRegistry::FMCPClientToolset::ComputeSHA256(
			reinterpret_cast<const uint8*>(Utf8.Get()),
			static_cast<uint32>(Utf8.Length()),
			Hash);
		return BytesToHexLower(Hash, 32);
	}
END_DEFINE_SPEC(FMCPClientToolsetSpec)

void FMCPClientToolsetSpec::Define()
{
	using FMCP = UE::ToolsetRegistry::FMCPClientToolset;

	// -------------------------------------------------------------------------
	// Mid-session OAuth refresh decision predicate.
	// -------------------------------------------------------------------------
	Describe(TEXT("ShouldProactivelyRefresh"), [this]()
	{
		const FDateTime Now(2026, 6, 1, 12, 0, 0);
		const FTimespan Window = FTimespan::FromMinutes(5.0);

		It(TEXT("leaves a token valid for an hour alone"), [this, Now, Window]()
		{
			TestFalse(TEXT("1h out"),
				FMCP::ShouldProactivelyRefresh(Now + FTimespan::FromHours(1.0), Now, Window));
		});

		It(TEXT("refreshes a token expiring inside the window"), [this, Now, Window]()
		{
			TestTrue(TEXT("2m out"),
				FMCP::ShouldProactivelyRefresh(Now + FTimespan::FromMinutes(2.0), Now, Window));
		});

		It(TEXT("refreshes an already-expired token"), [this, Now, Window]()
		{
			TestTrue(TEXT("1m past"),
				FMCP::ShouldProactivelyRefresh(Now - FTimespan::FromMinutes(1.0), Now, Window));
		});

		It(TEXT("refreshes at the window boundary"), [this, Now, Window]()
		{
			TestTrue(TEXT("exactly at boundary"),
				FMCP::ShouldProactivelyRefresh(Now + Window, Now, Window));
		});

		It(TEXT("leaves a token just outside the window alone"), [this, Now, Window]()
		{
			TestFalse(TEXT("window + 1s"),
				FMCP::ShouldProactivelyRefresh(Now + Window + FTimespan::FromSeconds(1.0), Now, Window));
		});
	});


	Describe(TEXT("InitialHandshakeHTTP"), [this]()
	{
		for (int32 Scenario = 0; Scenario < 4; ++Scenario)
		{
			const FString Description = Scenario == 0 ? TEXT("skips invalid tools and waits for initialized completion") : Scenario == 1 ? TEXT("rejects a response without a tools array") : Scenario == 2 ? TEXT("fails when initialized notification fails") : TEXT("fails initial catalog expiry without mid-session recovery");
			LatentIt(Description, FTimespan::FromSeconds(15), [this, Scenario](const FDoneDelegate& Done)
			{
				const TSharedRef<FMCPRecoveryTestServer> Server = MakeShared<FMCPRecoveryTestServer>();
				if (Scenario == 0)
				{
					Server->Catalog = TEXT("{\"tools\":[{\"name\":\"invalid\"},{\"name\":\"updated\",\"inputSchema\":{\"type\":\"object\"}}]}");
					Server->InitializeMetadata = TEXT("{\"com.example/instance\":{\"instanceId\":\"first\"}}");
					AddExpectedError(TEXT("skipping an invalid tool"), EAutomationExpectedErrorFlags::Contains, 1);
				}
				else if (Scenario == 1)
				{
					Server->Catalog = TEXT("{}");
				}
				Server->bFailInitialized = Scenario == 2;
				if (Scenario == 3)
				{
					Server->CatalogCode = EHttpServerResponseCodes::NotFound;
					AddExpectedError(TEXT("tools/list failed"), EAutomationExpectedErrorFlags::Contains, 1);
				}
				if (!TestTrue(TEXT("mock server starts"), Server->Start()))
				{
					Server->Stop();
					Done.Execute();
					return;
				}
				FMCP::FConfig Config;
				Config.Name = TEXT("InitialTest");
				Config.Transport = FMCP::FConfig::ETransport::StreamableHTTP;
				Config.ServerUrl = FString::Printf(TEXT("http://127.0.0.1:%u%s"), Server->Port, *Server->Path);
				const auto Future = MakeShared<TFuture<TValueOrError<TSharedPtr<FMCP>, FString>>>(FMCP::Create(Config));
				const double Deadline = FPlatformTime::Seconds() + 10.0;
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Scenario, Server, Future, Deadline, Done](float)
				{
					Server->Tick();
					if (!Future->IsReady() && FPlatformTime::Seconds() < Deadline)
					{
						return true;
					}
					if (TestTrue(TEXT("handshake completes before timeout"), Future->IsReady()))
					{
						auto Result = Future->Get();
						TestEqual(TEXT("expected handshake result"), Result.HasValue(), Scenario == 0);
						TestEqual(TEXT("no premature requests"), Server->PrematureRequestCount, 0);
						TestEqual(TEXT("one initialization"), Server->InitializationCount, 1);
						TestEqual(TEXT("catalog requested after successful notification"), Server->CatalogCount, Scenario == 2 ? 0 : 1);
						if (Result.HasValue())
						{
							TestEqual(TEXT("only valid tool counted"), Result.GetValue()->LastKnownToolCount, 1);
							const TSharedPtr<const FJsonObject> Metadata = Result.GetValue()->GetServerMetadata();
							const TSharedPtr<FJsonObject>* Instance = nullptr;
							TestTrue(TEXT("initialize metadata is kept"), Metadata.IsValid() && Metadata->TryGetObjectField(TEXT("com.example/instance"), Instance) && (*Instance)->GetStringField(TEXT("instanceId")) == TEXT("first"));
						}
					}
					Server->Stop();
					Done.Execute();
					return false;
				}));
			});
		}
	});

	// UE-415280: FHttpManager::Shutdown unbinds a pending request's completion delegate without firing it,
	// so the notifications/initialized promise must be owned by the toolset, not by that delegate.
	Describe(TEXT("InitializedNotificationOwnershipHTTP"), [this]()
	{
		for (int32 Scenario = 0; Scenario < 3; ++Scenario)
		{
			const FString Description = Scenario == 0 ? TEXT("keeps the promise when HTTP shutdown unbinds the completion delegate")
				: Scenario == 1 ? TEXT("resolves false once when the toolset is destroyed with the notification held")
				: TEXT("resolves false once when the request fails to start");
			LatentIt(Description, FTimespan::FromSeconds(15), [this, Scenario](const FDoneDelegate& Done)
			{
				const TSharedRef<FMCPRecoveryTestServer> Server = MakeShared<FMCPRecoveryTestServer>();
				Server->bHoldInitialized = true;
				if (!TestTrue(TEXT("mock server starts"), Server->Start()))
				{
					Server->Stop();
					Done.Execute();
					return;
				}
				FMCP::FConfig Config;
				Config.Name = TEXT("InitializedOwnershipTest");
				Config.Transport = FMCP::FConfig::ETransport::StreamableHTTP;
				Config.ServerUrl = Scenario == 2 ? FString() : FString::Printf(TEXT("http://127.0.0.1:%u%s"), Server->Port, *Server->Path);
				const TSharedRef<TSharedPtr<FMCP>> Toolset = MakeShared<TSharedPtr<FMCP>>(MakeShared<FMCP>(FMCP::FPrivateToken{}, Config));
				// The mock server only holds a notification that carries its session ID.
				(*Toolset)->StreamableSessionId = Server->SessionId;

				// Capture the notification request so the test can unbind its delegate the way FHttpRequestImpl::Shutdown does.
				const TSharedRef<FHttpRequestPtr> NotificationRequest = MakeShared<FHttpRequestPtr>();
				const FDelegateHandle AddedHandle = FHttpModule::Get().GetHttpManager().OnRequestAdded().AddLambda([NotificationRequest, Url = Config.ServerUrl](const FHttpRequestRef& Request)
				{
					if (!NotificationRequest->IsValid() && Request->GetURL() == Url)
					{
						*NotificationRequest = Request;
					}
				});
				const TSharedRef<TFuture<bool>> Future = MakeShared<TFuture<bool>>((*Toolset)->SendStreamableHTTPInitialized());
				FHttpModule::Get().GetHttpManager().OnRequestAdded().Remove(AddedHandle);

				const TSharedRef<double> LateCompletionUntil = MakeShared<double>(0.0);
				const double Deadline = FPlatformTime::Seconds() + 10.0;
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Scenario, Server, Toolset, NotificationRequest, Future, LateCompletionUntil, Deadline, Done](float)
				{
					Server->Tick();
					const bool bTimedOut = FPlatformTime::Seconds() >= Deadline;
					if (Scenario == 2)
					{
						if (!Future->IsReady() && !bTimedOut)
						{
							return true;
						}
						TestTrue(TEXT("failed request settles the future"), Future->IsReady() && !Future->Get());
						TestEqual(TEXT("failed request leaves no owned promise"), (*Toolset)->PendingNotifications.Num(), 0);
					}
					else if (*LateCompletionUntil == 0.0)
					{
						if (!Server->InitializedCallback && !bTimedOut)
						{
							return true;
						}
						if (!TestTrue(TEXT("server holds the notification"), (bool)Server->InitializedCallback && NotificationRequest->IsValid()))
						{
							Server->Stop();
							Done.Execute();
							return false;
						}
						if (Scenario == 0)
						{
							// Before the fix this destroyed the only reference to an unfulfilled TPromise and asserted.
							(*NotificationRequest)->OnProcessRequestComplete().Unbind();
							TestFalse(TEXT("unbinding does not settle the future"), Future->IsReady());
							TestEqual(TEXT("toolset still owns the promise"), (*Toolset)->PendingNotifications.Num(), 1);
						}
						Toolset->Reset();
						TestTrue(TEXT("destroying the toolset settles the future false"), Future->IsReady() && !Future->Get());
						if (Scenario == 1)
						{
							// Let the held notification complete after the promise was settled; it must be ignored.
							FMCPRecoveryTestServer::Respond(Server->InitializedCallback, EHttpServerResponseCodes::Accepted, FString());
							Server->InitializedCallback = nullptr;
							*LateCompletionUntil = FPlatformTime::Seconds() + 5.0;
							return true;
						}
					}
					else if (!EHttpRequestStatus::IsFinished((*NotificationRequest)->GetStatus()) && FPlatformTime::Seconds() < *LateCompletionUntil)
					{
						return true;
					}
					else
					{
						TestTrue(TEXT("late completion reaches the client"), EHttpRequestStatus::IsFinished((*NotificationRequest)->GetStatus()));
						TestTrue(TEXT("late completion does not change the result"), Future->IsReady() && !Future->Get());
					}
					Server->Stop();
					Done.Execute();
					return false;
				}));
			});
		}
	});

	Describe(TEXT("CatalogRecoveryGenerationHTTP"), [this]()
	{
		for (const bool bSessionless : {false, true})
		{
			LatentIt(bSessionless ? TEXT("rejects a stale successful catalog after sessionless recovery") : TEXT("rejects a stale successful catalog after a second recovery"), FTimespan::FromSeconds(15), [this, bSessionless](const FDoneDelegate& Done)
			{
				const TSharedRef<FMCPRecoveryTestServer> Server = MakeShared<FMCPRecoveryTestServer>();
				Server->bDoubleRecovery = true;
				AddExpectedError(TEXT("tools/call failed \\(HTTP 404"), EAutomationExpectedErrorFlags::Contains, 1);
				Server->bSessionless = bSessionless;
				AddExpectedError(TEXT("post-reinit tools/list failed"), EAutomationExpectedErrorFlags::Contains, 1);
				if (!TestTrue(TEXT("mock server starts"), Server->Start()))
				{
					Server->Stop();
					Done.Execute();
					return;
				}
				const TSharedRef<int32> CallbackCount = MakeShared<int32>(0);
				const TSharedRef<int32> ZeroCount = MakeShared<int32>(0);
				FMCP::FConfig Config;
				Config.Name = TEXT("GenerationTest");
				Config.ServerUrl = FString::Printf(TEXT("http://127.0.0.1:%u%s"), Server->Port, *Server->Path);
				Config.Transport = FMCP::FConfig::ETransport::StreamableHTTP;
				Config.OnMidSessionSchemaRefreshed = [CallbackCount, ZeroCount](bool bWentToZero) { ++*CallbackCount; *ZeroCount += bWentToZero ? 1 : 0; };
				const TSharedRef<FMCP> Toolset = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
				Toolset->StreamableSessionId = TEXT("session-a");
				Toolset->ApplyToolsListResult(ParseObject(TEXT("{\"result\":{\"tools\":[{\"name\":\"original\",\"inputSchema\":{}}]}}")), TEXT(""));
				const TSharedRef<TFuture<TSharedPtr<FJsonObject>>> First = MakeShared<TFuture<TSharedPtr<FJsonObject>>>(Toolset->SendStreamableHTTPRequest(TEXT("tools/call"), nullptr));
				const TSharedRef<TSharedPtr<TFuture<TSharedPtr<FJsonObject>>>> Second = MakeShared<TSharedPtr<TFuture<TSharedPtr<FJsonObject>>>>();
				const double Deadline = FPlatformTime::Seconds() + 10.0;
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Server, Toolset, First, Second, CallbackCount, ZeroCount, Deadline, Done](float)
				{
					Server->Tick();
					if (Server->HeldCatalogCallback && First->IsReady() && !Second->IsValid())
					{
						*Second = MakeShared<TFuture<TSharedPtr<FJsonObject>>>(Toolset->SendStreamableHTTPRequest(TEXT("tools/call"), nullptr));
					}
					if (*CallbackCount == 1 && Server->HeldCatalogCallback)
					{
						FMCPRecoveryTestServer::Respond(Server->HeldCatalogCallback, EHttpServerResponseCodes::Ok, FString::Printf(TEXT("{\"id\":%d,\"result\":{\"tools\":[]}}"), Server->HeldCatalogId));
						Server->HeldCatalogCallback = nullptr;
					}
					const bool bComplete = First->IsReady() && Second->IsValid() && (*Second)->IsReady() && *CallbackCount >= 1 && !Server->HeldCatalogCallback && Toolset->PendingRequests.IsEmpty();
					if (!bComplete && FPlatformTime::Seconds() < Deadline)
					{
						return true;
					}
					TestTrue(TEXT("two recoveries complete"), bComplete);
					if (bComplete)
					{
						TestFalse(TEXT("first replay consumes its session retry"), First->Get().IsValid());
						TestTrue(TEXT("fresh request succeeds after second recovery"), (*Second)->Get().IsValid());
					}
					TestEqual(TEXT("two initialization requests"), Server->InitializationCount, 2);
					TestEqual(TEXT("two catalog requests"), Server->CatalogCount, 2);
					TestEqual(TEXT("only current catalog notifies owner"), *CallbackCount, 1);
					TestEqual(TEXT("no stale zero transition"), *ZeroCount, 0);
					TestEqual(TEXT("current tool count retained"), Toolset->LastKnownToolCount, 1);
					const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
					TestTrue(TEXT("current catalog retained"), Toolset->CachedSchema.GetJsonObject()->TryGetArrayField(TEXT("tools"), Tools) && Tools && Tools->Num() > 0 && (*Tools)[0]->AsObject()->GetStringField(TEXT("name")) == TEXT("GenerationTest.updated"));
					Server->Stop();
					Done.Execute();
					return false;
				}));
			});
		}
	});

	Describe(TEXT("SessionRecoveryHTTP"), [this]()
	{
		for (int32 Scenario = 0; Scenario < 11; ++Scenario)
		{
			const FString Description = Scenario == 0 ? TEXT("refreshes changed tools and replays a late old-session failure") : Scenario == 1 ? TEXT("preserves tools after an invalid catalog") : Scenario == 2 ? TEXT("preserves tools after catalog HTTP failure without another reinitialization") : Scenario == 3 ? TEXT("reports a valid transition to zero tools") : Scenario == 4 ? TEXT("preserves tools after a catalog JSON-RPC error") : Scenario == 5 ? TEXT("fails queued requests when initialized notification fails") : Scenario == 6 ? TEXT("fails queued requests when initialize fails") : Scenario == 7 ? TEXT("ignores a late old-session success during initialization") : Scenario == 8 ? TEXT("refreshes the catalog once after authentication during reinitialization") : Scenario == 9 ? TEXT("replays a late expired-session failure after sessionless recovery") : TEXT("retains a replacement session that differs only by letter case");
			LatentIt(Description, FTimespan::FromSeconds(15), [this, Scenario](const FDoneDelegate& Done)
			{
				const TSharedRef<FMCPRecoveryTestServer> Server = MakeShared<FMCPRecoveryTestServer>();
				Server->bHoldLateFailure = Scenario == 0 || Scenario == 7 || Scenario == 5 || Scenario == 6 || Scenario == 9 || Scenario == 10;
				Server->bSessionless = Scenario == 9;
				Server->bCaseOnlyReplacement = Scenario == 10;
				Server->bLateSuccess = Scenario == 7;
				Server->bRejectInitializeOnce = Scenario == 8;
				Server->bFailInitialized = Scenario == 5;
				Server->bFailInitialize = Scenario == 6;
				if (Scenario == 0)
				{
					Server->InitializeMetadata = TEXT("{\"com.example/instance\":{\"instanceId\":\"second\"}}");
				}
				if ((Scenario == 5 || Scenario == 6))
				{
					AddExpectedError(TEXT("session reinit failed"), EAutomationExpectedErrorFlags::Contains, 1);
				}
				if (Scenario == 6)
				{
					AddExpectedError(TEXT("initialize failed"), EAutomationExpectedErrorFlags::Contains, 1);
				}
				if (Scenario == 1)
				{
					Server->Catalog = TEXT("{\"tools\":[{\"name\":\"invalid\"}]}");
					AddExpectedError(TEXT("post-reinit tools/list returned an invalid result"), EAutomationExpectedErrorFlags::Contains, 1);
				}
				else if (Scenario == 2)
				{
					Server->CatalogCode = EHttpServerResponseCodes::NotFound;
					AddExpectedError(TEXT("tools/list failed \\(HTTP 404"), EAutomationExpectedErrorFlags::Contains, 1);
					AddExpectedError(TEXT("post-reinit tools/list failed"), EAutomationExpectedErrorFlags::Contains, 1);
				}
				else if (Scenario == 3)
				{
					Server->Catalog = TEXT("{\"tools\":[]}");
					AddExpectedError(TEXT("tools/list returned zero tools"), EAutomationExpectedErrorFlags::Contains, 1);
				}
				else if (Scenario == 4)
				{
					Server->Catalog = TEXT("null,\"error\":{\"code\":-32603}");
					AddExpectedError(TEXT("post-reinit tools/list failed"), EAutomationExpectedErrorFlags::Contains, 1);
				}
				if (!TestTrue(TEXT("mock server starts"), Server->Start()))
				{
					Server->Stop();
					Done.Execute();
					return;
				}
				const TSharedRef<int32> CallbackCount = MakeShared<int32>(0);
				const TSharedRef<bool> WentToZero = MakeShared<bool>(false);
				const TSharedRef<int32> ReconnectCount = MakeShared<int32>(0);
				const FString OriginalEditorConfig = GEditorPerProjectIni;
				if (Scenario == 8)
				{
					GEditorPerProjectIni = FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("MCPRecoveryOAuth-")) + FGuid::NewGuid().ToString() + TEXT(".ini");
				}
				FMCP::FConfig Config;
				Config.Name = TEXT("RecoveryTest");
				Config.ServerUrl = FString::Printf(TEXT("http://127.0.0.1:%u%s"), Server->Port, *Server->Path);
				Config.Transport = FMCP::FConfig::ETransport::StreamableHTTP;
				Config.OnReconnectRequested = [ReconnectCount]() { ++*ReconnectCount; };
				Config.OnMidSessionSchemaRefreshed = [CallbackCount, WentToZero](bool bWentToZero) { ++*CallbackCount; *WentToZero = bWentToZero; };
				const TSharedRef<FMCP> Toolset = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
				Toolset->StreamableSessionId = TEXT("session-a");
				Toolset->ServerMetadata = ParseObject(TEXT("{\"com.example/instance\":{\"instanceId\":\"first\"}}"));
				if (Scenario == 8)
				{
					Toolset->AccessToken = TEXT("expired-token");
					Toolset->RefreshToken = TEXT("refresh-token");
					Toolset->OAuthTokenEndpoint = Config.ServerUrl;
				}

				Toolset->ApplyToolsListResult(ParseObject(TEXT("{\"result\":{\"tools\":[{\"name\":\"original\",\"inputSchema\":{\"type\":\"object\"}}]}}")), TEXT(""));
				const TSharedPtr<FJsonObject> OriginalSchema = Toolset->CachedSchema.GetJsonObject();
				const TSharedRef<TFuture<TSharedPtr<FJsonObject>>> First = MakeShared<TFuture<TSharedPtr<FJsonObject>>>(Toolset->SendStreamableHTTPRequest(TEXT("tools/call"), nullptr));
				const TSharedRef<TFuture<TSharedPtr<FJsonObject>>> Second = MakeShared<TFuture<TSharedPtr<FJsonObject>>>(Toolset->SendStreamableHTTPRequest(TEXT("tools/call"), nullptr));
				const double Deadline = FPlatformTime::Seconds() + 10.0;
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Scenario, Server, Toolset, CallbackCount, WentToZero, ReconnectCount, OriginalEditorConfig, OriginalSchema, First, Second, Deadline, Done](float)
				{
					Server->Tick();
					if ((Scenario == 5 || Scenario == 6) && *ReconnectCount == 1 && Server->LateFailureCallback)
					{
						FMCPRecoveryTestServer::Respond(Server->LateFailureCallback, EHttpServerResponseCodes::NotFound, TEXT("{\"error\":{\"code\":-32600}}"));
						Server->LateFailureCallback = nullptr;
					}
					const bool bComplete = ((Scenario != 5 && Scenario != 6) || *ReconnectCount == 1) && First->IsReady() && Second->IsReady() && ((Scenario == 5 || Scenario == 6) || Server->CatalogCount > 0) && Toolset->PendingRequests.Num() == 0;
					if (!bComplete && FPlatformTime::Seconds() < Deadline)
					{
						return true;
					}
					TestTrue(TEXT("recovery completes before timeout"), bComplete);
					if (bComplete)
					{
						TestEqual(TEXT("first request result"), First->Get().IsValid(), (Scenario != 5 && Scenario != 6));
						TestEqual(TEXT("second request result"), Second->Get().IsValid(), (Scenario != 5 && Scenario != 6));
						TestEqual(TEXT("initialization request count"), Server->InitializationCount, Scenario == 8 ? 2 : 1);
						TestEqual(TEXT("token refresh count"), Server->TokenRefreshCount, Scenario == 8 ? 1 : 0);
						TestEqual(TEXT("catalog refresh count"), Server->CatalogCount, (Scenario == 5 || Scenario == 6) ? 0 : 1);
						const int32 InitializeIndex = Server->Methods.Find(TEXT("initialize"));
						const int32 InitializedIndex = Server->Methods.Find(TEXT("notifications/initialized"));
						const int32 CatalogIndex = Server->Methods.Find(TEXT("tools/list"));
						if ((Scenario != 5 && Scenario != 6))
						{
							TestTrue(TEXT("initialize precedes notification and catalog"), InitializeIndex >= 0 && InitializedIndex > InitializeIndex && CatalogIndex > InitializedIndex);
						}
						TestEqual(TEXT("no requests before initialized completion"), Server->PrematureRequestCount, 0);
						TestEqual(TEXT("requests use the replacement session header"), Server->WrongSessionCount, 0);
						TestEqual(TEXT("replayed request count"), Server->ReplayedCallCount, (Scenario == 5 || Scenario == 6) ? 0 : Scenario == 7 ? 1 : 2);
						TestEqual(TEXT("healthy replacement session retained"), Toolset->StreamableSessionId, (Scenario == 5 || Scenario == 6 || Scenario == 9) ? FString() : FString(Scenario == 10 ? TEXT("SESSION-A") : TEXT("session-b")));
						TestFalse(TEXT("reinitialization completes"), Toolset->bSessionReinitInFlight);
						TestEqual(TEXT("owner reconnect requested after recovery failure"), *ReconnectCount, (Scenario == 5 || Scenario == 6) ? 1 : 0);
						TestEqual(TEXT("recovery queue drained"), Toolset->PendingRecoveryRetries.Num(), 0);
						if (Scenario == 0 || Scenario == 9)
						{
							const TSharedPtr<FJsonObject>* Instance = nullptr;
							const bool bHasInstance = Toolset->ServerMetadata.IsValid() && Toolset->ServerMetadata->TryGetObjectField(TEXT("com.example/instance"), Instance);
							TestTrue(TEXT("reinitialization replaces the initialize metadata"), Scenario == 0 ? bHasInstance && (*Instance)->GetStringField(TEXT("instanceId")) == TEXT("second") : !Toolset->ServerMetadata.IsValid());
						}
						if (Scenario == 0 || Scenario == 3 || Scenario == 7 || Scenario == 8 || Scenario == 9 || Scenario == 10)
						{
							TestTrue(TEXT("catalog schema replaced"), Toolset->CachedSchema.GetJsonObject() != OriginalSchema);
							TestEqual(TEXT("one schema callback"), *CallbackCount, 1);
							TestEqual(TEXT("accepted tool count"), Toolset->LastKnownToolCount, Scenario == 3 ? 0 : 1);
							if (Scenario == 0 || Scenario == 7)
							{
								const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
								TestTrue(TEXT("updated tool appears in schema"), Toolset->CachedSchema.GetJsonObject()->TryGetArrayField(TEXT("tools"), Tools) && Tools && Tools->Num() > 0 && (*Tools)[0]->AsObject()->GetStringField(TEXT("name")) == TEXT("RecoveryTest.updated"));
							}
							TestEqual(TEXT("zero transition flag"), *WentToZero, Scenario == 3);
						}
						else
						{
							TestTrue(TEXT("previous catalog retained"), Toolset->CachedSchema.GetJsonObject() == OriginalSchema);
							TestEqual(TEXT("no schema callback"), *CallbackCount, 0);
						}
					}
					Server->Stop();
					if (Scenario == 8)
					{
						const FString TestConfig = GEditorPerProjectIni;
						GEditorPerProjectIni = OriginalEditorConfig;
						GConfig->UnloadFile(TestConfig);
						IFileManager::Get().Delete(*TestConfig);
					}
					Done.Execute();
					return false;
				}));
			});
		}
	});

	// A modal refusal is terminal, even when it proves that execution never started.
	Describe(TEXT("ModalRefusalHTTP"), [this]()
	{
		for (int32 Scenario = 0; Scenario < 2; ++Scenario)
		{
			const FString Description = Scenario == 0 ? TEXT("returns a refusal with proof without waiting or resending") : TEXT("returns an isError result without the proof and never resends it");
			LatentIt(Description, FTimespan::FromSeconds(15), [this, Scenario](const FDoneDelegate& Done)
			{
				const TSharedRef<FMCPRecoveryTestServer> Server = MakeShared<FMCPRecoveryTestServer>();
				Server->SessionId = TEXT("session-b");
				Server->bInitialized = true;
				Server->RefusalsRemaining = 1;
				Server->bOmitRefusalProof = Scenario == 1;
				if (!TestTrue(TEXT("mock server starts"), Server->Start()))
				{
					Server->Stop();
					Done.Execute();
					return;
				}
				FMCP::FConfig Config;
				Config.Name = TEXT("ModalRefusalTest");
				Config.ServerUrl = FString::Printf(TEXT("http://127.0.0.1:%u%s"), Server->Port, *Server->Path);
				Config.Transport = FMCP::FConfig::ETransport::StreamableHTTP;
				const TSharedRef<FMCP> Toolset = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
				Toolset->StreamableSessionId = Server->SessionId;
				const TSharedRef<TFuture<TValueOrError<FString, FString>>> Result = MakeShared<TFuture<TValueOrError<FString, FString>>>(
					Toolset->ExecuteToolInternal(TEXT("effect"), TEXT("{}"), UE::ToolsetRegistry::FToolCallContext()));
				const double Deadline = FPlatformTime::Seconds() + 10.0;
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Server, Toolset, Result, Deadline, Done,
					ObservationEndsAt = 0.0, FreshResult = TSharedPtr<TFuture<TValueOrError<FString, FString>>>()](float) mutable
				{
					Server->Tick();
					if (ObservationEndsAt == 0.0 && !Result->IsReady() && FPlatformTime::Seconds() < Deadline)
					{
						return true;
					}
					if (ObservationEndsAt == 0.0 && TestTrue(TEXT("the call completes before timeout"), Result->IsReady()))
					{
						TestEqual(TEXT("method log"), FString::Join(Server->Methods, TEXT(",")), FString(TEXT("tools/call")));
						TestEqual(TEXT("executed calls"), Server->ReplayedCallCount, 0);
						if (TestTrue(TEXT("the call fails"), Result->Get().HasError()))
						{
							TestTrue(TEXT("the caller receives the server's text"), Result->Get().GetError().Contains(TEXT("Not run: a modal dialog is open.")));
						}
						// Keep servicing both ends beyond the former polling interval to catch delayed sends.
						ObservationEndsAt = FPlatformTime::Seconds() + 0.6;
						return true;
					}
					if (ObservationEndsAt > 0.0)
					{
						if (FPlatformTime::Seconds() < ObservationEndsAt)
						{
							return true;
						}
						if (!FreshResult.IsValid())
						{
							TestEqual(TEXT("no later request is sent after refusal"), FString::Join(Server->Methods, TEXT(",")), FString(TEXT("tools/call")));
							TestEqual(TEXT("no call executes after refusal"), Server->ReplayedCallCount, 0);
							FreshResult = MakeShared<TFuture<TValueOrError<FString, FString>>>(Toolset->ExecuteToolInternal(TEXT("effect"), TEXT("{}"), UE::ToolsetRegistry::FToolCallContext()));
						}
						if (!FreshResult->IsReady() && FPlatformTime::Seconds() < Deadline)
						{
							return true;
						}
						if (TestTrue(TEXT("the fresh call completes before timeout"), FreshResult->IsReady()))
						{
							TestTrue(TEXT("the fresh call succeeds"), FreshResult->Get().HasValue());
						}
						TestEqual(TEXT("only the fresh call executes"), Server->ReplayedCallCount, 1);
						TestEqual(TEXT("only two caller requests are sent"), FString::Join(Server->Methods, TEXT(",")), FString(TEXT("tools/call,tools/call")));
					}
					Server->Stop();
					Done.Execute();
					return false;
				}));
			});
		}
	});

	// Initial requests need an explicit session-expiry signal because a bare 404 can indicate an incorrect endpoint.
	Describe(TEXT("IsSessionExpired"), [this]()
	{
		It(TEXT("holds new requests until session reinitialization completes"), [this]()
		{
			FMCP::FConfig Config;
			const TSharedRef<FMCP> Toolset = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
			Toolset->bSessionReinitInFlight = true;
			const int32 OriginalRequestId = Toolset->NextRequestId;
			const TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise = MakeShared<TPromise<TSharedPtr<FJsonObject>>>();
			Toolset->FireStreamableHTTPRequest(TEXT("tools/call"), nullptr, Promise, true, true);
			TestEqual(TEXT("one queued request"), Toolset->PendingRecoveryRetries.Num(), 1);
			TestEqual(TEXT("no HTTP request ID allocated"), Toolset->NextRequestId, OriginalRequestId);
			TestEqual(TEXT("no pending HTTP request"), Toolset->PendingRequests.Num(), 0);
			Toolset->DrainRecoveryRetries(FMCP::ERetryKind::Session, false);
		});

		It(TEXT("queues concurrent expired requests while the current session ID is cleared"), [this]()
		{
			FMCP::FConfig Config;
			const TSharedRef<FMCP> Toolset = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
			Toolset->bSessionReinitInFlight = true;
			Toolset->StreamableSessionId.Reset();
			const TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise = MakeShared<TPromise<TSharedPtr<FJsonObject>>>();
			Toolset->PendingRequests.Add(6, Promise);
			TestTrue(TEXT("expired request joins recovery"), Toolset->TryEnqueueRecoveryRetry(404, -32600, false, true, true, 6, TEXT("tools/call"), nullptr, Promise, true, TEXT("session-a")));
			TestFalse(TEXT("request leaves pending map"), Toolset->PendingRequests.Contains(6));
			TestEqual(TEXT("one queued session retry"), Toolset->PendingRecoveryRetries.Num(), 1);
			TestTrue(TEXT("session reinitialization remains in flight"), Toolset->bSessionReinitInFlight);
			Toolset->DrainRecoveryRetries(FMCP::ERetryKind::Session, false);
		});

		It(TEXT("recovers an editor unknown session response when a session ID exists"), [this]()
		{
			const TArray<uint8> Body = Utf8Bytes(TEXT("{\"jsonrpc\":\"2.0\",\"id\":6,\"error\":{\"code\":-32600,\"message\":\"Unknown session id 'expired' for 'tools/call'; client should reinitialize\"}}"));
			const FMCP::FFailedResponseBody FailedBody = FMCP::ParseFailedResponseBody(Body);
			TestTrue(TEXT("editor session expiry"), FMCP::IsSessionExpired(404, FailedBody.JsonRpcErrorCode, FailedBody.bSessionNotFound, true));
			TestFalse(TEXT("initial request has no session"), FMCP::IsSessionExpired(404, FailedBody.JsonRpcErrorCode, FailedBody.bSessionNotFound, false));
		});

		It(TEXT("recovers a session HTTP 404 regardless of its response body"), [this]()
		{
			TestTrue(TEXT("empty body with session"), FMCP::IsSessionExpired(404, 0, false, true));
			TestTrue(TEXT("other error with session"), FMCP::IsSessionExpired(404, -32601, false, true));
			TestFalse(TEXT("initial HTTP 404"), FMCP::IsSessionExpired(404, 0, false, false));
			TestFalse(TEXT("server error with session"), FMCP::IsSessionExpired(500, 0, false, true));
			TestFalse(TEXT("connection failure with session"), FMCP::IsSessionExpired(0, 0, false, true));
		});

		It(TEXT("matches 404 + -32000 together"), [this]()
		{
			TestTrue(TEXT("both signals"), FMCP::IsSessionExpired(404, -32000, false));
		});

		It(TEXT("matches 404 + plain-text session-not-found body"), [this]()
		{
			// A gateway's observed response: 404 with a plain-text body, so no JSON-RPC code is parsed.
			TestTrue(TEXT("404 + body flag"), FMCP::IsSessionExpired(404, 0, true));
		});

		It(TEXT("matches when both signals are present"), [this]()
		{
			TestTrue(TEXT("404 + -32000 + body flag"), FMCP::IsSessionExpired(404, -32000, true));
		});

		It(TEXT("rejects 404 with any other JSON-RPC error code"), [this]()
		{
			TestFalse(TEXT("404 + 0"),      FMCP::IsSessionExpired(404, 0, false));
			TestFalse(TEXT("404 + -32601"), FMCP::IsSessionExpired(404, -32601, false)); // method not found
		});

		It(TEXT("rejects -32000 paired with any non-404 HTTP code"), [this]()
		{
			TestFalse(TEXT("200 + -32000"), FMCP::IsSessionExpired(200, -32000, false));
			TestFalse(TEXT("500 + -32000"), FMCP::IsSessionExpired(500, -32000, false));
		});

		It(TEXT("rejects a session-not-found body paired with any non-404 HTTP code"), [this]()
		{
			TestFalse(TEXT("200 + body flag"), FMCP::IsSessionExpired(200, 0, true));
			TestFalse(TEXT("500 + body flag"), FMCP::IsSessionExpired(500, 0, true));
		});

		It(TEXT("rejects unrelated failures"), [this]()
		{
			TestFalse(TEXT("0 + 0"),        FMCP::IsSessionExpired(0, 0, false));
			TestFalse(TEXT("401 + 0"),      FMCP::IsSessionExpired(401, 0, false));
		});
	});

	// -------------------------------------------------------------------------
	// OAuth callback port selection. Non-zero = bind the one allowlisted port;
	// zero = auto-scan the ephemeral range.
	// -------------------------------------------------------------------------
	Describe(TEXT("AllocateOAuthPort"), [this]()
	{
		It(TEXT("rejects an occupied fixed port and binds it after release"), [this]()
		{
			ISocketSubsystem* const SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
			if (!TestNotNull(TEXT("Socket subsystem available"), SocketSubsystem))
			{
				return;
			}
			FUniqueSocket Socket = SocketSubsystem->CreateUniqueSocket(NAME_Stream, TEXT("OAuth callback regression"), NAME_None);
			if (!TestTrue(TEXT("Socket created"), Socket.IsValid()))
			{
				return;
			}
			Socket->SetReuseAddr(false);
			const TSharedRef<FInternetAddr> Address = SocketSubsystem->CreateInternetAddr();
			Address->SetLoopbackAddress();
			Address->SetPort(0);
			if (!TestTrue(TEXT("Socket bound"), Socket->Bind(*Address)) || !TestTrue(TEXT("Socket listening"), Socket->Listen(1)))
			{
				return;
			}
			Socket->GetAddress(*Address);
			FMCP::FConfig Config;
			Config.OAuthCallbackPort = Address->GetPort();
			const TSharedRef<FMCP> Toolset = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
			AddExpectedError(TEXT("HttpListener unable to bind"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("failed to start listening"), EAutomationExpectedErrorFlags::Contains, 1);
			Toolset->AllocateOAuthPort();
			TestEqual(TEXT("Occupied port is rejected"), Toolset->OAuthLocalPort, 0);
			TestFalse(TEXT("Occupied port has no router"), Toolset->OAuthRouter.IsValid());
			Socket.Reset();
			Toolset->AllocateOAuthPort();
			TestEqual(TEXT("Released fixed port is selected"), Toolset->OAuthLocalPort, Config.OAuthCallbackPort);
			TestTrue(TEXT("Released port has a router"), Toolset->OAuthRouter.IsValid());
			Socket = SocketSubsystem->CreateUniqueSocket(NAME_Stream, TEXT("OAuth callback retry regression"), NAME_None);
			if (!TestTrue(TEXT("Retry socket created"), Socket.IsValid()))
			{
				return;
			}
			Socket->SetReuseAddr(false);
			Address->SetPort(0);
			if (!TestTrue(TEXT("Retry socket bound"), Socket->Bind(*Address)) || !TestTrue(TEXT("Retry socket listening"), Socket->Listen(1)))
			{
				return;
			}
			Socket->GetAddress(*Address);
			Toolset->Config.OAuthCallbackPort = Address->GetPort();
			AddExpectedError(TEXT("HttpListener unable to bind"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("failed to start listening"), EAutomationExpectedErrorFlags::Contains, 1);
			Toolset->AllocateOAuthPort();
			TestEqual(TEXT("Failed retry clears the previous port"), Toolset->OAuthLocalPort, 0);
			TestFalse(TEXT("Failed retry clears the previous router"), Toolset->OAuthRouter.IsValid());
		});
	});

	Describe(TEXT("OAuthRegisteredCallbackPort"), [this]()
	{
		for (int32 Scenario = 0; Scenario < 4; ++Scenario)
		{
			const TCHAR* const Names[] = { TEXT("replaces a cached dynamic client after port fallback"), TEXT("keeps a cached dynamic client on its registered port"), TEXT("replaces a legacy cached client without a registered port"), TEXT("keeps a configured client when loading a dynamic cache") };
			It(Names[Scenario], [this, Scenario]()
			{
				const FString OriginalEditorConfig = GEditorPerProjectIni;
				GEditorPerProjectIni = FPaths::Combine(FPaths::RootDir(), TEXT(".sandbox"), TEXT("OAuthRedirect-")) + FGuid::NewGuid().ToString() + TEXT(".ini");
				GConfig->Add(GEditorPerProjectIni, FConfigFile());
				FMCP::FConfig Config;
				Config.Name = TEXT("OAuthRedirectTest");
				const TSharedRef<FMCP> Registered = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
				Registered->Config.OAuthClientId = TEXT("registered-client");
				Registered->bClientIdFromDynamicRegistration = true;
				Registered->OAuthRegisteredPort = 49152;
				Registered->SaveTokensToConfig();
				TestTrue(TEXT("registration cache is written to disk"), IFileManager::Get().FileExists(*GEditorPerProjectIni));
				GConfig->UnloadFile(GEditorPerProjectIni);
				GConfig->LoadFile(GEditorPerProjectIni);
				if (Scenario == 2)
				{
					GConfig->RemoveKey(*FMCP::GetOAuthConfigSection(Config.Name), TEXT("RegisteredCallbackPort"), GEditorPerProjectIni);
				}
				if (Scenario == 3)
				{
					Config.OAuthClientId = TEXT("configured-client");
				}
				const TSharedRef<FMCP> Restored = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
				Restored->LoadTokensFromConfig();
				TestEqual(TEXT("registered callback port reloads with the dynamic client"), Restored->OAuthRegisteredPort, Scenario >= 2 ? 0 : 49152);
				Restored->OAuthLocalPort = Scenario == 1 ? 49152 : 49153;
				Restored->ResetOAuthClientForPortChange();
				const bool ShouldReplace = Scenario == 0 || Scenario == 2;
				TestEqual(TEXT("client identity follows registration port"), Restored->Config.OAuthClientId, FString(ShouldReplace ? TEXT("") : Scenario == 3 ? TEXT("configured-client") : TEXT("registered-client")));
				TestEqual(TEXT("dynamic ownership follows retained client"), Restored->bClientIdFromDynamicRegistration, Scenario == 1);
				if (ShouldReplace)
				{
					GConfig->UnloadFile(GEditorPerProjectIni);
					GConfig->LoadFile(GEditorPerProjectIni);
					const TSharedRef<FMCP> Reloaded = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
					Reloaded->LoadTokensFromConfig();
					TestTrue(TEXT("obsolete client is removed from the persistent cache"), Reloaded->Config.OAuthClientId.IsEmpty());
				}
				GConfig->UnloadFile(GEditorPerProjectIni);
				IFileManager::Get().Delete(*GEditorPerProjectIni);
				GEditorPerProjectIni = OriginalEditorConfig;
			});
		}
	});

	Describe(TEXT("UseFixedOAuthPort"), [this]()
	{
		It(TEXT("treats a non-zero port as fixed"), [this]()
		{
			TestTrue(TEXT("allowlisted port"), FMCP::UseFixedOAuthPort(53682));
		});

		It(TEXT("treats zero as auto-scan"), [this]()
		{
			TestFalse(TEXT("auto-scan"), FMCP::UseFixedOAuthPort(0));
		});
	});

	// -------------------------------------------------------------------------
	// A failed response body is parsed once: error.code drives session recovery, and only a
	// JSON-RPC 2.0 error object is passed on so the caller sees the server's message.
	// -------------------------------------------------------------------------
	Describe(TEXT("ParseFailedResponseBody"), [this]()
	{
		struct FCase
		{
			const TCHAR* Name;
			const TCHAR* Body;
			int32 Code;
			bool bResponse;
			bool bSessionNotFound;
		};
		const FCase Cases[] =
		{
			{ TEXT("JSON-RPC 2.0 error"), TEXT(R"({"jsonrpc":"2.0","id":1,"error":{"code":-32000,"message":"Session not found."}})"), -32000, true, true },
			{ TEXT("error without code"), TEXT(R"({"jsonrpc":"2.0","id":1,"error":{"message":"Cryptic."}})"), 0, true, false },
			{ TEXT("error without jsonrpc 2.0"), TEXT(R"({"error":{"code":-32603,"message":"Gateway failure."}})"), -32603, false, false },
			{ TEXT("success response"), TEXT(R"({"jsonrpc":"2.0","id":1,"result":{}})"), 0, false, false },
			{ TEXT("proxy HTML page"), TEXT("<html><body>502 Bad Gateway</body></html>"), 0, false, false },
			{ TEXT("malformed JSON"), TEXT("not json"), 0, false, false },
			{ TEXT("empty body"), TEXT(""), 0, false, false },
		};
		for (const FCase& Case : Cases)
		{
			It(FString::Printf(TEXT("parses %s"), Case.Name), [this, Case]()
			{
				const FMCP::FFailedResponseBody FailedBody = FMCP::ParseFailedResponseBody(Utf8Bytes(Case.Body));
				TestEqual(TEXT("code"), FailedBody.JsonRpcErrorCode, Case.Code);
				TestEqual(TEXT("response passed to the caller"), FailedBody.ErrorResponse.IsValid(), Case.bResponse);
				TestEqual(TEXT("session not found"), FailedBody.bSessionNotFound, Case.bSessionNotFound);
			});
		}
	});

	// -------------------------------------------------------------------------
	// Failed-request log excerpt: gives upstream call failures a diagnostic
	// trail (status/reason) in the log.
	// -------------------------------------------------------------------------
	Describe(TEXT("TruncatedBodyForLog"), [this]()
	{
		auto ToBody = [](const char* Text) -> TArray<uint8>
		{
			const int32 Len = static_cast<int32>(FCStringAnsi::Strlen(Text));
			return TArray<uint8>(reinterpret_cast<const uint8*>(Text), Len);
		};

		It(TEXT("returns a placeholder for an empty body"), [this]()
		{
			TestEqual(TEXT("no body"), FMCP::TruncatedBodyForLog(TArray<uint8>()), TEXT("<no body>"));
		});

		It(TEXT("returns the full body when under the cap"), [this, ToBody]()
		{
			const TArray<uint8> Body = ToBody("unknown client_id");
			TestEqual(TEXT("full body"), FMCP::TruncatedBodyForLog(Body), TEXT("unknown client_id"));
		});

		It(TEXT("truncates a body over the cap and marks it truncated"), [this]()
		{
			TArray<uint8> Body;
			Body.Init('x', FMCP::MaxLogBodyBytes + 500);

			const FString Result = FMCP::TruncatedBodyForLog(Body);
			TestTrue(TEXT("marked truncated"), Result.EndsWith(TEXT("...(truncated)")));

			FString ExpectedPrefix;
			for (int32 Index = 0; Index < FMCP::MaxLogBodyBytes; ++Index)
			{
				ExpectedPrefix.AppendChar(TEXT('x'));
			}
			TestEqual(TEXT("kept exactly the cap's worth of the body"),
				Result.LeftChop(FString(TEXT("...(truncated)")).Len()), ExpectedPrefix);
		});

		It(TEXT("does not mark a body exactly at the cap as truncated"), [this]()
		{
			TArray<uint8> Body;
			Body.Init('x', FMCP::MaxLogBodyBytes);

			const FString Result = FMCP::TruncatedBodyForLog(Body);
			TestFalse(TEXT("not marked truncated"), Result.EndsWith(TEXT("...(truncated)")));
			TestEqual(TEXT("full body kept"), Result.Len(), FMCP::MaxLogBodyBytes);
		});

		It(TEXT("does not crash when the cut splits a multi-byte UTF-8 sequence"), [this]()
		{
			TArray<uint8> Body;
			Body.Init('a', FMCP::MaxLogBodyBytes - 1);
			// A 3-byte UTF-8 sequence (the euro sign) straddling the cap boundary: its first byte
			// lands at the last kept position, the other two are cut off.
			Body.Add(0xE2);
			Body.Add(0x82);
			Body.Add(0xAC);
			Body.Add('b'); // a few trailing bytes past the cap, also dropped

			const FString Result = FMCP::TruncatedBodyForLog(Body);
			TestTrue(TEXT("marked truncated"), Result.EndsWith(TEXT("...(truncated)")));
			// The exact mangled tail character is unspecified (a split sequence is accepted, not
			// corrected) - this only asserts the function returns cleanly instead of crashing.
		});
	});

	// -------------------------------------------------------------------------
	// SSE framing - events end at "\n\n" (LF) or "\r\n\r\n" (CRLF), whichever
	// appears first. The extractor mutates the buffer; partial events stay put.
	// -------------------------------------------------------------------------
	Describe(TEXT("ExtractSSEEventBlock"), [this]()
	{
		It(TEXT("pops successive LF-delimited events and drains the buffer"), [this]()
		{
			FString Buffer = TEXT("data: one\n\ndata: two\n\n");
			FString Block;
			TestTrue (TEXT("first extracted"),  FMCP::ExtractSSEEventBlock(Buffer, Block));
			TestEqual(TEXT("first block"),      Block, TEXT("data: one"));
			TestTrue (TEXT("second extracted"), FMCP::ExtractSSEEventBlock(Buffer, Block));
			TestEqual(TEXT("second block"),     Block, TEXT("data: two"));
			TestFalse(TEXT("buffer drained"),   FMCP::ExtractSSEEventBlock(Buffer, Block));
		});

		It(TEXT("accepts CRLF-delimited events"), [this]()
		{
			FString Buffer = TEXT("data: one\r\n\r\ndata: two\r\n\r\n");
			FString Block;
			TestTrue (TEXT("first extracted"),  FMCP::ExtractSSEEventBlock(Buffer, Block));
			TestEqual(TEXT("first block"),      Block, TEXT("data: one"));
			TestTrue (TEXT("second extracted"), FMCP::ExtractSSEEventBlock(Buffer, Block));
		});

		It(TEXT("leaves a partial event in the buffer until terminated"), [this]()
		{
			FString Buffer = TEXT("data: partial");
			FString Block;
			TestFalse(TEXT("no event yet"),     FMCP::ExtractSSEEventBlock(Buffer, Block));
			TestEqual(TEXT("buffer untouched"), Buffer, TEXT("data: partial"));
		});
	});

	// -------------------------------------------------------------------------
	// Per WHATWG SSE 9.2, multiple `data:` lines within a single event concatenate with LF.
	// -------------------------------------------------------------------------
	Describe(TEXT("ParseSSEEventBlock"), [this]()
	{
		It(TEXT("defaults the event type to \"message\""), [this]()
		{
			FString EventType, EventData;
			TestTrue (TEXT("parsed"),       FMCP::ParseSSEEventBlock(TEXT("data: hello"), EventType, EventData));
			TestEqual(TEXT("default type"), EventType, TEXT("message"));
			TestEqual(TEXT("data body"),    EventData, TEXT("hello"));
		});

		It(TEXT("concatenates multi-line data: fields with LF (regression)"), [this]()
		{
			FString EventType, EventData;
			const FString Block = TEXT("data: {\"part1\":\ndata: \"value\"}");
			TestTrue (TEXT("parsed"), FMCP::ParseSSEEventBlock(Block, EventType, EventData));
			TestEqual(TEXT("multi-line concatenated"),
				EventData, TEXT("{\"part1\":\n\"value\"}"));
		});

		It(TEXT("captures the event: field"), [this]()
		{
			FString EventType, EventData;
			const FString Block = TEXT("event: endpoint\ndata: /message?sessionId=abc");
			TestTrue (TEXT("parsed"),     FMCP::ParseSSEEventBlock(Block, EventType, EventData));
			TestEqual(TEXT("event type"), EventType, TEXT("endpoint"));
			TestEqual(TEXT("event data"), EventData, TEXT("/message?sessionId=abc"));
		});

		It(TEXT("ignores id:, retry:, and comment lines"), [this]()
		{
			FString EventType, EventData;
			const FString Block = TEXT(": comment\nid: 42\nretry: 1000\ndata: payload");
			TestTrue (TEXT("parsed"),                FMCP::ParseSSEEventBlock(Block, EventType, EventData));
			TestEqual(TEXT("only data: line kept"),  EventData, TEXT("payload"));
		});

		It(TEXT("returns false when the block has no data: line"), [this]()
		{
			FString EventType, EventData;
			TestFalse(TEXT("data-less block"),
				FMCP::ParseSSEEventBlock(TEXT("event: heartbeat"), EventType, EventData));
		});

		It(TEXT("trims a trailing \\r from a CRLF line ending"), [this]()
		{
			FString EventType, EventData;
			TestTrue (TEXT("parsed"),       FMCP::ParseSSEEventBlock(TEXT("data: hello\r"), EventType, EventData));
			TestEqual(TEXT("trimmed body"), EventData, TEXT("hello"));
		});
	});

	// -------------------------------------------------------------------------
	// Token at-rest encryption - round-trips with a per-user key, fails closed
	// on wrong key / corruption (length-prefix sanity check; ECB has no MAC).
	// -------------------------------------------------------------------------
	Describe(TEXT("EncryptTokenForStorage / DecryptTokenFromStorage"), [this]()
	{
		TArray<uint8> Key;
		Key.SetNumUninitialized(FMCP::OAuthTokenKeySize);
		for (int32 i = 0; i < Key.Num(); ++i) { Key[i] = static_cast<uint8>(i); }

		const FString Plaintext = TEXT("eyJhbGciOiJIUzI1NiJ9.payload-with-unicode-✨.sig");

		It(TEXT("round-trips a non-trivial UTF-8 token"), [this, Key, Plaintext]()
		{
			const FString Blob = FMCP::EncryptTokenForStorage(Plaintext, Key);
			TestFalse(TEXT("ciphertext non-empty"), Blob.IsEmpty());
			TestNotEqual(TEXT("ciphertext != plaintext"), Blob, Plaintext);
			TestEqual(TEXT("round-trip"), FMCP::DecryptTokenFromStorage(Blob, Key), Plaintext);
		});

		It(TEXT("encrypts different plaintexts to different blobs"), [this, Key, Plaintext]()
		{
			const FString A = FMCP::EncryptTokenForStorage(Plaintext,                Key);
			const FString B = FMCP::EncryptTokenForStorage(Plaintext + TEXT("X"),    Key);
			TestNotEqual(TEXT("distinct blobs"), A, B);
		});

		It(TEXT("fails to decrypt with the wrong key"), [this, Key, Plaintext]()
		{
			const FString Blob = FMCP::EncryptTokenForStorage(Plaintext, Key);
			TArray<uint8> WrongKey = Key;
			WrongKey[0] ^= 0xFF;
			TestTrue(TEXT("decrypt rejected"), FMCP::DecryptTokenFromStorage(Blob, WrongKey).IsEmpty());
		});

		It(TEXT("rejects a non-blob string (plaintext residue from a pre-encryption build)"), [this, Key]()
		{
			TestTrue(TEXT("rejected"),
				FMCP::DecryptTokenFromStorage(TEXT("not-encrypted-just-a-string"), Key).IsEmpty());
		});

		It(TEXT("returns empty for an empty plaintext"), [this, Key]()
		{
			TestTrue(TEXT("empty in, empty out"),
				FMCP::EncryptTokenForStorage(FString(), Key).IsEmpty());
		});

		It(TEXT("returns empty when the key is the wrong size"), [this, Plaintext]()
		{
			TArray<uint8> ShortKey;
			ShortKey.SetNumZeroed(FMCP::OAuthTokenKeySize - 1);
			TestTrue(TEXT("short key on encrypt"),
				FMCP::EncryptTokenForStorage(Plaintext, ShortKey).IsEmpty());
			TestTrue(TEXT("short key on decrypt"),
				FMCP::DecryptTokenFromStorage(TEXT("anything"), ShortKey).IsEmpty());
		});
	});

	// -------------------------------------------------------------------------
	// Auth header precedence - OAuth bearer wins over a configured static API key,
	// so a refresh silently takes effect on the next request.
	// -------------------------------------------------------------------------
	Describe(TEXT("BuildAuthHeader"), [this]()
	{
		It(TEXT("uses the OAuth access token when present"), [this]()
		{
			TestEqual(TEXT("bearer of access token"),
				FMCP::BuildAuthHeader(TEXT("access"), TEXT("api")), TEXT("Bearer access"));
		});

		It(TEXT("falls back to the API key when no access token is set"), [this]()
		{
			TestEqual(TEXT("bearer of api key"),
				FMCP::BuildAuthHeader(FString(), TEXT("api")), TEXT("Bearer api"));
		});

		It(TEXT("returns empty when neither is set"), [this]()
		{
			TestEqual(TEXT("empty"), FMCP::BuildAuthHeader(FString(), FString()), FString());
		});
	});

	// -------------------------------------------------------------------------
	// LLM-visible toolset description: user-supplied value wins, otherwise a generic
	// fallback that at least names the server (better than a bare token).
	// -------------------------------------------------------------------------
	Describe(TEXT("BuildToolsetDescription"), [this]()
	{
		It(TEXT("returns the user-supplied description verbatim"), [this]()
		{
			TestEqual(TEXT("description passed through"),
				FMCP::BuildToolsetDescription(TEXT("Reads and writes Jira issues."), TEXT("Jira")),
				TEXT("Reads and writes Jira issues."));
		});

		It(TEXT("falls back to a generic line naming the server when empty"), [this]()
		{
			const FString Out = FMCP::BuildToolsetDescription(FString(), TEXT("Jira"));
			TestFalse(TEXT("non-empty fallback"), Out.IsEmpty());
			TestTrue (TEXT("names the server"),  Out.Contains(TEXT("Jira")));
		});

		It(TEXT("returns the base unchanged when instructions are empty"), [this]()
		{
			TestEqual(TEXT("unchanged"),
				FMCP::BuildToolsetDescription(TEXT("Base."), TEXT("Svc"), FString()), TEXT("Base."));
		});

		It(TEXT("appends the instructions preamble blank-line-separated when present"), [this]()
		{
			TestEqual(TEXT("composed"),
				FMCP::BuildToolsetDescription(TEXT("Base."), TEXT("Svc"), TEXT("Rules.")),
				TEXT("Base.\n\nRules."));
		});
	});

	// -------------------------------------------------------------------------
	// INI section sanitization - non-alphanumeric chars become '_' so two server
	// names can't collide through a punctuation difference and share a section.
	// -------------------------------------------------------------------------
	Describe(TEXT("GetOAuthConfigSection"), [this]()
	{
		It(TEXT("prefixes a plain alphanumeric name"), [this]()
		{
			TestEqual(TEXT("plain"),
				FMCP::GetOAuthConfigSection(TEXT("MyServer123")),
				TEXT("MCPClientToolset_OAuth_MyServer123"));
		});

		It(TEXT("replaces every non-alphanumeric character with underscore"), [this]()
		{
			TestEqual(TEXT("punctuation collapsed"),
				FMCP::GetOAuthConfigSection(TEXT("My Server/With.Stuff!")),
				TEXT("MCPClientToolset_OAuth_My_Server_With_Stuff_"));
		});

		It(TEXT("handles an empty server name"), [this]()
		{
			TestEqual(TEXT("empty"),
				FMCP::GetOAuthConfigSection(FString()),
				TEXT("MCPClientToolset_OAuth_"));
		});
	});

	// -------------------------------------------------------------------------
	// Authorize-URL construction - shared by the browser launch and the pre-redirect
	// client-validation probe, so both send an identically-shaped request.
	// -------------------------------------------------------------------------
	Describe(TEXT("BuildAuthorizeUrl"), [this]()
	{
		It(TEXT("assembles the PKCE authorization-code query with a fixed S256 method"), [this]()
		{
			const FString Url = FMCP::BuildAuthorizeUrl(
				TEXT("https://gw.example/oauth/authorize"), TEXT("client-abc"),
				TEXT("http://localhost:49152/callback"), TEXT("mcp:tools"),
				TEXT("statehex"), TEXT("challenge123"));

			TestTrue(TEXT("endpoint prefix"), Url.StartsWith(TEXT("https://gw.example/oauth/authorize?")));
			TestTrue(TEXT("response_type"),   Url.Contains(TEXT("response_type=code")));
			TestTrue(TEXT("client_id"),       Url.Contains(TEXT("client_id=client-abc")));
			TestTrue(TEXT("state"),           Url.Contains(TEXT("state=statehex")));
			TestTrue(TEXT("code_challenge"),  Url.Contains(TEXT("code_challenge=challenge123")));
			TestTrue(TEXT("S256 method"),     Url.Contains(TEXT("code_challenge_method=S256")));
		});

		It(TEXT("URL-encodes the redirect URI and a multi-token scope"), [this]()
		{
			const FString Url = FMCP::BuildAuthorizeUrl(
				TEXT("https://gw.example/oauth/authorize"), TEXT("id"),
				TEXT("http://localhost:49152/callback"), TEXT("read:me offline_access"),
				TEXT("s"), TEXT("c"));

			// ':' and '/' in the redirect URI and the space in the scope must be percent-encoded.
			TestTrue(TEXT("redirect encoded"),
				Url.Contains(TEXT("redirect_uri=http%3A%2F%2Flocalhost%3A49152%2Fcallback")));
			TestTrue(TEXT("scope space encoded"), Url.Contains(TEXT("scope=read%3Ame%20offline_access")));
			TestFalse(TEXT("no raw space"),        Url.Contains(TEXT(" ")));
		});
	});

	// -------------------------------------------------------------------------
	// Pre-redirect client probe verdict. A gateway that has forgotten a dynamically-
	// registered client answers the authorize endpoint with an OAuth error object; a
	// live client is redirected to the IdP login page (no "error" field). Fail-safe:
	// only a recognized error body is "dead"; everything else is treated as alive.
	// -------------------------------------------------------------------------
	Describe(TEXT("IsClientRejectedByProbe"), [this]()
	{
		It(TEXT("treats an OAuth error body as a rejected client"), [this]()
		{
			TestTrue(TEXT("unknown client_id"), FMCP::IsClientRejectedByProbe(
				TEXT("{\"error\":\"invalid_request\",\"error_description\":\"unknown client_id\"}")));
		});

		It(TEXT("treats an HTML invalid-client page as a rejected client"), [this]()
		{
			TestTrue(TEXT("expired client registration"), FMCP::IsClientRejectedByProbe(
				TEXT("<html><body><h1>MCP client registration not found</h1><p>Error: <code>invalid_client</code>.</p></body></html>")));
		});

		It(TEXT("treats a login page (no error field) as alive"), [this]()
		{
			TestFalse(TEXT("html login page"),
				FMCP::IsClientRejectedByProbe(TEXT("<html><body>Sign in</body></html>")));
		});

		It(TEXT("treats a JSON body without an error field as alive"), [this]()
		{
			TestFalse(TEXT("no error field"),
				FMCP::IsClientRejectedByProbe(TEXT("{\"status\":\"ok\"}")));
		});

		It(TEXT("treats an empty error field as alive"), [this]()
		{
			TestFalse(TEXT("empty error"),
				FMCP::IsClientRejectedByProbe(TEXT("{\"error\":\"\"}")));
		});

		It(TEXT("fails safe to alive on an empty or unparseable body"), [this]()
		{
			TestFalse(TEXT("empty body"), FMCP::IsClientRejectedByProbe(FString()));
			TestFalse(TEXT("not json"),   FMCP::IsClientRejectedByProbe(TEXT("not json")));
		});
	});

	Describe(TEXT("ApplyToolsListResult"), [this]()
	{
		It(TEXT("preserves the cached tools after error or malformed responses"), [this]()
		{
			FMCP::FConfig Config;
			Config.Name = TEXT("TestMCP");
			const TSharedRef<FMCP> Toolset = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
			TestEqual(TEXT("initial tool count"), Toolset->ApplyToolsListResult(ParseObject(TEXT("{\"result\":{\"tools\":[{\"name\":\"read\",\"inputSchema\":{\"type\":\"object\"}}]}}")), TEXT("")), 1);
			const TSharedPtr<FJsonObject> OriginalSchema = Toolset->CachedSchema.GetJsonObject();
			const TArray<FString> Responses = { TEXT("{\"error\":{\"code\":-32601}}"), TEXT("{}"), TEXT("{\"result\":null}"), TEXT("{\"result\":{}}"), TEXT("{\"result\":{\"tools\":null}}"), TEXT("{\"result\":{\"tools\":{}}}"), TEXT("{\"error\":{},\"result\":{\"tools\":[]}}") };
			for (const FString& Response : Responses)
			{
				bool bWentToZero = false;
				TestEqual(TEXT("invalid result rejected"), Toolset->ApplyToolsListResult(ParseObject(Response), TEXT(""), &bWentToZero), INDEX_NONE);
				TestTrue(TEXT("cached schema retained"), Toolset->CachedSchema.GetJsonObject() == OriginalSchema);
				TestEqual(TEXT("tool count retained"), Toolset->LastKnownToolCount, 1);
				TestFalse(TEXT("no catalog transition"), bWentToZero);
			}
			TestEqual(TEXT("null response rejected"), Toolset->ApplyToolsListResult(nullptr, TEXT("")), INDEX_NONE);
			const TArray<FString> InvalidTools = { TEXT("null"), TEXT("7"), TEXT("{}"), TEXT("{\"name\":\"read\"}"), TEXT("{\"name\":\"\",\"inputSchema\":{}}"), TEXT("{\"name\":\"read\",\"inputSchema\":null}"), TEXT("{\"name\":7,\"inputSchema\":{}}"), TEXT("{\"name\":true,\"inputSchema\":{}}") };
			for (const FString& InvalidTool : InvalidTools)
			{
				const TSharedPtr<FJsonObject> Response = ParseObject(TEXT("{\"result\":{\"tools\":[") + InvalidTool + TEXT("]}}"));
				TestEqual(TEXT("malformed tool rejected"), Toolset->ApplyToolsListResult(Response, TEXT("")), INDEX_NONE);
				TestTrue(TEXT("schema retained after malformed tool"), Toolset->CachedSchema.GetJsonObject() == OriginalSchema);
				TestEqual(TEXT("count retained after malformed tool"), Toolset->LastKnownToolCount, 1);
			}
		});

		It(TEXT("applies a valid empty catalog and reports the transition"), [this]()
		{
			FMCP::FConfig Config;
			Config.Name = TEXT("TestMCP");
			const TSharedRef<FMCP> Toolset = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
			TestEqual(TEXT("initial tool count"), Toolset->ApplyToolsListResult(ParseObject(TEXT("{\"result\":{\"tools\":[{\"name\":\"read\",\"inputSchema\":{\"type\":\"object\"}}]}}")), TEXT("")), 1);
			bool bWentToZero = false;
			AddExpectedError(TEXT("tools/list returned zero tools"), EAutomationExpectedErrorFlags::Contains, 1);
			TestEqual(TEXT("empty tool count"), Toolset->ApplyToolsListResult(ParseObject(TEXT("{\"result\":{\"tools\":[]}}")), TEXT(""), &bWentToZero), 0);
			TestTrue(TEXT("empty transition reported"), bWentToZero);
			TestEqual(TEXT("empty count retained"), Toolset->LastKnownToolCount, 0);
		});
	});

	// -------------------------------------------------------------------------
	// SSE-endpoint URL resolution - splices Data into ServerUrl, preserving
	// scheme + host + port and stripping any existing path component.
	// -------------------------------------------------------------------------
	Describe(TEXT("ResolveSSEEndpointUrl"), [this]()
	{
		It(TEXT("appends an absolute path under a bare server URL"), [this]()
		{
			TestEqual(TEXT("host + path"),
				FMCP::ResolveSSEEndpointUrl(TEXT("http://localhost:3000"), TEXT("/message?sid=abc")),
				TEXT("http://localhost:3000/message?sid=abc"));
		});

		It(TEXT("strips the existing path component before splicing"), [this]()
		{
			TestEqual(TEXT("path replaced"),
				FMCP::ResolveSSEEndpointUrl(TEXT("http://localhost:3000/sse"), TEXT("/message?sid=abc")),
				TEXT("http://localhost:3000/message?sid=abc"));
		});

		It(TEXT("normalizes a trailing slash on the server URL"), [this]()
		{
			TestEqual(TEXT("trailing slash dropped"),
				FMCP::ResolveSSEEndpointUrl(TEXT("http://localhost:3000/"), TEXT("/message")),
				TEXT("http://localhost:3000/message"));
		});

		It(TEXT("returns Data verbatim when it isn't an absolute path"), [this]()
		{
			TestEqual(TEXT("absolute URL passes through"),
				FMCP::ResolveSSEEndpointUrl(TEXT("http://localhost:3000"), TEXT("https://other.example/cb")),
				TEXT("https://other.example/cb"));
		});

		It(TEXT("falls back to concatenation when the base URL has no scheme delimiter"), [this]()
		{
			// Defensive - shouldn't happen in practice, but the helper must not crash on
			// a malformed configured ServerUrl.
			TestEqual(TEXT("concatenated"),
				FMCP::ResolveSSEEndpointUrl(TEXT("localhost:3000"), TEXT("/message")),
				TEXT("localhost:3000/message"));
		});
	});

	// -------------------------------------------------------------------------
	// MCP tool-result envelope - the backend's Pydantic model requires a JSON
	// object with a "text" field; bare scalars or strings get rejected.
	// -------------------------------------------------------------------------
	Describe(TEXT("MCPResultToString"), [this]()
	{
		It(TEXT("returns \"{}\" for a null result"), [this]()
		{
			TestEqual(TEXT("null -> empty object"),
				FMCP::MCPResultToString(nullptr), TEXT("{}"));
		});

		It(TEXT("falls back to serializing the whole object when content is missing"), [this]()
		{
			TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetBoolField  (TEXT("isError"), true);
			Result->SetStringField(TEXT("message"), TEXT("boom"));
			const TSharedPtr<FJsonObject> Parsed = ParseObject(FMCP::MCPResultToString(Result));
			if (TestTrue(TEXT("parsed"), Parsed.IsValid()))
			{
				bool bIsError = false;
				FString Message;
				TestTrue (TEXT("isError preserved"),
					Parsed->TryGetBoolField(TEXT("isError"), bIsError) && bIsError);
				TestTrue (TEXT("message preserved"),
					Parsed->TryGetStringField(TEXT("message"), Message));
				TestEqual(TEXT("message body"), Message, TEXT("boom"));
			}
		});

		It(TEXT("wraps a single text content item in {text: ...}"), [this]()
		{
			TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("type"), TEXT("text"));
			Item->SetStringField(TEXT("text"), TEXT("hello"));

			TArray<TSharedPtr<FJsonValue>> Content;
			Content.Add(MakeShared<FJsonValueObject>(Item));

			TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetArrayField(TEXT("content"), Content);

			const TSharedPtr<FJsonObject> Parsed = ParseObject(FMCP::MCPResultToString(Result));
			if (TestTrue(TEXT("parsed"), Parsed.IsValid()))
			{
				FString Text;
				TestTrue (TEXT("text field present"), Parsed->TryGetStringField(TEXT("text"), Text));
				TestEqual(TEXT("text body"), Text, TEXT("hello"));
			}
		});

		It(TEXT("joins text with LF and forwards a well-formed image into content"), [this]()
		{
			auto MakeText = [](const TCHAR* Body)
			{
				TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
				Item->SetStringField(TEXT("type"), TEXT("text"));
				Item->SetStringField(TEXT("text"), Body);
				return MakeShared<FJsonValueObject>(Item);
			};
			TSharedPtr<FJsonObject> ImageItem = MakeShared<FJsonObject>();
			ImageItem->SetStringField(TEXT("type"),     TEXT("image"));
			ImageItem->SetStringField(TEXT("mimeType"), TEXT("image/webp"));
			ImageItem->SetStringField(TEXT("data"),     TEXT("QUJD")); // base64 "ABC"

			TArray<TSharedPtr<FJsonValue>> Content;
			Content.Add(MakeText(TEXT("alpha")));
			Content.Add(MakeShared<FJsonValueObject>(ImageItem));
			Content.Add(MakeText(TEXT("beta")));

			TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetArrayField(TEXT("content"), Content);

			const TSharedPtr<FJsonObject> Parsed = ParseObject(FMCP::MCPResultToString(Result));
			if (!TestTrue(TEXT("parsed"), Parsed.IsValid())) { return; }

			FString Text;
			TestTrue (TEXT("text field present"), Parsed->TryGetStringField(TEXT("text"), Text));
			TestEqual(TEXT("text joined with LF"), Text, TEXT("alpha\nbeta"));

			const TArray<TSharedPtr<FJsonValue>>* Images = nullptr;
			if (TestTrue(TEXT("content array present"), Parsed->TryGetArrayField(TEXT("content"), Images))
				&& TestEqual(TEXT("one image"), Images->Num(), 1))
			{
				const TSharedPtr<FJsonObject> Img = (*Images)[0]->AsObject();
				FString T, M, D;
				TestTrue (TEXT("type present"),     Img->TryGetStringField(TEXT("type"), T));
				TestEqual(TEXT("type == image"),    T, TEXT("image"));
				TestTrue (TEXT("mimeType present"), Img->TryGetStringField(TEXT("mimeType"), M));
				TestEqual(TEXT("mimeType"),         M, TEXT("image/webp"));
				TestTrue (TEXT("data present"),     Img->TryGetStringField(TEXT("data"), D));
				TestEqual(TEXT("data (base64)"),    D, TEXT("QUJD"));
			}
		});

		It(TEXT("preserves an image-only result into content (empty text)"), [this]()
		{
			TSharedPtr<FJsonObject> ImageItem = MakeShared<FJsonObject>();
			ImageItem->SetStringField(TEXT("type"),     TEXT("image"));
			ImageItem->SetStringField(TEXT("mimeType"), TEXT("image/png"));
			ImageItem->SetStringField(TEXT("data"),     TEXT("QUJD"));

			TArray<TSharedPtr<FJsonValue>> Content;
			Content.Add(MakeShared<FJsonValueObject>(ImageItem));

			TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetArrayField(TEXT("content"), Content);

			const TSharedPtr<FJsonObject> Parsed = ParseObject(FMCP::MCPResultToString(Result));
			if (!TestTrue(TEXT("parsed"), Parsed.IsValid())) { return; }

			FString Text;
			TestTrue (TEXT("text field present"), Parsed->TryGetStringField(TEXT("text"), Text));
			TestEqual(TEXT("text is empty"),      Text, FString());

			const TArray<TSharedPtr<FJsonValue>>* Images = nullptr;
			if (TestTrue(TEXT("content array present"), Parsed->TryGetArrayField(TEXT("content"), Images)))
			{
				TestEqual(TEXT("one image"), Images->Num(), 1);
			}
		});

		It(TEXT("skips a malformed image missing data or mimeType (defensive)"), [this]()
		{
			TSharedPtr<FJsonObject> NoMime = MakeShared<FJsonObject>();
			NoMime->SetStringField(TEXT("type"), TEXT("image"));
			NoMime->SetStringField(TEXT("data"), TEXT("QUJD")); // missing mimeType

			TSharedPtr<FJsonObject> NoData = MakeShared<FJsonObject>();
			NoData->SetStringField(TEXT("type"),     TEXT("image"));
			NoData->SetStringField(TEXT("mimeType"), TEXT("image/png")); // missing data

			TArray<TSharedPtr<FJsonValue>> Content;
			Content.Add(MakeShared<FJsonValueObject>(NoMime));
			Content.Add(MakeShared<FJsonValueObject>(NoData));

			TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
			Result->SetArrayField(TEXT("content"), Content);

			const TSharedPtr<FJsonObject> Parsed = ParseObject(FMCP::MCPResultToString(Result));
			if (!TestTrue(TEXT("parsed"), Parsed.IsValid())) { return; }

			// Both images are malformed and skipped, so no content array is emitted.
			const TArray<TSharedPtr<FJsonValue>>* Images = nullptr;
			TestFalse(TEXT("no content array for malformed images"),
				Parsed->TryGetArrayField(TEXT("content"), Images));
		});
	});

	// Schema-envelope construction. Tool-name qualification is dispatch-critical;
	// the field-stripping is silent-failure territory if a field slips through.
	// -------------------------------------------------------------------------
	Describe(TEXT("BuildSchemaFromMCPTools"), [this]()
	{
		It(TEXT("qualifies each tool name as ToolsetName.UnqualifiedName"), [this]()
		{
			TArray<TSharedPtr<FJsonValue>> Tools;
			Tools.Add(MakeToolWithSchemaExtras(TEXT("do_thing")));

			const TSharedPtr<FJsonObject> Parsed = ParseObject(
				FMCP::BuildSchemaFromMCPTools(TEXT("MyMCP"), TEXT("desc"), FString(), Tools));
			if (!TestTrue(TEXT("parsed"), Parsed.IsValid())) { return; }

			const TArray<TSharedPtr<FJsonValue>>* OutTools = nullptr;
			if (TestTrue(TEXT("tools array"), Parsed->TryGetArrayField(TEXT("tools"), OutTools)))
			{
				// The one real tool, plus the always-appended synthetic reconnect tool.
				if (TestEqual(TEXT("real tool plus reconnect tool"), OutTools->Num(), 2))
				{
					FString OutName;
					TestTrue(TEXT("name string"),
						(*OutTools)[0]->AsObject()->TryGetStringField(TEXT("name"), OutName));
					TestEqual(TEXT("name qualified"), OutName, TEXT("MyMCP.do_thing"));
				}
			}
		});

		It(TEXT("always appends a synthetic <Name>.reconnect tool"), [this]()
		{
			TArray<TSharedPtr<FJsonValue>> Tools;
			Tools.Add(MakeToolWithSchemaExtras(TEXT("do_thing")));

			const TSharedPtr<FJsonObject> Parsed = ParseObject(
				FMCP::BuildSchemaFromMCPTools(TEXT("MyMCP"), TEXT("desc"), FString(), Tools));
			if (!TestTrue(TEXT("parsed"), Parsed.IsValid())) { return; }

			const TArray<TSharedPtr<FJsonValue>>* OutTools = nullptr;
			if (!TestTrue(TEXT("tools array"), Parsed->TryGetArrayField(TEXT("tools"), OutTools))) { return; }
			if (!TestEqual(TEXT("real tool plus reconnect tool"), OutTools->Num(), 2)) { return; }

			FString OutName;
			TestTrue(TEXT("name string"),
				(*OutTools)[1]->AsObject()->TryGetStringField(TEXT("name"), OutName));
			TestEqual(TEXT("reconnect tool qualified"), OutName, TEXT("MyMCP.reconnect"));
		});

		It(TEXT("appends the reconnect tool even with zero real tools"), [this]()
		{
			TArray<TSharedPtr<FJsonValue>> Tools;

			const TSharedPtr<FJsonObject> Parsed = ParseObject(
				FMCP::BuildSchemaFromMCPTools(TEXT("MyMCP"), TEXT("desc"), FString(), Tools));
			if (!TestTrue(TEXT("parsed"), Parsed.IsValid())) { return; }

			const TArray<TSharedPtr<FJsonValue>>* OutTools = nullptr;
			if (TestTrue(TEXT("tools array"), Parsed->TryGetArrayField(TEXT("tools"), OutTools)))
			{
				TestEqual(TEXT("just the reconnect tool"), OutTools->Num(), 1);
			}
		});

		It(TEXT("emits the generic fallback description when description is empty"), [this]()
		{
			TArray<TSharedPtr<FJsonValue>> Tools;
			const TSharedPtr<FJsonObject> Parsed = ParseObject(
				FMCP::BuildSchemaFromMCPTools(TEXT("MyMCP"), FString(), FString(), Tools));
			if (!TestTrue(TEXT("parsed"), Parsed.IsValid())) { return; }

			FString Desc;
			TestTrue (TEXT("description string"), Parsed->TryGetStringField(TEXT("description"), Desc));
			TestEqual(TEXT("fallback names the server"),
				Desc, FMCP::BuildToolsetDescription(FString(), TEXT("MyMCP")));
		});

		It(TEXT("appends the server instructions preamble to the schema description"), [this]()
		{
			TArray<TSharedPtr<FJsonValue>> Tools;
			const TSharedPtr<FJsonObject> Parsed = ParseObject(
				FMCP::BuildSchemaFromMCPTools(TEXT("MyMCP"), TEXT("Base desc."), TEXT("Rule 1. Rule 2."), Tools));
			if (!TestTrue(TEXT("parsed"), Parsed.IsValid())) { return; }

			FString Desc;
			TestTrue(TEXT("description string"),        Parsed->TryGetStringField(TEXT("description"), Desc));
			TestTrue(TEXT("base description retained"), Desc.Contains(TEXT("Base desc.")));
			TestTrue(TEXT("instructions appended"),     Desc.Contains(TEXT("Rule 1. Rule 2.")));
		});

		It(TEXT("strips fields the backend rejects: execution, title, $schema, additionalProperties"), [this]()
		{
			TArray<TSharedPtr<FJsonValue>> Tools;
			Tools.Add(MakeToolWithSchemaExtras(TEXT("do_thing")));

			const TSharedPtr<FJsonObject> Parsed = ParseObject(
				FMCP::BuildSchemaFromMCPTools(TEXT("MyMCP"), TEXT("desc"), FString(), Tools));
			if (!TestTrue(TEXT("parsed"), Parsed.IsValid())) { return; }

			const TArray<TSharedPtr<FJsonValue>>* OutTools = nullptr;
			if (!TestTrue(TEXT("tools array"), Parsed->TryGetArrayField(TEXT("tools"), OutTools))) { return; }
			if (!TestEqual(TEXT("real tool plus reconnect tool"), OutTools->Num(), 2)) { return; }

			const TSharedPtr<FJsonObject> ToolObj = (*OutTools)[0]->AsObject();
			TestFalse(TEXT("execution stripped"), ToolObj->HasField(TEXT("execution")));

			const TSharedPtr<FJsonObject>* InputSchema = nullptr;
			if (TestTrue(TEXT("inputSchema present"), ToolObj->TryGetObjectField(TEXT("inputSchema"), InputSchema)))
			{
				TestFalse(TEXT("title stripped"),                (*InputSchema)->HasField(TEXT("title")));
				TestFalse(TEXT("$schema stripped"),              (*InputSchema)->HasField(TEXT("$schema")));
				TestFalse(TEXT("additionalProperties stripped"), (*InputSchema)->HasField(TEXT("additionalProperties")));
				TestTrue (TEXT("type preserved"),                (*InputSchema)->HasField(TEXT("type")));
			}
		});

		It(TEXT("skips non-object entries instead of crashing"), [this]()
		{
			TArray<TSharedPtr<FJsonValue>> Tools;
			Tools.Add(MakeShared<FJsonValueString>(TEXT("not-a-tool"))); // malformed
			Tools.Add(MakeToolWithSchemaExtras(TEXT("real")));

			const TSharedPtr<FJsonObject> Parsed = ParseObject(
				FMCP::BuildSchemaFromMCPTools(TEXT("MyMCP"), TEXT("desc"), FString(), Tools));
			if (!TestTrue(TEXT("parsed"), Parsed.IsValid())) { return; }

			const TArray<TSharedPtr<FJsonValue>>* OutTools = nullptr;
			if (TestTrue(TEXT("tools array"), Parsed->TryGetArrayField(TEXT("tools"), OutTools)))
			{
				// The malformed entry is dropped; "real" plus the appended reconnect tool remain.
				TestEqual(TEXT("malformed entry skipped"), OutTools->Num(), 2);
			}
		});

		It(TEXT("skips the synthetic reconnect tool when a real tool collides with it"), [this]()
		{
			// Case-insensitive on purpose: FString comparison (and TSet<FString> hashing) is
			// case-insensitive, so "Reconnect" collides with the synthetic tool exactly as much as
			// an exact-case "reconnect" would.
			TArray<TSharedPtr<FJsonValue>> Tools;
			Tools.Add(MakeToolWithSchemaExtras(TEXT("Reconnect")));

			bool bHasCollision = false;
			const TSharedPtr<FJsonObject> Parsed = ParseObject(
				FMCP::BuildSchemaFromMCPTools(TEXT("MyMCP"), TEXT("desc"), FString(), Tools, &bHasCollision));
			if (!TestTrue(TEXT("parsed"), Parsed.IsValid())) { return; }
			TestTrue(TEXT("collision reported to caller"), bHasCollision);

			const TArray<TSharedPtr<FJsonValue>>* OutTools = nullptr;
			if (TestTrue(TEXT("tools array"), Parsed->TryGetArrayField(TEXT("tools"), OutTools)))
			{
				// Only the real tool - no second, shadowing "reconnect" entry.
				if (TestEqual(TEXT("just the real tool"), OutTools->Num(), 1))
				{
					FString OutName;
					TestTrue(TEXT("name string"),
						(*OutTools)[0]->AsObject()->TryGetStringField(TEXT("name"), OutName));
					TestEqual(TEXT("real tool kept, unshadowed"), OutName, TEXT("MyMCP.Reconnect"));
				}
			}
		});

		It(TEXT("reports no collision when no real tool is named 'reconnect'"), [this]()
		{
			TArray<TSharedPtr<FJsonValue>> Tools;
			Tools.Add(MakeToolWithSchemaExtras(TEXT("do_thing")));

			bool bHasCollision = true; // starts true so the assertion below proves it was cleared
			FMCP::BuildSchemaFromMCPTools(TEXT("MyMCP"), TEXT("desc"), FString(), Tools, &bHasCollision);
			TestFalse(TEXT("no collision reported"), bHasCollision);
		});

		It(TEXT("derives accessMode from the MCP hints unless the server declares one"), [this]()
		{
			struct FCase { const TCHAR* Annotations; const TCHAR* Expected; };
			const FCase Cases[] = {
				{ nullptr, TEXT("execute") },
				{ TEXT("{\"readOnlyHint\":true}"), TEXT("read") },
				{ TEXT("{\"readOnlyHint\":true,\"destructiveHint\":true}"), TEXT("read") },
				{ TEXT("{\"destructiveHint\":false}"), TEXT("write") },
				{ TEXT("{\"readOnlyHint\":false,\"destructiveHint\":true}"), TEXT("execute") },
				{ TEXT("{\"readOnlyHint\":true,\"accessMode\":\"write\"}"), TEXT("write") },
			};
			TArray<TSharedPtr<FJsonValue>> Tools;
			TArray<TSharedPtr<FJsonObject>> ServerAnnotations;
			for (const FCase& Case : Cases)
			{
				TSharedPtr<FJsonValue> Tool = MakeToolWithSchemaExtras(TEXT("tool"));
				if (Case.Annotations)
				{
					ServerAnnotations.Add(ParseObject(Case.Annotations));
					Tool->AsObject()->SetObjectField(TEXT("annotations"), ServerAnnotations.Last());
				}
				Tools.Add(Tool);
			}

			const UE::ToolsetRegistry::FToolsetJsonSchema Schema =
				FMCP::BuildSchemaFromMCPTools(TEXT("MyMCP"), TEXT("desc"), FString(), Tools);

			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Cases); ++Index)
			{
				const FString What = Cases[Index].Annotations ? Cases[Index].Annotations : TEXT("no annotations");
				const TSharedPtr<FJsonObject> Annotations = ToolAnnotations(Schema, Index);
				if (!TestTrue(What + TEXT(": annotations present"), Annotations.IsValid())) { continue; }
				TestEqual(What, Annotations->GetStringField(TEXT("accessMode")), Cases[Index].Expected);
			}
			TestTrue(TEXT("readOnlyHint kept"), ToolAnnotations(Schema, 1)->GetBoolField(TEXT("readOnlyHint")));
			TestFalse(TEXT("server's annotations left unchanged"), ServerAnnotations[0]->HasField(TEXT("accessMode")));
		});
	});

	// -------------------------------------------------------------------------
	// The reconnect intercept in ExecuteToolInternal, exercised directly via FPrivateToken - no
	// live connection or network round trip involved, just the tool-dispatch short-circuit itself.
	// -------------------------------------------------------------------------
	Describe(TEXT("ExecuteToolInternal reconnect intercept"), [this]()
	{
		It(TEXT("short-circuits with the reconnecting status, deferring the actual reconnect"), [this]()
		{
			FMCP::FConfig Config;
			Config.Name = TEXT("MyMCP");
			// Heap-backed, not a stack reference: the actual call is deferred to a ticker that
			// fires on some later tick, possibly after this It block has already returned.
			TSharedRef<bool> bReconnectCalled = MakeShared<bool>(false);
			Config.OnReconnectRequested = [bReconnectCalled]() { *bReconnectCalled = true; };

			TSharedRef<FMCP> Toolset = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
			TValueOrError<FString, FString> Result =
				Toolset->ExecuteToolInternal(
					TEXT("reconnect"), FString(),
					UE::ToolsetRegistry::FToolCallContext()).Get();

			if (!TestTrue(TEXT("resolved with a value"), Result.HasValue())) { return; }
			const TSharedPtr<FJsonObject> Parsed = ParseObject(Result.GetValue());
			if (!TestTrue(TEXT("parsed"), Parsed.IsValid())) { return; }
			FString Status;
			TestTrue(TEXT("has status field"), Parsed->TryGetStringField(TEXT("status"), Status));
			TestEqual(TEXT("status is reconnecting"), Status, TEXT("reconnecting"));

			// Deferred to the next tick (so ForceReconnect can safely drop the last reference to
			// this toolset without destroying `this` mid-call) - it hasn't run synchronously.
			TestFalse(TEXT("not called synchronously"), *bReconnectCalled);
		});

		It(TEXT("errors immediately when no owner is registered for this connection"), [this]()
		{
			FMCP::FConfig Config;
			Config.Name = TEXT("MyMCP");
			// OnReconnectRequested left unset.

			TSharedRef<FMCP> Toolset = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
			TValueOrError<FString, FString> Result =
				Toolset->ExecuteToolInternal(
					TEXT("reconnect"), FString(),
					UE::ToolsetRegistry::FToolCallContext()).Get();

			TestTrue(TEXT("has error"), Result.HasError());
		});

		It(TEXT("falls through to the real server instead of shadowing a genuine 'reconnect' tool"), [this]()
		{
			FMCP::FConfig Config;
			Config.Name = TEXT("MyMCP");
			TSharedRef<bool> bReconnectCalled = MakeShared<bool>(false);
			Config.OnReconnectRequested = [bReconnectCalled]() { *bReconnectCalled = true; };

			TSharedRef<FMCP> Toolset = MakeShared<FMCP>(FMCP::FPrivateToken{}, Config);
			// As ApplyToolsListResult would set it, had the last tools/list included a real tool
			// literally named "reconnect" (see BuildSchemaFromMCPTools's collision detection).
			Toolset->bServerOwnsReconnectName = true;

			// No MessageEndpointUrl is configured on this bare toolset, so the fallthrough tools/call
			// path fails synchronously with "no response received" instead of hanging on real network
			// I/O - that failure mode itself is proof the local interceptor was bypassed: a shadowed
			// call would instead resolve immediately with the "reconnecting" status below.
			TValueOrError<FString, FString> Result =
				Toolset->ExecuteToolInternal(
					TEXT("reconnect"), FString(),
					UE::ToolsetRegistry::FToolCallContext()).Get();

			TestTrue(TEXT("reached the real tools/call path and failed there, not locally"),
				Result.HasError());
			TestFalse(TEXT("local reconnect handler never invoked"), *bReconnectCalled);
		});
	});

	// -------------------------------------------------------------------------
	// SHA-256 - hand-rolled implementation is checked against FIPS 180-2 / RFC
	// 6234 known vectors. Used by OAuth PKCE code-challenge generation, so a
	// wrong bit pattern would break every OAuth flow.
	// -------------------------------------------------------------------------
	Describe(TEXT("ComputeSHA256"), [this]()
	{
		It(TEXT("matches the empty-string vector"), [this]()
		{
			TestEqual(TEXT("SHA-256(\"\")"),
				HashHex(FString()),
				TEXT("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
		});

		It(TEXT("matches the FIPS 180-2 single-block vector for \"abc\""), [this]()
		{
			TestEqual(TEXT("SHA-256(\"abc\")"),
				HashHex(TEXT("abc")),
				TEXT("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
		});

		It(TEXT("matches the FIPS 180-2 two-block vector"), [this]()
		{
			TestEqual(TEXT("SHA-256(two-block 56-char input)"),
				HashHex(TEXT("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
				TEXT("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
		});

		It(TEXT("handles a 55-byte input (one less than the padding boundary)"), [this]()
		{
			FString Input;
			for (int32 i = 0; i < 55; ++i) { Input += TEXT("a"); }
			TestEqual(TEXT("digest length"), HashHex(Input).Len(), 64);
			TestEqual(TEXT("known vector"),
				HashHex(Input),
				TEXT("9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318"));
		});

		It(TEXT("handles a 64-byte input (exactly one block, padding rolls to the next)"), [this]()
		{
			FString Input;
			for (int32 i = 0; i < 64; ++i) { Input += TEXT("a"); }
			TestEqual(TEXT("digest length"), HashHex(Input).Len(), 64);
			TestEqual(TEXT("known vector"),
				HashHex(Input),
				TEXT("ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb"));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
