// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolVersion.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolServerAccessor.h"
#include "ModelContextProtocolSettings.h"
#include "Mocks/MockModelContextProtocolTool.h"

#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/PlatformProcess.h"
#include "HttpServerRequest.h"
#include "IModelContextProtocolModule.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/EngineVersion.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FModelContextProtocolVersionTests, "AIAssistant.ModelContextProtocol.ProtocolVersion", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	TSharedPtr<FJsonObject> ParseResponse(const FHttpServerResponse& Response);
	void CheckInstanceMetadata(const FJsonObject& Result);
	TUniquePtr<FHttpServerResponse> Post(FModelContextProtocolServer& Server, const FString& Body, const FString& SessionId = FString(), const FString& Version = FString());
	UE::ModelContextProtocol::EProtocolVersion PreviousMaximumProtocolVersion = UE::ModelContextProtocol::DefaultMaximumProtocolVersion;
END_DEFINE_SPEC(FModelContextProtocolVersionTests)

void FModelContextProtocolVersionTests::CheckInstanceMetadata(const FJsonObject& Result)
{
	const TSharedPtr<FJsonObject>* Metadata = nullptr;
	if (!TestTrue("The result has metadata", Result.TryGetObjectField(TEXT("_meta"), Metadata)) || !Metadata || !Metadata->IsValid()) { return; }
	const TSharedPtr<FJsonObject>* Instance = nullptr;
	if (!TestTrue("The metadata identifies the Unreal instance", (*Metadata)->TryGetObjectField(TEXT("com.epicgames.unrealengine/instance"), Instance)) || !Instance || !Instance->IsValid()) { return; }
	TestEqual("The instance ID belongs to this process", (*Instance)->GetStringField(TEXT("instanceId")), FApp::GetInstanceId().ToString(EGuidFormats::DigitsWithHyphensLower));
	TestEqual("The process ID belongs to this process", (*Instance)->GetNumberField(TEXT("processId")), static_cast<double>(FPlatformProcess::GetCurrentProcessId()));
	TestEqual("The engine version matches the running build", (*Instance)->GetStringField(TEXT("engineVersion")), FEngineVersion::Current().ToString(EVersionComponent::Changelist));
	TestEqual("The engine branch matches the running build", (*Instance)->GetStringField(TEXT("engineBranch")), FEngineVersion::Current().GetBranch());
	TestEqual("The engine changelist matches the running build", (*Instance)->GetNumberField(TEXT("engineChangelist")), static_cast<double>(FEngineVersion::Current().GetChangelist()));
	TestEqual("The project name matches the running project", (*Instance)->GetStringField(TEXT("projectName")), FString(FApp::GetProjectName()));
	TestEqual("The engine directory matches the running engine", (*Instance)->GetStringField(TEXT("engineDirectory")), FPaths::ConvertRelativePathToFull(FPaths::EngineDir()));
	TestEqual("The project directory matches the running project", (*Instance)->GetStringField(TEXT("projectDirectory")), FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
	TestEqual("The project file matches the running project", (*Instance)->GetStringField(TEXT("projectFile")), FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath()));
}

TSharedPtr<FJsonObject> FModelContextProtocolVersionTests::ParseResponse(const FHttpServerResponse& Response)
{
	if (!TestFalse("The response has a body", Response.Body.IsEmpty()))
	{
		return nullptr;
	}
	const FString Body(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response.Body.GetData()), Response.Body.Num()));
	TSharedPtr<FJsonObject> Object;
	TestTrue("The response is valid JSON", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Object));
	return Object;
}

TUniquePtr<FHttpServerResponse> FModelContextProtocolVersionTests::Post(FModelContextProtocolServer& Server, const FString& Body, const FString& SessionId, const FString& Version)
{
	FHttpServerRequest Request;
	const FTCHARToUTF8 EncodedBody(*Body);
	Request.Body.Append(reinterpret_cast<const uint8*>(EncodedBody.Get()), EncodedBody.Length());
	if (!SessionId.IsEmpty())
	{
		Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
	}
	if (!Version.IsEmpty())
	{
		Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {Version});
	}
	TUniquePtr<FHttpServerResponse> Response;
	TestTrue("The POST is handled", UE::ModelContextProtocol::FServerAccessor::ProcessPostRequest(Server, Request, [&Response](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); }));
	TestTrue("The POST produces a response", Response.IsValid());
	return Response;
}

void FModelContextProtocolVersionTests::Define()
{
	using namespace UE::ModelContextProtocol;

	BeforeEach([this]()
	{
		UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
		PreviousMaximumProtocolVersion = Settings->MaximumProtocolVersion;
		Settings->MaximumProtocolVersion = DefaultMaximumProtocolVersion;
	});

	AfterEach([this]()
	{
		GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion = PreviousMaximumProtocolVersion;
	});

	for (const FProtocolVersionInfo& Entry : GetProtocolVersions())
	{
		const EProtocolVersion Version = Entry.Version;
		const FString Identifier = Entry.Identifier;
		const FString DefaultJsonSchemaDialect = Entry.DefaultJsonSchemaDialect ? Entry.DefaultJsonSchemaDialect : TEXT("");
		It(FString::Printf(TEXT("round trips the exact identity %s"), *Identifier), [this, Version, Identifier]()
		{
			const TOptional<EProtocolVersion> Parsed = ParseProtocolVersion(Identifier);
			if (!TestTrue("The identifier is known", Parsed.IsSet())) { return; }
			TestEqual("Parsing preserves exact identity", Parsed.GetValue(), Version);
			TestEqual("Serialization preserves exact identifier", FString(ToString(Version)), Identifier);
		});
		It(FString::Printf(TEXT("selects the versioned JSON Schema default for %s"), *Identifier), [this, Version, DefaultJsonSchemaDialect]()
		{
			const TCHAR* ExpectedDialect = Version == EProtocolVersion::Version2024_11_05 || Version == EProtocolVersion::Version2025_06_18 ? TEXT("http://json-schema.org/draft-07/schema#") : TEXT("https://json-schema.org/draft/2020-12/schema");
			TestEqual("The protocol catalogue owns the JSON Schema default", DefaultJsonSchemaDialect, FString(ExpectedDialect));
		});
		if (Entry.Selection != EProtocolVersionSelection::Initialization)
		{
			continue;
		}
		It(FString::Printf(TEXT("negotiates and retains %s through the POST path"), *Identifier), [this, Version, Identifier]()
		{
			FModelContextProtocolServer Server;
			const FString Body = FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"%s\",\"capabilities\":{},\"clientInfo\":{\"name\":\"version-test\",\"version\":\"1\"}}}"), *Identifier);
			const TUniquePtr<FHttpServerResponse> Response = Post(Server, Body);
			if (!Response.IsValid()) { return; }
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			const TSharedPtr<FJsonObject>* Result = nullptr;
			if (!TestTrue("Initialization returns a result", Envelope->TryGetObjectField(TEXT("result"), Result)) || !Result || !Result->IsValid()) { return; }
			TestEqual("Initialization returns the selected version", (*Result)->GetStringField(TEXT("protocolVersion")), Identifier);
			CheckInstanceMetadata(**Result);
			TestTrue("Initialization includes capabilities", (*Result)->HasField(TEXT("capabilities")));
			TestFalse("Initialization does not use 2026 result fields", (*Result)->HasField(TEXT("resultType")));
			const TArray<FString>* SessionHeaders = Response->Headers.Find(TEXT("Mcp-Session-Id"));
			if (!SessionHeaders || SessionHeaders->Num() != 1) { AddError(TEXT("Initialization returns a session")); return; }
			const FString SessionId = (*SessionHeaders)[0];
			const FString ListBody = TEXT("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\",\"params\":{}}");
			const TUniquePtr<FHttpServerResponse> ListResponse = Post(Server, ListBody, SessionId, Identifier);
			if (!ListResponse.IsValid()) { return; }
			TestEqual("A matching version is accepted", ListResponse->Code, EHttpServerResponseCodes::Ok);
			const TSharedPtr<FJsonObject> ListEnvelope = ParseResponse(*ListResponse);
			if (!ListEnvelope.IsValid()) { return; }
			const TSharedPtr<FJsonObject>* ListResult = nullptr;
			if (!TestTrue("The matching request returns a result", ListEnvelope->TryGetObjectField(TEXT("result"), ListResult)) || !ListResult || !ListResult->IsValid()) { return; }
			TestFalse("The selected result has no 2026 fields", (*ListResult)->HasField(TEXT("resultType")));
			const TCHAR* MismatchedVersion = Version == EProtocolVersion::Version2024_11_05 ? TEXT("2025-06-18") : TEXT("2024-11-05");
			const TUniquePtr<FHttpServerResponse> Mismatch = Post(Server, ListBody, SessionId, MismatchedVersion);
			if (!Mismatch.IsValid()) { return; }
			TestEqual("A different negotiated version is rejected", Mismatch->Code, EHttpServerResponseCodes::BadRequest);
			const TOptional<EProtocolVersion> Selected = SelectInitializationProtocolVersion(Identifier, DefaultMaximumProtocolVersion);
			if (TestTrue("Typed initialization selects a version", Selected.IsSet()))
			{
				TestEqual("Typed initialization agrees with the wire", Selected.GetValue(), Version);
			}
		});
	}

	It("keeps instance metadata stable across initialization sessions and discovery", [this]()
	{
		FModelContextProtocolServer Servers[2];
		FString PreviousSessionId;
		for (FModelContextProtocolServer& Server : Servers)
		{
			for (int32 RequestIndex = 0; RequestIndex < 2; ++RequestIndex)
			{
				const TUniquePtr<FHttpServerResponse> Response = Post(Server, TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":\"instance-test\",\"version\":\"1\"}}}"));
				if (!Response.IsValid()) { return; }
				const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
				if (!Envelope.IsValid()) { return; }
				const TSharedPtr<FJsonObject>* Result = nullptr;
				if (!TestTrue("Initialization returns a result", Envelope->TryGetObjectField(TEXT("result"), Result)) || !Result || !Result->IsValid()) { return; }
				CheckInstanceMetadata(**Result);
				const TArray<FString>* SessionHeaders = Response->Headers.Find(TEXT("Mcp-Session-Id"));
				if (!SessionHeaders || SessionHeaders->Num() != 1) { AddError(TEXT("Initialization returns a session")); return; }
				TestNotEqual("Each initialization creates a distinct session", (*SessionHeaders)[0], PreviousSessionId);
				PreviousSessionId = (*SessionHeaders)[0];
			}
			FHttpServerRequest Request;
			const FTCHARToUTF8 Body(TEXT("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"server/discover\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}}}}"));
			Request.Body.Append(reinterpret_cast<const uint8*>(Body.Get()), Body.Length());
			Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2026-07-28")});
			Request.Headers.Add(TEXT("Mcp-Method"), {TEXT("server/discover")});
			TUniquePtr<FHttpServerResponse> Response;
			TestTrue("Discovery is handled", FServerAccessor::ProcessPostRequest(Server, Request, [&Response](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); }));
			if (!Response.IsValid()) { return; }
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			const TSharedPtr<FJsonObject>* Result = nullptr;
			if (!TestTrue("Discovery returns a result", Envelope->TryGetObjectField(TEXT("result"), Result)) || !Result || !Result->IsValid()) { return; }
			CheckInstanceMetadata(**Result);
			const TSharedPtr<FJsonObject>* Metadata = nullptr;
			if (!(*Result)->TryGetObjectField(TEXT("_meta"), Metadata) || !Metadata || !Metadata->IsValid()) { return; }
			TestTrue("Discovery retains protocol server metadata", (*Metadata)->HasTypedField<EJson::Object>(TEXT("io.modelcontextprotocol/serverInfo")));
			TestEqual("Discovery retains its complete result type", (*Result)->GetStringField(TEXT("resultType")), FString(TEXT("complete")));
		}
	});

	for (const EProtocolVersion Version : {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28})
	{
		It(FString::Printf(TEXT("rejects an embedded null suffix for %s"), ToString(Version)), [this, Version]()
		{
			const FString IdentifierText = FString(ToString(Version)) + TEXT("_junk");
			FString Identifier = FString::ConstructFromPtrSize(*IdentifierText, IdentifierText.Len());
			Identifier[FString(ToString(Version)).Len()] = TCHAR(0);
			TestEqual(TEXT("the fixture retains its full length"), Identifier.Len(), IdentifierText.Len());
			TestEqual(TEXT("the fixture contains an embedded null"), Identifier[FString(ToString(Version)).Len()], TCHAR(0));
			TestFalse(TEXT("the complete identifier has no supported identity"), ParseProtocolVersion(Identifier).IsSet());
			const TOptional<EProtocolVersion> Selected = SelectInitializationProtocolVersion(Identifier, DefaultMaximumProtocolVersion);
			if (!TestTrue(TEXT("initialization selects its fallback"), Selected.IsSet())) { return; }
			TestEqual(TEXT("the invalid identifier uses the preferred initialization version"), Selected.GetValue(), EProtocolVersion::Version2025_11_25);
			FModelContextProtocolServer Server;
			const FString Body = FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"%s\\u0000junk\",\"capabilities\":{},\"clientInfo\":{\"name\":\"identity-test\",\"version\":\"1\"}}}"), ToString(Version));
			const TUniquePtr<FHttpServerResponse> Response = Post(Server, Body);
			if (!Response.IsValid()) { return; }
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			const TSharedPtr<FJsonObject>* Result = nullptr;
			if (!TestTrue(TEXT("initialization returns a result"), Envelope->TryGetObjectField(TEXT("result"), Result)) || !Result || !Result->IsValid()) { return; }
			TestEqual(TEXT("wire initialization uses the fallback"), (*Result)->GetStringField(TEXT("protocolVersion")), FString(ProtocolVersion));
		});
	}

	It("uses the configured protocol version as the support boundary", [this]()
	{
		struct FBoundaryCase
		{
			EProtocolVersion MaximumProtocolVersion;
			TArray<FString> ExpectedVersions;
		};

		const TArray<FBoundaryCase> Cases = {
			{EProtocolVersion::Version2024_11_05, {TEXT("2024-11-05")}},
			{EProtocolVersion::Version2025_06_18, {TEXT("2025-06-18"), TEXT("2024-11-05")}},
			{EProtocolVersion::Version2025_11_25, {TEXT("2025-11-25"), TEXT("2025-06-18"), TEXT("2024-11-05")}},
			{EProtocolVersion::Version2026_07_28, {TEXT("2026-07-28"), TEXT("2025-11-25"), TEXT("2025-06-18"), TEXT("2024-11-05")}},
		};
		for (const FBoundaryCase& Case : Cases)
		{
			TestTrue("Advertisement follows the selected catalogue boundary", GetEnabledProtocolVersions(Case.MaximumProtocolVersion) == Case.ExpectedVersions);
			for (const FProtocolVersionInfo& Entry : GetProtocolVersions())
			{
				TestEqual("Request support follows the advertisement", IsProtocolVersionSupported(Entry.Version, Case.MaximumProtocolVersion), Case.ExpectedVersions.Contains(Entry.Identifier));
			}
		}
	});

	It("reports only initialization versions through the compatibility list", [this]()
	{
		for (const FString& Identifier : GetSupportedProtocolVersions())
		{
			bool bIsInitializationVersion = false;
			for (const FProtocolVersionInfo& Entry : GetProtocolVersions())
			{
				bIsInitializationVersion |= Identifier == Entry.Identifier && Entry.Selection == EProtocolVersionSelection::Initialization;
			}
			TestTrue("The compatibility list excludes request-metadata versions", bIsInitializationVersion);
		}
	});

	It("uses the newest supported initialization version as the fallback", [this]()
	{
		UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
		Settings->MaximumProtocolVersion = EProtocolVersion::Version2025_06_18;
		const TOptional<EProtocolVersion> Selected = SelectInitializationProtocolVersion(TEXT("2025-11-25"), Settings->MaximumProtocolVersion);
		if (!TestTrue("Initialization has a fallback", Selected.IsSet())) { return; }
		TestEqual("The fallback respects the selected boundary", Selected.GetValue(), EProtocolVersion::Version2025_06_18);
	});

	for (const FString Requested : {TEXT("zzz"), TEXT(""), TEXT("2025-11-26"), TEXT("draft"), TEXT("9999-99-99"), TEXT("2099-01-01"), TEXT(" 2025-11-25"), TEXT("2025-11-25 ")})
	{
		It(FString::Printf(TEXT("does not parse unsupported identifier [%s]"), *Requested), [this, Requested]()
		{
			TestFalse("An unknown identifier has no typed identity", ParseProtocolVersion(Requested).IsSet());
			const TOptional<EProtocolVersion> Selected = SelectInitializationProtocolVersion(Requested, DefaultMaximumProtocolVersion);
			if (!TestTrue("Initialization has a fallback", Selected.IsSet())) { return; }
			TestEqual("Only initialization can offer a replacement", Selected.GetValue(), EProtocolVersion::Version2025_11_25);
		});
	}

	It("does not select a request-metadata revision through initialization", [this]()
	{
		const TOptional<EProtocolVersion> Selected = SelectInitializationProtocolVersion(TEXT("2026-07-28"), DefaultMaximumProtocolVersion);
		if (!TestTrue("Initialization retains an enabled fallback", Selected.IsSet())) { return; }
		TestEqual("The fallback uses initialization", Selected.GetValue(), EProtocolVersion::Version2025_11_25);
		TestEqual("The compatibility wrapper uses the same selection", NegotiateProtocolVersion(TEXT("2026-07-28")), FString(ToString(Selected.GetValue())));
		TestEqual("The compatibility default uses the same selection", FString(ProtocolVersion), FString(ToString(Selected.GetValue())));
	});

	It("answers a bootstrap ping without fixing the later negotiated version", [this]()
	{
		FModelContextProtocolServer Server;
		const TUniquePtr<FHttpServerResponse> Response = Post(Server, TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"bootstrap\",\"method\":\"ping\"}"));
		if (!Response.IsValid()) { return; }
		const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
		if (!Envelope.IsValid()) { return; }
		TestEqual("Bootstrap succeeds", Response->Code, EHttpServerResponseCodes::Ok);
		TestFalse("Bootstrap returns no session header", Response->Headers.Contains(TEXT("Mcp-Session-Id")));
		TestEqual("Bootstrap retains the JSON-RPC identifier", Envelope->GetStringField(TEXT("id")), FString(TEXT("bootstrap")));
		const TSharedPtr<FJsonObject>* BootstrapResult = nullptr;
		if (!TestTrue("Bootstrap has a result", Envelope->TryGetObjectField(TEXT("result"), BootstrapResult))) { return; }
		TestTrue("Bootstrap has an empty result", (*BootstrapResult)->Values.IsEmpty());

		const TUniquePtr<FHttpServerResponse> InitializeResponse = Post(Server, TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},\"clientInfo\":{\"name\":\"bootstrap-test\",\"version\":\"1\"}}}"));
		if (!InitializeResponse.IsValid()) { return; }
		const TSharedPtr<FJsonObject> InitializeEnvelope = ParseResponse(*InitializeResponse);
		if (!InitializeEnvelope.IsValid()) { return; }
		TestEqual("Initialization succeeds after bootstrap", InitializeResponse->Code, EHttpServerResponseCodes::Ok);
		TestTrue("Initialization returns a session header", InitializeResponse->Headers.Contains(TEXT("Mcp-Session-Id")));
		const TSharedPtr<FJsonObject>* InitializeResult = nullptr;
		if (!TestTrue("Initialization has a result", InitializeEnvelope->TryGetObjectField(TEXT("result"), InitializeResult))) { return; }
		TestEqual("Initialization can select an older revision", (*InitializeResult)->GetStringField(TEXT("protocolVersion")), FString(TEXT("2024-11-05")));
	});

	It("retains an active session version after the configured maximum decreases", [this]
	{
		UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
		Settings->MaximumProtocolVersion = EProtocolVersion::Version2025_11_25;
		FModelContextProtocolServer Server;
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("retained-version"), EProtocolVersion::Version2025_11_25);
		Settings->MaximumProtocolVersion = EProtocolVersion::Version2024_11_05;
		const TUniquePtr<FHttpServerResponse> Response = Post(Server, TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":{}}"), Session->ID, TEXT("2025-11-25"));
		if (!Response.IsValid()) { return; }
		TestEqual("The existing session remains valid", Response->Code, EHttpServerResponseCodes::Ok);
	});

	It("retains injected exact versions across concurrent deferred completions with equal request identifiers", [this]()
	{
		TArray<TUniquePtr<FHttpServerResponse>> Responses;
		Responses.SetNum(GetProtocolVersions().Num());
		FModelContextProtocolServer Server;
		const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
		Tool->Name = TEXT("version_deferred_completion");
		Tool->bDeferCompletion = true;
		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		Module.AddTool(Tool);
		ON_SCOPE_EXIT
		{
			Tool->CompleteAllDeferred();
			Module.RemoveTool(Tool);
		};
		TArray<TSharedRef<FModelContextProtocolSession>> Sessions;
		const TSharedPtr<FJsonValue> RequestId = MakeShared<FJsonValueString>(TEXT("same-request"));
		int32 Index = 0;
		for (const FProtocolVersionInfo& Entry : GetProtocolVersions())
		{
			const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, Entry.Identifier, Entry.Version);
			Sessions.Add(Session);
			TestEqual("The session retains its explicit identity", Session->NegotiatedProtocolVersion, Entry.Version);
			FHttpServerRequest Request;
			TestTrue("The tool starts under the injected selection", FServerAccessor::RunToolCall(Server, Session, RequestId, Tool->Name, Request, nullptr, [&Responses, Index](TUniquePtr<FHttpServerResponse>&& Response) { Responses[Index] = MoveTemp(Response); }));
			++Index;
		}
		if (!TestEqual("All revisions have an active invocation", Tool->DeferredCompletions.Num(), Sessions.Num())) { return; }
		for (int32 CompletionIndex = Sessions.Num() - 1; CompletionIndex >= 0; --CompletionIndex)
		{
			Tool->CompleteDeferredByOrder(CompletionIndex);
			if (!TestTrue("The deferred invocation replies", Responses[CompletionIndex].IsValid())) { return; }
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Responses[CompletionIndex]);
			if (!Envelope.IsValid()) { return; }
			TestEqual("Equal request identifiers stay unchanged", Envelope->GetStringField(TEXT("id")), FString(TEXT("same-request")));
			const TSharedPtr<FJsonObject>* Result = nullptr;
			if (!TestTrue("The completion has a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
			const bool bResultTypeExpected = Sessions[CompletionIndex]->NegotiatedProtocolVersion == EProtocolVersion::Version2026_07_28;
			TestEqual("Completion uses its own selected version", (*Result)->HasField(TEXT("resultType")), bResultTypeExpected);
			TestEqual("Only initialization revisions return a session header", Responses[CompletionIndex]->Headers.Contains(TEXT("Mcp-Session-Id")), !bResultTypeExpected);
			TestTrue("The completed invocation is removed", Sessions[CompletionIndex]->RequestState.ActiveRequests.IsEmpty());
		}
		TestTrue("The default maximum enables 2026 routing", IsProtocolVersionSupported(EProtocolVersion::Version2026_07_28, DefaultMaximumProtocolVersion));
	});
}

#endif
