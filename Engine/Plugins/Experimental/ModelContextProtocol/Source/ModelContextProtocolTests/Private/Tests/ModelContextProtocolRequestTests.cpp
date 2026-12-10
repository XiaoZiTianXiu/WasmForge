// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolSettings.h"
#include "ModelContextProtocolUtils.h"
#include "ModelContextProtocolServerAccessor.h"
#include "ModelContextProtocolTestCase.h"
#include "ModelContextProtocolTestUtilities.h"
#include "Mocks/MockModelContextProtocolTool.h"

#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HttpServerRequest.h"
#include "IModelContextProtocolModule.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FModelContextProtocolRequestTests, "AIAssistant.ModelContextProtocol.Request", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	uint32 ListenerPorts[2] = {};
	uint32 StartOnAvailablePort(FModelContextProtocolServer& Server, const FString& UrlPath, int32 ListenerIndex = 0);
	FHttpServerRequest MakeRequest(const FString& Body);
	TUniquePtr<FHttpServerResponse> Send(FModelContextProtocolServer& Server, const FHttpServerRequest& Request);
	TSharedPtr<FJsonObject> ParseResponse(const FHttpServerResponse& Response);
	FString Initialize(FModelContextProtocolServer& Server, const FString& Version);
	FHttpServerRequest MakeMetadataRequest(const FString& Version, const FString& Method = TEXT("server/discover"));
	void CheckSelectionError(FModelContextProtocolServer& Server, const FHttpServerRequest& Request, int32 ErrorCode);
	UE::ModelContextProtocol::EProtocolVersion PreviousMaximumProtocolVersion = UE::ModelContextProtocol::DefaultMaximumProtocolVersion;
END_DEFINE_SPEC(FModelContextProtocolRequestTests)

// Starts Server on the port cached for ListenerIndex, or on another available port, and caches the port that Server started on.
uint32 FModelContextProtocolRequestTests::StartOnAvailablePort(FModelContextProtocolServer& Server, const FString& UrlPath, int32 ListenerIndex)
{
	uint32& ListenerPort = ListenerPorts[ListenerIndex];
	ListenerPort = UE::ModelContextProtocol::Tests::StartOnAvailablePort(Server, UrlPath, ListenerPort);
	return ListenerPort;
}

FHttpServerRequest FModelContextProtocolRequestTests::MakeMetadataRequest(const FString& Version, const FString& Method)
{
	FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"%s\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"%s\",\"io.modelcontextprotocol/clientCapabilities\":{}}}}"), *Method, *Version));
	Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {Version});
	Request.Headers.Add(TEXT("Mcp-Method"), {Method});
	return Request;
}

void FModelContextProtocolRequestTests::CheckSelectionError(FModelContextProtocolServer& Server, const FHttpServerRequest& Request, int32 ErrorCode)
{
	const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
	if (!Response.IsValid()) { return; }
	TestEqual("Selection rejects the request with 400", Response->Code, EHttpServerResponseCodes::BadRequest);
	TestFalse("Selection cannot issue a session", Response->Headers.Contains(TEXT("Mcp-Session-Id")));
	const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
	if (!Envelope.IsValid()) { return; }
	TestEqual("Selection preserves the request id", Envelope->GetStringField(TEXT("id")), FString(TEXT("selection")));
	TestFalse("Selection errors cannot contain a result", Envelope->HasField(TEXT("result")));
	const TSharedPtr<FJsonObject>* Error = nullptr;
	if (!TestTrue("Selection returns a JSON-RPC error", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
	TestEqual("Selection uses the expected error code", (*Error)->GetNumberField(TEXT("code")), static_cast<double>(ErrorCode));
	if (ErrorCode == -32022)
	{
		const TSharedPtr<FJsonObject>* Data = nullptr;
		if (!TestTrue("Unsupported versions include error data", (*Error)->TryGetObjectField(TEXT("data"), Data))) { return; }
		const TArray<FString>* Versions = Request.Headers.Find(TEXT("Mcp-Protocol-Version"));
		if (Versions && Versions->Num() == 1) { TestEqual("The requested version is preserved", (*Data)->GetStringField(TEXT("requested")), (*Versions)[0]); }
		TArray<FString> Supported;
		TestTrue("Supported versions are strings", (*Data)->TryGetStringArrayField(TEXT("supported"), Supported));
		TestEqual("Supported versions match the enabled catalogue", Supported, UE::ModelContextProtocol::GetEnabledProtocolVersions(GetDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion));
	}
}

FHttpServerRequest FModelContextProtocolRequestTests::MakeRequest(const FString& Body)
{
	FHttpServerRequest Request;
	Request.Verb = EHttpServerRequestVerbs::VERB_POST;
	const FTCHARToUTF8 EncodedBody(*Body);
	Request.Body.Append(reinterpret_cast<const uint8*>(EncodedBody.Get()), EncodedBody.Length());
	return Request;
}

TUniquePtr<FHttpServerResponse> FModelContextProtocolRequestTests::Send(FModelContextProtocolServer& Server, const FHttpServerRequest& Request)
{
	using namespace UE::ModelContextProtocol;
	TUniquePtr<FHttpServerResponse> Response;
	const FHttpResultCallback OnComplete = [&Response](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); };
	bool bHandled = false;
	switch (Request.Verb)
	{
		case EHttpServerRequestVerbs::VERB_POST: bHandled = FServerAccessor::ProcessPostRequest(Server, Request, OnComplete); break;
		case EHttpServerRequestVerbs::VERB_GET: bHandled = FServerAccessor::ProcessGetRequest(Server, Request, OnComplete); break;
		case EHttpServerRequestVerbs::VERB_DELETE: bHandled = FServerAccessor::ProcessDeleteRequest(Server, Request, OnComplete); break;
		case EHttpServerRequestVerbs::VERB_OPTIONS: bHandled = FServerAccessor::ProcessOptionsRequest(Server, Request, OnComplete); break;
		default: break;
	}
	TestTrue("The request is handled", bHandled);
	TestTrue("The request produces a response", Response.IsValid());
	return Response;
}

TSharedPtr<FJsonObject> FModelContextProtocolRequestTests::ParseResponse(const FHttpServerResponse& Response)
{
	if (!TestFalse("The response has a JSON body", Response.Body.IsEmpty())) { return nullptr; }
	const FString Body(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response.Body.GetData()), Response.Body.Num()));
	TSharedPtr<FJsonObject> Object;
	TestTrue("The response is valid JSON", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Object));
	return Object;
}

FString FModelContextProtocolRequestTests::Initialize(FModelContextProtocolServer& Server, const FString& Version)
{
	const FString Body = FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"%s\",\"capabilities\":{},\"clientInfo\":{\"name\":\"request-test\",\"version\":\"1\"}}}"), *Version);
	const TUniquePtr<FHttpServerResponse> Response = Send(Server, MakeRequest(Body));
	if (!Response.IsValid()) { return FString(); }
	TestEqual("Initialization succeeds", Response->Code, EHttpServerResponseCodes::Ok);
	const TArray<FString>* Headers = Response->Headers.Find(TEXT("Mcp-Session-Id"));
	if (!Headers || Headers->Num() != 1) { AddError(TEXT("Initialization issues a session")); return FString(); }
	return (*Headers)[0];
}

void FModelContextProtocolRequestTests::Define()
{
	using namespace UE::ModelContextProtocol;

	BeforeEach([this]()
	{
		AddExpectedError(TEXT("HttpListener unable to bind"), EAutomationExpectedErrorFlags::Contains, -1);
		AddExpectedError(TEXT("MCP server listener could not start on port"), EAutomationExpectedErrorFlags::Contains, -1);
		UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
		PreviousMaximumProtocolVersion = Settings->MaximumProtocolVersion;
		Settings->MaximumProtocolVersion = DefaultMaximumProtocolVersion;
	});

	AfterEach([this]()
	{
		GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion = PreviousMaximumProtocolVersion;
	});

	It("SessionHeaderCardinality", [this]()
	{
		for (const FString Method : {TEXT("POST"), TEXT("GET"), TEXT("DELETE")})
		{
			for (const int32 HeaderCount : {0, 2})
			{
				Tests::RunTestCase(*this, FString::Printf(TEXT("rejects %d session header values for %s without ending the session"), HeaderCount, *Method), [this, Method, HeaderCount]()
				{
					FModelContextProtocolServer Server;
					const FString SessionId = Initialize(Server, TEXT("2025-11-25"));
					if (!TestFalse(TEXT("initialization creates a session"), SessionId.IsEmpty())) { return; }
					FHttpServerRequest Request = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}"));
					TArray<FString> Headers;
					for (int32 Index = 0; Index < HeaderCount; ++Index) { Headers.Add(SessionId); }
					Request.Headers.Add(TEXT("Mcp-Session-Id"), Headers);
					TUniquePtr<FHttpServerResponse> Response;
					const FHttpResultCallback Capture = [&Response](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); };
					if (Method == TEXT("POST")) { UE::ModelContextProtocol::FServerAccessor::ProcessPostRequest(Server, Request, Capture); }
					else if (Method == TEXT("GET")) { UE::ModelContextProtocol::FServerAccessor::ProcessGetRequest(Server, Request, Capture); }
					else { UE::ModelContextProtocol::FServerAccessor::ProcessDeleteRequest(Server, Request, Capture); }
					if (!TestTrue(TEXT("malformed headers receive a response"), Response.IsValid())) { return; }
					TestEqual(TEXT("malformed headers return 400"), Response->Code, EHttpServerResponseCodes::BadRequest);
					TestTrue(TEXT("the existing session remains registered"), UE::ModelContextProtocol::FServerAccessor::HasSession(Server, SessionId));
				});
			}
		}
	});

	It("JsonContainerDepth", [this]()
	{
		for (const FString Shape : {TEXT("array"), TEXT("object"), TEXT("mixed"), TEXT("duplicate")})
		{
			for (const int32 Depth : {MaximumJsonContainerDepth - 1, MaximumJsonContainerDepth, MaximumJsonContainerDepth + 1})
			{
				Tests::RunTestCase(*this, FString::Printf(TEXT("handles %s request containers at depth %d"), *Shape, Depth), [this, Shape, Depth]()
				{
					FString Nested;
					FString Closings;
					for (int32 Index = 1; Index < Depth; ++Index)
					{
						const bool bObject = Shape == TEXT("object") || (Shape == TEXT("mixed") && Index % 2 == 0);
						Nested += bObject ? TEXT("{\"child\":") : TEXT("[");
						Closings.InsertAt(0, bObject ? TEXT('}') : TEXT(']'));
					}
					Nested += TEXT("0") + Closings;
					const FString Body = TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"extra\":") + Nested + (Shape == TEXT("duplicate") ? TEXT(",\"extra\":0}") : TEXT("}"));
					FModelContextProtocolServer Server;
					const TUniquePtr<FHttpServerResponse> Response = Send(Server, MakeRequest(Body));
					if (!Response.IsValid()) { return; }
					const bool bExceedsLimit = Depth > MaximumJsonContainerDepth;
					TestEqual("The request respects the container boundary", Response->Code, bExceedsLimit ? EHttpServerResponseCodes::BadRequest : EHttpServerResponseCodes::Ok);
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					if (!Envelope.IsValid()) { return; }
					if (bExceedsLimit)
					{
						const TSharedPtr<FJsonObject>* Error = nullptr;
						if (!TestTrue("Excessive depth returns an error", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
						TestEqual("Depth rejection is InvalidRequest rather than invalid syntax", (*Error)->GetNumberField(TEXT("code")), -32600.0);
						TestEqual("The depth error names the internal limit", (*Error)->GetStringField(TEXT("message")), FString::Printf(TEXT("JSON body exceeds the maximum JSON container depth of %d."), MaximumJsonContainerDepth));
						TestFalse("Rejection publishes no result", Envelope->HasField(TEXT("result")));
						TestEqual("Rejection creates no session", FServerAccessor::GetSessionCount(Server), 0);
					}
					else { TestTrue("Accepted depth preserves ping handling", Envelope->HasField(TEXT("result"))); }
					const TUniquePtr<FHttpServerResponse> Followup = Send(Server, MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}")));
					if (Followup.IsValid()) { TestEqual("A normal request succeeds afterward", Followup->Code, EHttpServerResponseCodes::Ok); }
				});
			}
		}

		Tests::RunTestCase(*this, "rejects excessive non-object roots before DOM construction", [this]()
		{
			FString Body;
			for (int32 Depth = 0; Depth <= MaximumJsonContainerDepth; ++Depth) { Body += TEXT("["); }
			Body += TEXT("0");
			for (int32 Depth = 0; Depth <= MaximumJsonContainerDepth; ++Depth) { Body += TEXT("]"); }
			FModelContextProtocolServer Server;
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, MakeRequest(Body));
			if (!Response.IsValid()) { return; }
			TestEqual("A deep non-object root returns 400", Response->Code, EHttpServerResponseCodes::BadRequest);
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			const TSharedPtr<FJsonObject>* Error = nullptr;
			if (!TestTrue("The non-object root returns an error", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
			TestEqual("The root hits the pre-DOM limit rather than the object check", (*Error)->GetStringField(TEXT("message")), FString::Printf(TEXT("JSON body exceeds the maximum JSON container depth of %d."), MaximumJsonContainerDepth));
		});
	});

	It("JsonSyntax", [this]()
	{
		struct FInvalidJsonCase
		{
			const TCHAR* Name;
			FString Body;
		};
		const TArray<FInvalidJsonCase> Cases =
		{
			{TEXT("nested mismatched delimiters"), TEXT("{\"extra\":[}}")},
			{TEXT("array trailing comma"), TEXT("[1,]")},
			{TEXT("uppercase true literal"), TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"extra\":True}")},
			{TEXT("uppercase null literal"), TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"extra\":NULL}")},
			{TEXT("NaN number"), TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"extra\":NaN}")},
			{TEXT("positive infinity number"), TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"extra\":Inf}")},
			{TEXT("negative infinity number"), TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"extra\":-Inf}")},
			{TEXT("unescaped control character"), FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"extra\":\"%c\"}"), TCHAR(0x0001))}
		};
		for (const FInvalidJsonCase& Case : Cases)
		{
			Tests::RunTestCase(*this, Case.Name, [this, Case]()
			{
				FModelContextProtocolServer Server;
				const TUniquePtr<FHttpServerResponse> Response = Send(Server, MakeRequest(Case.Body));
				if (!Response.IsValid()) { return; }
				TestEqual("Invalid JSON returns 400", Response->Code, EHttpServerResponseCodes::BadRequest);
				const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
				if (!Envelope.IsValid()) { return; }
				const TSharedPtr<FJsonObject>* Error = nullptr;
				if (!TestTrue("Invalid JSON returns a JSON-RPC error", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
				TestEqual("Invalid JSON returns ParseError", (*Error)->GetNumberField(TEXT("code")), -32700.0);
			});
		}

		struct FJsonEncodingCase
		{
			const TCHAR* Name;
			TArray<uint8> Bytes;
			bool bValid;
		};
		const TArray<FJsonEncodingCase> EncodingCases =
		{
			{TEXT("valid UTF-8 replacement character"), {0xEF, 0xBF, 0xBD}, true},
			{TEXT("overlong UTF-8 sequence"), {0xC0, 0xAF}, false},
			{TEXT("isolated UTF-8 continuation byte"), {0x80}, false},
			{TEXT("invalid byte before a replacement character"), {0x80, 0xEF, 0xBF, 0xBD}, false},
			{TEXT("UTF-8 encoded surrogate"), {0xED, 0xA0, 0x80}, false},
			{TEXT("UTF-8 code point above Unicode range"), {0xF4, 0x90, 0x80, 0x80}, false}
		};
		for (const FJsonEncodingCase& Case : EncodingCases)
		{
			Tests::RunTestCase(*this, Case.Name, [this, Case]()
			{
				static constexpr ANSICHAR Prefix[] = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\",\"extra\":\"";
				static constexpr ANSICHAR Suffix[] = "\"}";
				FHttpServerRequest Request;
				Request.Verb = EHttpServerRequestVerbs::VERB_POST;
				Request.Body.Append(reinterpret_cast<const uint8*>(Prefix), UE_ARRAY_COUNT(Prefix) - 1);
				Request.Body.Append(Case.Bytes);
				Request.Body.Append(reinterpret_cast<const uint8*>(Suffix), UE_ARRAY_COUNT(Suffix) - 1);
				FModelContextProtocolServer Server;
				const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
				if (!Response.IsValid()) { return; }
				TestEqual("UTF-8 validity selects the HTTP response", Response->Code, Case.bValid ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::BadRequest);
				if (Case.bValid) { return; }
				const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
				if (!Envelope.IsValid()) { return; }
				const TSharedPtr<FJsonObject>* Error = nullptr;
				if (!TestTrue("Invalid UTF-8 returns an error", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
				TestEqual("Invalid UTF-8 returns ParseError", (*Error)->GetNumberField(TEXT("code")), -32700.0);
			});
		}
	});
	It("InitializationFallbackFields", [this]()
	{
		struct FFallbackCase
		{
			const TCHAR* Name;
			const TCHAR* RequestedVersion;
			const TCHAR* Fields;
			bool bAccepted;
		};
		const TCHAR* EmptyClientFields = TEXT("\"capabilities\":{},\"clientInfo\":{\"name\":\"client\",\"version\":\"1\"}");
		const TArray<FFallbackCase> Cases =
		{
			{TEXT("empty version"), TEXT(""), EmptyClientFields, true},
			{TEXT("unknown version"), TEXT("zzz"), EmptyClientFields, true},
			{TEXT("adjacent version"), TEXT("2025-11-26"), EmptyClientFields, true},
			{TEXT("draft version"), TEXT("draft"), EmptyClientFields, true},
			{TEXT("non-date version"), TEXT("9999-99-99"), EmptyClientFields, true},
			{TEXT("future version"), TEXT("2099-01-01"), EmptyClientFields, true},
			{TEXT("leading version whitespace"), TEXT(" 2025-11-25"), EmptyClientFields, true},
			{TEXT("trailing version whitespace"), TEXT("2025-11-25 "), EmptyClientFields, true},
			{TEXT("request-metadata version"), TEXT("2026-07-28"), EmptyClientFields, true},
			{TEXT("unknown capability extension"), TEXT("2099-01-01"), TEXT("\"capabilities\":{\"future\":false},\"clientInfo\":{\"name\":\"client\",\"version\":\"1\"}"), true},
			{TEXT("unknown identity extension"), TEXT("2099-01-01"), TEXT("\"capabilities\":{},\"clientInfo\":{\"name\":\"client\",\"version\":\"1\",\"future\":false}"), true},
			{TEXT("extensions remains unknown during initialization"), TEXT("2026-07-28"), TEXT("\"capabilities\":{\"extensions\":false},\"clientInfo\":{\"name\":\"client\",\"version\":\"1\"}"), true},
			{TEXT("missing capabilities"), TEXT("2099-01-01"), TEXT("\"clientInfo\":{\"name\":\"client\",\"version\":\"1\"}"), false},
			{TEXT("array capabilities"), TEXT("2099-01-01"), TEXT("\"capabilities\":[],\"clientInfo\":{\"name\":\"client\",\"version\":\"1\"}"), false},
			{TEXT("missing client info"), TEXT("2099-01-01"), TEXT("\"capabilities\":{}"), false},
			{TEXT("numeric client name"), TEXT("2099-01-01"), TEXT("\"capabilities\":{},\"clientInfo\":{\"name\":42,\"version\":\"1\"}"), false},
			{TEXT("boolean client title"), TEXT("2099-01-01"), TEXT("\"capabilities\":{},\"clientInfo\":{\"name\":\"client\",\"version\":\"1\",\"title\":false}"), false},
			{TEXT("boolean elicitation"), TEXT("2099-01-01"), TEXT("\"capabilities\":{\"elicitation\":false},\"clientInfo\":{\"name\":\"client\",\"version\":\"1\"}"), false},
			{TEXT("numeric roots listChanged"), TEXT("2099-01-01"), TEXT("\"capabilities\":{\"roots\":{\"listChanged\":1}},\"clientInfo\":{\"name\":\"client\",\"version\":\"1\"}"), false},
			{TEXT("tasks remains defined during initialization"), TEXT("2026-07-28"), TEXT("\"capabilities\":{\"tasks\":false},\"clientInfo\":{\"name\":\"client\",\"version\":\"1\"}"), false}
		};
		for (const FFallbackCase& Case : Cases)
		{
			Tests::RunTestCase(*this, Case.Name, [this, Case]()
			{
				FModelContextProtocolServer Server;
				const TSharedRef<FModelContextProtocolSession> ExistingSession = FServerAccessor::AddInitializedSession(Server, TEXT("fallback-existing-session"), EProtocolVersion::Version2024_11_05);
				const FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"%s\",%s}}"), Case.RequestedVersion, Case.Fields));
				if (!Case.bAccepted)
				{
					CheckSelectionError(Server, Request, -32602);
					TestEqual("Rejected initialization does not create a session", FServerAccessor::GetSessionCount(Server), 1);
				}
				else
				{
					const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
					if (!Response.IsValid()) { return; }
					TestEqual("Fallback initialization succeeds", Response->Code, EHttpServerResponseCodes::Ok);
					TestEqual("Fallback creates one new session", FServerAccessor::GetSessionCount(Server), 2);
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					if (!Envelope.IsValid()) { return; }
					TestFalse("Successful fallback has no error", Envelope->HasField(TEXT("error")));
					TestEqual("Fallback retains the request id", Envelope->GetStringField(TEXT("id")), FString(TEXT("selection")));
					const TSharedPtr<FJsonObject>* Result = nullptr;
					if (!TestTrue("Fallback returns a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
					TestEqual("Fallback offers the preferred initialization revision", (*Result)->GetStringField(TEXT("protocolVersion")), FString(TEXT("2025-11-25")));
					TestFalse("Fallback adds no request-metadata result type", (*Result)->HasField(TEXT("resultType")));
					const TArray<FString>* SessionHeaders = Response->Headers.Find(TEXT("Mcp-Session-Id"));
					if (!TestTrue("Fallback issues one session id", SessionHeaders && SessionHeaders->Num() == 1)) { return; }
					if (!SessionHeaders) { return; }
					const FString SessionId = (*SessionHeaders)[0];
					TestFalse("Fallback uses a separate session", SessionId == ExistingSession->ID);
					FHttpServerRequest Followup = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"tools/list\"}"));
					Followup.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
					Followup.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2025-11-25")});
					const TUniquePtr<FHttpServerResponse> FollowupResponse = Send(Server, Followup);
					if (!FollowupResponse.IsValid()) { return; }
					TestEqual("The fallback session accepts its negotiated version", FollowupResponse->Code, EHttpServerResponseCodes::Ok);
					Followup.Headers[TEXT("Mcp-Protocol-Version")] = {TEXT("2024-11-05")};
					const TUniquePtr<FHttpServerResponse> MismatchResponse = Send(Server, Followup);
					if (!MismatchResponse.IsValid()) { return; }
					TestEqual("The fallback session rejects a different version", MismatchResponse->Code, EHttpServerResponseCodes::BadRequest);
					TestFalse("Version rejection issues no session", MismatchResponse->Headers.Contains(TEXT("Mcp-Session-Id")));
					TestTrue("Version rejection keeps the fallback session", FServerAccessor::HasSession(Server, SessionId));
				}
				TestTrue("Fallback leaves the existing session intact", FServerAccessor::HasSession(Server, ExistingSession->ID));
				TestEqual("Fallback keeps the existing session version", ExistingSession->NegotiatedProtocolVersion, EProtocolVersion::Version2024_11_05);
				TestEqual("Fallback keeps the existing session status", ExistingSession->Status, EModelContextProtocolSessionStatus::Initialized);
			});
		}
	});

	It("ClientFieldValidation", [this]()
	{
		const TArray<EProtocolVersion> Versions = {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28};
		const TArray<EProtocolVersion> InitializationVersions = {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25};
		const TArray<EProtocolVersion> VersionsWithElicitation = {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28};
		const TArray<EProtocolVersion> VersionsWithSamplingTools = {EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28};
		const TArray<EProtocolVersion> VersionsWithIcons = {EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28};
		const TArray<EProtocolVersion> VersionsWithTasks = {EProtocolVersion::Version2025_11_25};
		const TArray<EProtocolVersion> VersionsWithExtensions = {EProtocolVersion::Version2026_07_28};
		const TArray<EProtocolVersion> VersionsWithImplementationTitle = {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28};
		struct FClientFieldCase
		{
			const TCHAR* Name;
			const TCHAR* Field;
			const TCHAR* Value;
			TArray<EProtocolVersion> InvalidVersions;
		};
		const TArray<FClientFieldCase> Cases =
		{
			{TEXT("empty capabilities"), TEXT("capabilities"), TEXT("{}"), {}},
			{TEXT("missing capabilities"), TEXT("capabilities"), TEXT(""), Versions},
			{TEXT("null capabilities"), TEXT("capabilities"), TEXT("null"), Versions},
			{TEXT("boolean capabilities"), TEXT("capabilities"), TEXT("false"), Versions},
			{TEXT("array capabilities"), TEXT("capabilities"), TEXT("[]"), Versions},
			{TEXT("string roots"), TEXT("capabilities"), TEXT("{\"roots\":\"invalid\"}"), Versions},
			{TEXT("string sampling"), TEXT("capabilities"), TEXT("{\"sampling\":\"invalid\"}"), Versions},
			{TEXT("string experimental"), TEXT("capabilities"), TEXT("{\"experimental\":\"invalid\"}"), Versions},
			{TEXT("non-object experimental settings"), TEXT("capabilities"), TEXT("{\"experimental\":{\"example\":false}}"), Versions},
			{TEXT("object experimental settings"), TEXT("capabilities"), TEXT("{\"experimental\":{\"example\":{\"setting\":false}}}"), {}},
			{TEXT("non-boolean roots listChanged"), TEXT("capabilities"), TEXT("{\"roots\":{\"listChanged\":1}}"), InitializationVersions},
			{TEXT("boolean roots listChanged"), TEXT("capabilities"), TEXT("{\"roots\":{\"listChanged\":false}}"), {}},
			{TEXT("boolean elicitation"), TEXT("capabilities"), TEXT("{\"elicitation\":false}"), VersionsWithElicitation},
			{TEXT("non-object elicitation form"), TEXT("capabilities"), TEXT("{\"elicitation\":{\"form\":false}}"), VersionsWithSamplingTools},
			{TEXT("non-object elicitation url"), TEXT("capabilities"), TEXT("{\"elicitation\":{\"url\":null}}"), VersionsWithSamplingTools},
			{TEXT("non-object sampling context"), TEXT("capabilities"), TEXT("{\"sampling\":{\"context\":null}}"), VersionsWithSamplingTools},
			{TEXT("non-object sampling tools"), TEXT("capabilities"), TEXT("{\"sampling\":{\"tools\":[]}}"), VersionsWithSamplingTools},
			{TEXT("boolean tasks"), TEXT("capabilities"), TEXT("{\"tasks\":false}"), VersionsWithTasks},
			{TEXT("non-object task cancel"), TEXT("capabilities"), TEXT("{\"tasks\":{\"cancel\":false}}"), VersionsWithTasks},
			{TEXT("non-object task list"), TEXT("capabilities"), TEXT("{\"tasks\":{\"list\":[]}}"), VersionsWithTasks},
			{TEXT("non-object task requests"), TEXT("capabilities"), TEXT("{\"tasks\":{\"requests\":null}}"), VersionsWithTasks},
			{TEXT("non-object task elicitation"), TEXT("capabilities"), TEXT("{\"tasks\":{\"requests\":{\"elicitation\":false}}}"), VersionsWithTasks},
			{TEXT("non-object task elicitation create"), TEXT("capabilities"), TEXT("{\"tasks\":{\"requests\":{\"elicitation\":{\"create\":false}}}}"), VersionsWithTasks},
			{TEXT("non-object task sampling"), TEXT("capabilities"), TEXT("{\"tasks\":{\"requests\":{\"sampling\":false}}}"), VersionsWithTasks},
			{TEXT("non-object task sampling createMessage"), TEXT("capabilities"), TEXT("{\"tasks\":{\"requests\":{\"sampling\":{\"createMessage\":false}}}}"), VersionsWithTasks},
			{TEXT("object task declarations"), TEXT("capabilities"), TEXT("{\"tasks\":{\"cancel\":{},\"list\":{},\"requests\":{\"elicitation\":{\"create\":{}},\"sampling\":{\"createMessage\":{}}}}}"), {}},
			{TEXT("boolean extensions"), TEXT("capabilities"), TEXT("{\"extensions\":false}"), VersionsWithExtensions},
			{TEXT("non-object extension settings"), TEXT("capabilities"), TEXT("{\"extensions\":{\"io.example/test\":false}}"), VersionsWithExtensions},
			{TEXT("unprefixed extension identifier"), TEXT("capabilities"), TEXT("{\"extensions\":{\"example\":{}}}"), VersionsWithExtensions},
			{TEXT("malformed extension identifier"), TEXT("capabilities"), TEXT("{\"extensions\":{\"io.example/bad/identifier\":{}}}"), VersionsWithExtensions},
			{TEXT("object extension settings"), TEXT("capabilities"), TEXT("{\"extensions\":{\"io.example/test\":{\"setting\":false}}}"), {}},
			{TEXT("unknown capability values"), TEXT("capabilities"), TEXT("{\"future\":false,\"another\":[]}"), {}},
			{TEXT("unknown nested capability values"), TEXT("capabilities"), TEXT("{\"roots\":{\"future\":false},\"sampling\":{\"future\":[]},\"elicitation\":{\"future\":null}}"), {}},
			{TEXT("known object capabilities"), TEXT("capabilities"), TEXT("{\"roots\":{},\"sampling\":{\"context\":{},\"tools\":{}},\"elicitation\":{\"form\":{},\"url\":{}}}"), {}},
			{TEXT("missing client info"), TEXT("clientInfo"), TEXT(""), InitializationVersions},
			{TEXT("null client info"), TEXT("clientInfo"), TEXT("null"), Versions},
			{TEXT("string client info"), TEXT("clientInfo"), TEXT("\"invalid\""), Versions},
			{TEXT("array client info"), TEXT("clientInfo"), TEXT("[]"), Versions},
			{TEXT("missing client name"), TEXT("clientInfo"), TEXT("{\"version\":\"1\"}"), Versions},
			{TEXT("missing client version"), TEXT("clientInfo"), TEXT("{\"name\":\"client\"}"), Versions},
			{TEXT("numeric client name"), TEXT("clientInfo"), TEXT("{\"name\":42,\"version\":\"1\"}"), Versions},
			{TEXT("numeric client version"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":42}"), Versions},
			{TEXT("empty client strings"), TEXT("clientInfo"), TEXT("{\"name\":\"\",\"version\":\"\"}"), {}},
			{TEXT("non-string client title"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"title\":false}"), VersionsWithImplementationTitle},
			{TEXT("non-string client description"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"description\":{}}"), VersionsWithIcons},
			{TEXT("non-string client website"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"websiteUrl\":false}"), VersionsWithIcons},
			{TEXT("non-array client icons"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"icons\":false}"), VersionsWithIcons},
			{TEXT("non-object client icon"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"icons\":[null]}"), VersionsWithIcons},
			{TEXT("missing icon source"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"icons\":[{}]}"), VersionsWithIcons},
			{TEXT("non-string icon source"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"icons\":[{\"src\":false}]}"), VersionsWithIcons},
			{TEXT("malformed icon source"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"icons\":[{\"src\":\"https://example.com/%GG\"}]}"), VersionsWithIcons},
			{TEXT("non-string icon MIME type"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"icons\":[{\"src\":\"https://example.com/icon.png\",\"mimeType\":false}]}"), VersionsWithIcons},
			{TEXT("non-array icon sizes"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"icons\":[{\"src\":\"https://example.com/icon.png\",\"sizes\":false}]}"), VersionsWithIcons},
			{TEXT("non-string icon size"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"icons\":[{\"src\":\"https://example.com/icon.png\",\"sizes\":[42]}]}"), VersionsWithIcons},
			{TEXT("non-string icon theme"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"icons\":[{\"src\":\"https://example.com/icon.png\",\"theme\":false}]}"), VersionsWithIcons},
			{TEXT("unknown icon theme"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"icons\":[{\"src\":\"https://example.com/icon.png\",\"theme\":\"Dark\"}]}"), VersionsWithIcons},
			{TEXT("optional client fields"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"title\":\"Client\",\"description\":\"Client description\",\"websiteUrl\":\"https://example.com\",\"icons\":[{\"src\":\"https://example.com/icon.png\",\"mimeType\":\"image/png\",\"sizes\":[\"any\",\"48x48\"],\"theme\":\"dark\",\"future\":false}]}"), {}},
			{TEXT("unknown client field"), TEXT("clientInfo"), TEXT("{\"name\":\"client\",\"version\":\"1\",\"future\":[]}"), {}},
			{TEXT("missing initialization protocol version"), TEXT("protocolVersion"), TEXT(""), InitializationVersions},
			{TEXT("null initialization protocol version"), TEXT("protocolVersion"), TEXT("null"), InitializationVersions},
			{TEXT("numeric initialization protocol version"), TEXT("protocolVersion"), TEXT("42"), InitializationVersions},
			{TEXT("boolean initialization protocol version"), TEXT("protocolVersion"), TEXT("false"), InitializationVersions}
		};
		for (const EProtocolVersion Version : Versions)
		{
			const bool bRequestMetadata = Version == EProtocolVersion::Version2026_07_28;
			for (const FClientFieldCase& Case : Cases)
			{
				if (bRequestMetadata && FString(Case.Field) == TEXT("protocolVersion")) { continue; }
				Tests::RunTestCase(*this, FString::Printf(TEXT("%s on %s"), Case.Name, ToString(Version)), [this, Version, bRequestMetadata, Case]()
				{
					FString Fields;
					auto AppendField = [&Fields](const TCHAR* Name, const FString& Value)
					{
						if (!Value.IsEmpty())
						{
							if (!Fields.IsEmpty()) { Fields += TEXT(","); }
							Fields += FString::Printf(TEXT("\"%s\":%s"), Name, *Value);
						}
					};
					const FString Field(Case.Field);
					AppendField(bRequestMetadata ? TEXT("io.modelcontextprotocol/protocolVersion") : TEXT("protocolVersion"), Field == TEXT("protocolVersion") ? FString(Case.Value) : FString::Printf(TEXT("\"%s\""), ToString(Version)));
					AppendField(bRequestMetadata ? TEXT("io.modelcontextprotocol/clientCapabilities") : TEXT("capabilities"), Field == TEXT("capabilities") ? FString(Case.Value) : TEXT("{}"));
					AppendField(bRequestMetadata ? TEXT("io.modelcontextprotocol/clientInfo") : TEXT("clientInfo"), Field == TEXT("clientInfo") ? FString(Case.Value) : TEXT("{\"name\":\"client\",\"version\":\"1\"}"));
					const FString Parameters = bRequestMetadata ? TEXT("{\"_meta\":{") + Fields + TEXT("}}") : TEXT("{") + Fields + TEXT("}");
					const TCHAR* Method = bRequestMetadata ? TEXT("server/discover") : TEXT("initialize");
					FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"%s\",\"params\":%s}"), Method, *Parameters));
					if (bRequestMetadata)
					{
						Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {ToString(Version)});
						Request.Headers.Add(TEXT("Mcp-Method"), {Method});
					}
					FModelContextProtocolServer Server;
					const bool bInvalid = Case.InvalidVersions.Contains(Version);
					if (bInvalid || bRequestMetadata)
					{
						GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion = EProtocolVersion::Version2025_11_25;
						CheckSelectionError(Server, Request, bInvalid ? -32602 : -32022);
						TestEqual("Rejected client fields create no session", FServerAccessor::GetSessionCount(Server), 0);
						return;
					}
					const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
					if (!Response.IsValid()) { return; }
					TestEqual("Valid client fields allow initialization", Response->Code, EHttpServerResponseCodes::Ok);
					TestEqual("Valid client fields create one session", FServerAccessor::GetSessionCount(Server), 1);
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					if (!Envelope.IsValid()) { return; }
					const TSharedPtr<FJsonObject>* Result = nullptr;
					if (TestTrue("Initialization returns a result", Envelope->TryGetObjectField(TEXT("result"), Result)))
					{
						TestEqual("Initialization keeps the requested supported revision", (*Result)->GetStringField(TEXT("protocolVersion")), FString(ToString(Version)));
					}
				});
			}
		}
	});

	It("MetadataValidation", [this]()
	{
		const TArray<TPair<FString, bool>> MetadataValues = {{TEXT(""), true}, {TEXT("{}"), true}, {TEXT("{\"extension\":false}"), true}, {TEXT("null"), false}, {TEXT("true"), false}, {TEXT("false"), false}, {TEXT("42"), false}, {TEXT("\"invalid\""), false}, {TEXT("[]"), false}};
		const TArray<TPair<FString, bool>> ProgressTokens = {{TEXT(""), true}, {TEXT("\"\""), true}, {TEXT("\"progress\""), true}, {TEXT("0"), true}, {TEXT("-1"), true}, {TEXT("9007199254740993"), true}, {TEXT("18446744073709551616"), true}, {TEXT("1.00"), true}, {TEXT("12e1"), true}, {TEXT("100e-2"), true}, {TEXT("1e309"), true}, {TEXT("0e-999999999999"), true}, {TEXT("null"), false}, {TEXT("true"), false}, {TEXT("false"), false}, {TEXT("{}"), false}, {TEXT("[]"), false}, {TEXT("0.5"), false}, {TEXT("1e-1"), false}, {TEXT("9007199254740993.1"), false}, {TEXT("1e-999999999999"), false}};
		for (const FString Version : {TEXT("2024-11-05"), TEXT("2025-06-18"), TEXT("2025-11-25")})
		{
			for (const bool bProgressToken : {false, true})
			{
				const TArray<TPair<FString, bool>> Values = bProgressToken ? ProgressTokens : MetadataValues;
				for (const FString Method : {TEXT("ping"), TEXT("tools/list"), TEXT("resources/list")})
				{
					Tests::RunTestCase(*this, FString::Printf(TEXT("validates %s for %s on %s"), bProgressToken ? TEXT("progress tokens") : TEXT("metadata shape"), *Method, *Version), [this, Version, Method, Values, bProgressToken]()
					{
						FModelContextProtocolServer Server;
						const FString SessionId = Initialize(Server, Version);
						if (SessionId.IsEmpty()) { return; }
						for (const TPair<FString, bool>& Value : Values)
						{
							const FString Metadata = bProgressToken ? (Value.Key.IsEmpty() ? TEXT("{}") : TEXT("{\"progressToken\":") + Value.Key + TEXT("}")) : Value.Key;
							const FString Parameters = Metadata.IsEmpty() ? TEXT("{}") : TEXT("{\"_meta\":") + Metadata + TEXT("}");
							FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"metadata-test\",\"method\":\"%s\",\"params\":%s}"), *Method, *Parameters));
							Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
							Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {Version});
							const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
							if (!Response.IsValid()) { return; }
							TestEqual(FString::Printf(TEXT("HTTP status matches metadata validity for %s"), *Value.Key), Response->Code, Value.Value ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::BadRequest);
							const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
							if (!Envelope.IsValid()) { continue; }
							TestEqual("The response preserves the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("metadata-test")));
							TestEqual("Only valid metadata produces a result", Envelope->HasField(TEXT("result")), Value.Value);
							if (!Value.Value)
							{
								const TSharedPtr<FJsonObject>* Error = nullptr;
								if (TestTrue("Invalid metadata produces an error", Envelope->TryGetObjectField(TEXT("error"), Error)))
								{
									TestEqual("Invalid metadata uses InvalidParams", (*Error)->GetNumberField(TEXT("code")), -32602.0);
								}
							}
						}
					});
				}
			}

			Tests::RunTestCase(*this, FString::Printf(TEXT("checks notification metadata without request-only token constraints on %s"), *Version), [this, Version, MetadataValues]()
			{
				FModelContextProtocolServer Server;
				const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("metadata-test"), ParseProtocolVersion(Version).GetValue());
				TArray<TPair<FString, bool>> Values = MetadataValues;
				Values.Emplace(TEXT("{\"progressToken\":null}"), true);
				Values.Emplace(TEXT("{\"progressToken\":[]}"), true);
				for (const TPair<FString, bool>& Value : Values)
				{
					const FString Parameters = Value.Key.IsEmpty() ? TEXT("{}") : TEXT("{\"_meta\":") + Value.Key + TEXT("}");
					FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\",\"params\":%s}"), *Parameters));
					Request.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID});
					Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {Version});
					Session->Status = EModelContextProtocolSessionStatus::Initializing;
					const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
					if (!Response.IsValid()) { return; }
					TestEqual("Notification status matches metadata validity", Response->Code, Value.Value ? EHttpServerResponseCodes::Accepted : EHttpServerResponseCodes::BadRequest);
					TestEqual("Only valid metadata allows a session state change", Session->Status, Value.Value ? EModelContextProtocolSessionStatus::Initialized : EModelContextProtocolSessionStatus::Initializing);
					if (Value.Value)
					{
						TestTrue("Accepted notifications have no body", Response->Body.IsEmpty());
					}
					else
					{
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
						if (!Envelope.IsValid()) { continue; }
						TestFalse("Notification errors omit the ID", Envelope->HasField(TEXT("id")));
						const TSharedPtr<FJsonObject>* Error = nullptr;
						if (TestTrue("Invalid metadata produces an error", Envelope->TryGetObjectField(TEXT("error"), Error)))
						{
							TestEqual("Invalid metadata uses InvalidParams", (*Error)->GetNumberField(TEXT("code")), -32602.0);
						}
					}
				}
			});

			Tests::RunTestCase(*this, FString::Printf(TEXT("rejects invalid tokens before tool execution and preserves progress tokens on %s"), *Version), [this, Version, ProgressTokens]()
			{
				const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
				Tool->Name = TEXT("progress_validation_target");
				Tool->bDeferCompletion = true;
				IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
				if (!TestTrue("The tool registers", Module.AddTool(Tool))) { return; }
				ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
				TGuardValue<float> ProgressInterval(UE::ModelContextProtocol::ProgressIntervalSeconds, 0.01f);
				for (const TPair<FString, bool>& Value : ProgressTokens)
				{
					TArray<TUniquePtr<FHttpServerResponse>> Responses;
					FModelContextProtocolServer Server;
					ON_SCOPE_EXIT { Tool->CompleteAllDeferred(); };
					const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("progress-test"), ParseProtocolVersion(Version).GetValue());
					const FString Metadata = Value.Key.IsEmpty() ? TEXT("{}") : TEXT("{\"progressToken\":") + Value.Key + TEXT("}");
					FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"progress-test\",\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"_meta\":%s}}"), *Tool->Name, *Metadata));
					Request.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID});
					Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {Version});
					// The modelled client accepts an event stream exactly when it asks for progress.
					if (!Value.Key.IsEmpty())
					{
						Request.Headers.Add(TEXT("Accept"), {TEXT("application/json, text/event-stream")});
					}
					Tool->bRunAsyncCalled = false;
					TestTrue("The parser handles the tool request", FServerAccessor::ProcessPostRequest(Server, Request, [&Responses](TUniquePtr<FHttpServerResponse>&& Response) { Responses.Add(MoveTemp(Response)); }));
					// A stream's later events arrive in the opening response's body queue, not as further writes.
					const auto DrainEvents = [&Responses]() { return Responses.Num() == 1 && Responses[0].IsValid() ? FServerAccessor::DrainStreamingBody(Responses[0]->StreamingBodyQueue) : TArray<FString>(); };
					TestEqual(FString::Printf(TEXT("Only valid tokens execute the tool for %s"), *Value.Key), Tool->bRunAsyncCalled, Value.Value);
					if (!Value.Value)
					{
						TestTrue("Invalid tokens create no active request", Session->RequestState.ActiveRequests.IsEmpty());
						if (!TestEqual("Invalid tokens produce one response", Responses.Num(), 1)) { continue; }
						TestEqual("Invalid tokens return HTTP 400", Responses[0]->Code, EHttpServerResponseCodes::BadRequest);
						TestFalse("Invalid tokens do not open an event stream", EnumHasAnyFlags(Responses[0]->Flags, EHttpServerResponseFlags::MultipleWriteStream));
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Responses[0]);
						if (!Envelope.IsValid()) { continue; }
						TestEqual("The rejection preserves the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("progress-test")));
						const TSharedPtr<FJsonObject>* Error = nullptr;
						if (TestTrue("Invalid tokens produce an error", Envelope->TryGetObjectField(TEXT("error"), Error)))
						{
							TestEqual("Invalid tokens use InvalidParams", (*Error)->GetNumberField(TEXT("code")), -32602.0);
						}
						continue;
					}
					const bool bStreaming = !Value.Key.IsEmpty();
					TestEqual("Only a streaming client opens a stream", Responses.Num(), bStreaming ? 1 : 0);
					TestEqual("The stream opens with only its SSE comment", DrainEvents().Num(), bStreaming ? 1 : 0);
					for (int32 Progress = 1; Progress <= 2; ++Progress)
					{
						for (auto& [Identifier, Context] : Session->RequestState.ActiveRequests) { Context.LastProgressSeconds = 0.0; }
						FServerAccessor::Tick(Server, 0.016f);
						const TArray<FString> Events = DrainEvents();
						if (!TestEqual("Only streaming calls emit progress", Events.Num(), bStreaming ? 1 : 0)) { continue; }
						if (bStreaming)
						{
							const FString& Body = Events[0];
							const FString TokenField = TEXT("\"progressToken\":") + Value.Key;
							const FString ProgressField = FString::Printf(TEXT("\"progress\":%d"), Progress);
							TestTrue("Progress preserves the exact token", Body.Contains(TokenField + TEXT(","), ESearchCase::CaseSensitive) || Body.Contains(TokenField + TEXT("}"), ESearchCase::CaseSensitive));
							TestTrue("Progress increases", Body.Contains(ProgressField + TEXT(","), ESearchCase::CaseSensitive) || Body.Contains(ProgressField + TEXT("}"), ESearchCase::CaseSensitive));
						}
					}
					Tool->CompleteAllDeferred();
					TestEqual("Completion emits one final event", DrainEvents().Num(), bStreaming ? 1 : 0);
					if (!TestEqual("The call writes one response", Responses.Num(), 1) || !Responses[0].IsValid()) { continue; }
					TestEqual("Completion closes the stream", Responses[0]->StreamingBodyComplete.IsValid() && Responses[0]->StreamingBodyComplete->Load(), bStreaming);
					TestTrue("Completion removes the active request", Session->RequestState.ActiveRequests.IsEmpty());
					FServerAccessor::Tick(Server, 0.016f);
					TestEqual("Progress stops after completion", DrainEvents().Num(), 0);
					TestEqual("Completion adds no further writes", Responses.Num(), 1);
				}
			});
		}

		Tests::RunTestCase(*this, "streams a tools/call only when the most specific Accept range for its event stream allows it", [this]()
		{
			const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
			Tool->Name = TEXT("accept_negotiation_target");
			int32 RunCount = 0;
			Tool->RunFunction = [&RunCount](const TSharedPtr<FJsonObject>&)
			{
				++RunCount;
				return UE::ModelContextProtocol::MakeTextResult(TEXT("accept result"));
			};
			IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
			if (!TestTrue("The tool registers", Module.AddTool(Tool))) { return; }
			ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
			TGuardValue<float> ProgressInterval(UE::ModelContextProtocol::ProgressIntervalSeconds, 0.01f);
			// Each case lists the Accept field lines of one request; the stream is sent as `text/event-stream;charset=utf-8`.
			struct FAcceptCase
			{
				TArray<FString> FieldLines;
				bool bStreams;
			};
			const FAcceptCase AcceptCases[] = {
				{{TEXT("application/json, text/event-stream")}, true},
				{{TEXT("application/json;profile=\"x, text/event-stream, y\"")}, false},
				{{TEXT("application/json, text/event-stream;charset=utf-8;q=0, text/event-stream;q=1")}, false},
				{{TEXT("application/json, text/event-stream;q=1, text/event-stream;charset=utf-8;q=0")}, false},
				{{TEXT("application/json, text/event-stream;q=1"), TEXT("text/event-stream;charset=utf-8;q=0")}, false},
				{{TEXT("application/json, text/event-stream;q=0")}, false},
				{{TEXT("*/*")}, false},
			};
			for (const FAcceptCase& AcceptCase : AcceptCases)
			{
				const FString Accept = FString::Join(AcceptCase.FieldLines, TEXT(" | "));
				TArray<TUniquePtr<FHttpServerResponse>> Responses;
				FModelContextProtocolServer Server;
				const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("accept-test"), EProtocolVersion::Version2025_11_25);
				FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"accept-test\",\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"_meta\":{\"progressToken\":\"accept-progress\"}}}"), *Tool->Name));
				Request.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID});
				Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2025-11-25")});
				Request.Headers.Add(TEXT("Accept"), AcceptCase.FieldLines);
				RunCount = 0;
				TestTrue(FString::Printf(TEXT("The parser handles the request for %s"), *Accept), FServerAccessor::ProcessPostRequest(Server, Request, [&Responses](TUniquePtr<FHttpServerResponse>&& Response) { Responses.Add(MoveTemp(Response)); }));
				TestEqual(FString::Printf(TEXT("The tool runs once for %s"), *Accept), RunCount, 1);
				if (!TestEqual(FString::Printf(TEXT("The call writes one response for %s"), *Accept), Responses.Num(), 1) || !Responses[0].IsValid()) { continue; }
				TestEqual(FString::Printf(TEXT("Only an accepted event stream attaches a body queue for %s"), *Accept), Responses[0]->StreamingBodyQueue.IsValid(), AcceptCase.bStreams);
			}
		});

		Tests::RunTestCase(*this, "checks selected-version token types before unsupported-version handling", [this, ProgressTokens]()
		{
			GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion = EProtocolVersion::Version2025_11_25;
			FModelContextProtocolServer Server;
			for (const FString Method : {TEXT("server/discover"), TEXT("tools/list"), TEXT("resources/list")})
			{
				for (const TPair<FString, bool>& Value : ProgressTokens)
				{
					const FString TokenField = Value.Key.IsEmpty() ? FString() : TEXT(",\"progressToken\":") + Value.Key;
					FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"%s\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}%s}}}"), *Method, *TokenField));
					Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2026-07-28")});
					Request.Headers.Add(TEXT("Mcp-Method"), {Method});
					CheckSelectionError(Server, Request, Value.Value ? -32022 : -32602);
				}
			}
			TestEqual("Rejected metadata creates no sessions", FServerAccessor::GetSessionCount(Server), 0);
		});
	});

	It("ParameterValidation", [this]()
	{
		for (const FString Version : {TEXT("2024-11-05"), TEXT("2025-06-18"), TEXT("2025-11-25")})
		{
			for (const FString Method : {TEXT("ping"), TEXT("tools/list"), TEXT("resources/list")})
			{
				Tests::RunTestCase(*this, FString::Printf(TEXT("rejects malformed params and permits omission for %s on %s"), *Method, *Version), [this, Version, Method]()
				{
					FModelContextProtocolServer Server;
					const FString SessionId = Initialize(Server, Version);
					if (SessionId.IsEmpty()) { return; }
					for (const FString Value : {TEXT(""), TEXT("{}"), TEXT("null"), TEXT("true"), TEXT("false"), TEXT("42"), TEXT("\"invalid\""), TEXT("[]")})
					{
						const bool bValid = Value.IsEmpty() || Value == TEXT("{}");
						const FString ParametersField = Value.IsEmpty() ? FString() : TEXT(",\"params\":") + Value;
						FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"parameter-test\",\"method\":\"%s\"%s}"), *Method, *ParametersField));
						Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
						Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {Version});
						const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
						if (!Response.IsValid()) { return; }
						TestEqual(FString::Printf(TEXT("HTTP status matches params validity for %s"), *Value), Response->Code, bValid ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::BadRequest);
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
						if (!Envelope.IsValid()) { return; }
						TestEqual("The response preserves the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("parameter-test")));
						TestEqual("Only valid params produce a result", Envelope->HasField(TEXT("result")), bValid);
						if (!bValid)
						{
							const TSharedPtr<FJsonObject>* Error = nullptr;
							TestTrue("Malformed params produce an error", Envelope->TryGetObjectField(TEXT("error"), Error));
							if (Error != nullptr && Error->IsValid())
							{
								TestEqual("Malformed params use InvalidParams", (*Error)->GetNumberField(TEXT("code")), -32602.0);
							}
						}
					}
				});
			}

			Tests::RunTestCase(*this, FString::Printf(TEXT("rejects malformed initialized notification params before state changes for %s"), *Version), [this, Version]()
			{
				FModelContextProtocolServer Server;
				const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("parameter-test"), ParseProtocolVersion(Version).GetValue());
				for (const FString Value : {TEXT(""), TEXT("{}"), TEXT("null"), TEXT("true"), TEXT("false"), TEXT("42"), TEXT("\"invalid\""), TEXT("[]")})
				{
					const bool bValid = Value.IsEmpty() || Value == TEXT("{}");
					const FString ParametersField = Value.IsEmpty() ? FString() : TEXT(",\"params\":") + Value;
					FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"%s}"), *ParametersField));
					Request.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID});
					Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {Version});
					Session->Status = EModelContextProtocolSessionStatus::Initializing;
					const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
					if (!Response.IsValid()) { return; }
					TestEqual(FString::Printf(TEXT("Notification status matches params validity for %s"), *Value), Response->Code, bValid ? EHttpServerResponseCodes::Accepted : EHttpServerResponseCodes::BadRequest);
					TestEqual("Only valid notifications initialize the session", Session->Status, bValid ? EModelContextProtocolSessionStatus::Initialized : EModelContextProtocolSessionStatus::Initializing);
					if (bValid)
					{
						TestTrue("Accepted notifications have no response body", Response->Body.IsEmpty());
					}
					else
					{
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
						if (!Envelope.IsValid()) { continue; }
						TestFalse("Notification rejections have no ID", Envelope->HasField(TEXT("id")));
						TestFalse("Notification rejections have no result", Envelope->HasField(TEXT("result")));
						const TSharedPtr<FJsonObject>* Error = nullptr;
						TestTrue("Malformed notification params produce an error", Envelope->TryGetObjectField(TEXT("error"), Error));
						if (Error != nullptr && Error->IsValid())
						{
							TestEqual("Malformed notification params use InvalidParams", (*Error)->GetNumberField(TEXT("code")), -32602.0);
						}
					}
				}
			});
		}

		Tests::RunTestCase(*this, "keeps malformed selected-version params rejected without a session", [this]()
		{
			FModelContextProtocolServer Server;
			for (const FString Method : {TEXT("server/discover"), TEXT("tools/list"), TEXT("resources/list")})
			{
				for (const FString Value : {TEXT("null"), TEXT("true"), TEXT("false"), TEXT("42"), TEXT("\"invalid\""), TEXT("[]")})
				{
					FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"%s\",\"params\":%s}"), *Method, *Value));
					Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2026-07-28")});
					Request.Headers.Add(TEXT("Mcp-Method"), {Method});
					CheckSelectionError(Server, Request, -32602);
				}
			}
			TestEqual("Malformed requests create no sessions", FServerAccessor::GetSessionCount(Server), 0);
		});
	});

	It("ArgumentValidation", [this]()
	{
		for (const FString Version : {TEXT("2024-11-05"), TEXT("2025-06-18"), TEXT("2025-11-25")})
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("rejects malformed outer arguments before execution for %s"), *Version), [this, Version]()
			{
				IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
				const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
				Tool->Name = TEXT("argument_validation_target");
				if (!TestTrue("The target registered", Module.AddTool(Tool))) { return; }
				ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
				FModelContextProtocolServer Server;
				const FString SessionId = Initialize(Server, Version);
				if (SessionId.IsEmpty()) { return; }
				for (const FString Value : {TEXT(""), TEXT("{}"), TEXT("{\"value\":7}"), TEXT("null"), TEXT("true"), TEXT("42"), TEXT("\"invalid\""), TEXT("[]")})
				{
					const bool bValid = Value.IsEmpty() || Value.StartsWith(TEXT("{"));
					const FString ArgumentsField = Value.IsEmpty() ? FString() : TEXT(",\"arguments\":") + Value;
					FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"argument-test\",\"method\":\"tools/call\",\"params\":{\"name\":\"%s\"%s}}"), *Tool->Name, *ArgumentsField));
					Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
					Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {Version});
					Tool->bRunAsyncCalled = false;
					const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
					if (!Response.IsValid()) { return; }
					TestEqual(FString::Printf(TEXT("Invocation matches validity for %s"), *Value), Tool->bRunAsyncCalled, bValid);
					TestEqual(FString::Printf(TEXT("HTTP status matches validity for %s"), *Value), Response->Code, bValid ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::BadRequest);
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					if (!Envelope.IsValid()) { return; }
					TestEqual("The response preserves the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("argument-test")));
					if (!bValid)
					{
						TestFalse("Invalid arguments cannot produce a result", Envelope->HasField(TEXT("result")));
						const TSharedPtr<FJsonObject>* Error = nullptr;
						TestTrue("Invalid arguments produce a protocol error", Envelope->TryGetObjectField(TEXT("error"), Error));
						if (Error != nullptr && Error->IsValid())
						{
							TestEqual("Malformed arguments use InvalidParams", (*Error)->GetNumberField(TEXT("code")), -32602.0);
						}
					}
					else
					{
						TestEqual("Omitted arguments stay omitted", Tool->LastRunParams.IsValid(), !Value.IsEmpty());
						if (Value.Contains(TEXT("value")) && Tool->LastRunParams.IsValid())
						{
							TestEqual("Object arguments reach the target unchanged", Tool->LastRunParams->GetNumberField(TEXT("value")), 7.0);
						}
					}
				}
			});
		}

		for (const EProtocolVersion Version : {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28})
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("rejects malformed wrapper fields before inner execution for %s"), ToString(Version)), [this, Version]()
			{
				UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
				const bool bPreviousToolSearch = Settings->bEnableToolSearch;
				Settings->bEnableToolSearch = true;
				OnToolSearchEnabledChanged().Broadcast();
				ON_SCOPE_EXIT { Settings->bEnableToolSearch = bPreviousToolSearch; OnToolSearchEnabledChanged().Broadcast(); };
				IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
				if (!TestTrue("Tool search registered call_tool", Module.FindTool(TEXT("call_tool")).IsValid())) { return; }
				const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
				Tool->Name = TEXT("42");
				if (!TestTrue("The numeric-named target registered", Module.AddTool(Tool))) { return; }
				ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
				FModelContextProtocolServer Server;
				const TSharedPtr<FModelContextProtocolSession> Session = Version == EProtocolVersion::Version2026_07_28 ? nullptr : FServerAccessor::AddInitializedSession(Server, TEXT("argument-test"), Version).ToSharedPtr();
				for (const FString Field : {TEXT("tool_name"), TEXT("toolset_name"), TEXT("arguments")})
				{
					const TArray<FString> Values = {TEXT("null"), TEXT("true"), TEXT("42"), Field == TEXT("arguments") ? TEXT("\"invalid\"") : TEXT("{}"), TEXT("[]")};
					for (const FString& Value : Values)
					{
						TSharedPtr<FJsonObject> ParsedValue;
						const FString ValueJson = TEXT("{\"value\":") + Value + TEXT("}");
						if (!TestTrue("The malformed field fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ValueJson), ParsedValue, FJsonSerializer::EFlags::StoreNumbersAsStrings)) || !ParsedValue.IsValid()) { return; }
						const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
						Arguments->SetStringField(TEXT("tool_name"), Tool->Name);
						Arguments->SetField(Field, ParsedValue->TryGetField(TEXT("value")));
						Tool->bRunAsyncCalled = false;
						TUniquePtr<FHttpServerResponse> Response;
						int32 NumResponses = 0;
						FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueString>(TEXT("argument-test")), TEXT("call_tool"), FHttpServerRequest(), Arguments, [&Response, &NumResponses](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); ++NumResponses; });
						TestFalse(FString::Printf(TEXT("%s=%s cannot invoke the inner target"), *Field, *Value), Tool->bRunAsyncCalled);
						TestEqual("The wrapper completes exactly once", NumResponses, 1);
						if (!Response.IsValid()) { return; }
						TestEqual("Wrapper validation uses a tool result", Response->Code, EHttpServerResponseCodes::Ok);
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
						if (!Envelope.IsValid()) { return; }
						const TSharedPtr<FJsonObject>* Result = nullptr;
						TestTrue("The wrapper returns a result", Envelope->TryGetObjectField(TEXT("result"), Result));
						if (Result == nullptr || !Result->IsValid()) { return; }
						bool bIsError = false;
						(*Result)->TryGetBoolField(TEXT("isError"), bIsError);
						TestTrue(FString::Printf(TEXT("%s=%s reports a tool error"), *Field, *Value), bIsError);
						const TArray<TSharedPtr<FJsonValue>>* Content = nullptr;
						if ((*Result)->TryGetArrayField(TEXT("content"), Content) && Content != nullptr && Content->Num() > 0)
						{
							TestTrue("The validation error identifies the field", (*Content)[0]->AsObject()->GetStringField(TEXT("text")).Contains(Field));
						}
						TestEqual("Only the selected modern result gets protocol fields", (*Result)->HasField(TEXT("resultType")), Version == EProtocolVersion::Version2026_07_28);
					}
				}
				for (const bool bWithArguments : {false, true})
				{
					const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
					Arguments->SetStringField(TEXT("tool_name"), Tool->Name);
					if (bWithArguments)
					{
						const TSharedRef<FJsonObject> InnerArguments = MakeShared<FJsonObject>();
						InnerArguments->SetNumberField(TEXT("value"), 7);
						Arguments->SetObjectField(TEXT("arguments"), InnerArguments);
					}
					Tool->bRunAsyncCalled = false;
					FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueString>(TEXT("valid-argument-test")), TEXT("call_tool"), FHttpServerRequest(), Arguments);
					TestTrue("Valid wrapper fields invoke the target", Tool->bRunAsyncCalled);
					TestTrue("The wrapper supplies an argument object", Tool->LastRunParams.IsValid());
					if (Tool->LastRunParams.IsValid())
					{
						TestEqual("Optional arguments preserve their contents", Tool->LastRunParams->Values.Num(), bWithArguments ? 1 : 0);
						if (bWithArguments) { TestEqual("The argument value is preserved", Tool->LastRunParams->GetNumberField(TEXT("value")), 7.0); }
					}
				}
			});
		}

		Tests::RunTestCase(*this, "rejects non-string describe_toolsets names without coercion", [this]()
		{
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bPreviousToolSearch = Settings->bEnableToolSearch;
			Settings->bEnableToolSearch = true;
			OnToolSearchEnabledChanged().Broadcast();
			ON_SCOPE_EXIT { Settings->bEnableToolSearch = bPreviousToolSearch; OnToolSearchEnabledChanged().Broadcast(); };
			IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
			const TSharedPtr<IModelContextProtocolTool> Tool = Module.FindTool(TEXT("describe_toolsets"));
			if (!TestTrue("Tool search registered describe_toolsets", Tool.IsValid())) { return; }
			for (const FString Value : {TEXT("null"), TEXT("true"), TEXT("42"), TEXT("{}"), TEXT("[]")})
			{
				const FString ParametersJson = TEXT("{\"toolset_names\":[") + Value + TEXT("]}");
				TSharedPtr<FJsonObject> Parameters;
				if (!TestTrue("The describe fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ParametersJson), Parameters, FJsonSerializer::EFlags::StoreNumbersAsStrings))) { return; }
				const FModelContextProtocolToolResult Result = Tool->Run(Parameters);
				if (!TestTrue("Description returns a result", Result.JsonObject.IsValid())) { return; }
				TestTrue("Invalid description input is a tool error", Result.JsonObject->GetBoolField(TEXT("isError")));
				const TArray<TSharedPtr<FJsonValue>>* Content = nullptr;
				if (!TestTrue("Description returns content", Result.JsonObject->TryGetArrayField(TEXT("content"), Content)) || !TestTrue("Description content is not empty", Content && !Content->IsEmpty())) { return; }
					if (!Content) { return; }
				const TSharedPtr<FJsonObject>* ContentObject = nullptr;
				if (!TestTrue("Description content is an object", (*Content)[0].IsValid() && (*Content)[0]->TryGetObject(ContentObject) && ContentObject && ContentObject->IsValid())) { return; }
					if (!ContentObject) { return; }
				TestTrue(FString::Printf(TEXT("%s identifies the invalid field"), *Value), (*ContentObject)->GetStringField(TEXT("text")).Contains(TEXT("toolset_names")));
			}
		});
	});

	Describe("Sessionless", [this]()
	{
		for (const bool bProgress : {false, true})
		{
			It(bProgress ? TEXT("streams a result without a protocol session for a streaming client") : TEXT("returns a result without a protocol session"), [this, bProgress]()
			{
				TArray<TUniquePtr<FHttpServerResponse>> Responses;
				const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
				Tool->Name = TEXT("sessionless_result");
				IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
				Module.AddTool(Tool);
				ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
				FModelContextProtocolServer Server;
				FHttpServerRequest Request;
				Request.Headers.Add(TEXT("Mcp-Session-Id"), {TEXT("not-a-session")});
				FServerAccessor::RunToolCall(Server, nullptr, MakeShared<FJsonValueNumberString>(TEXT("9007199254740993")), Tool->Name, Request, nullptr, [&Responses](TUniquePtr<FHttpServerResponse>&& Response) { Responses.Add(MoveTemp(Response)); }, bProgress);
				TestTrue("The tool executes", Tool->bRunCalled);
				TestEqual("No protocol session was created", FServerAccessor::GetSessionCount(Server), 0);
				if (!TestEqual("The result uses one write", Responses.Num(), 1)) { return; }
				TestEqual("The call succeeds", Responses[0]->Code, EHttpServerResponseCodes::Ok);
				TestFalse("The response does not issue a session", Responses[0]->Headers.Contains(TEXT("Mcp-Session-Id")));
				TestEqual("Only a streaming client gets a body-queue stream", Responses[0]->StreamingBodyQueue.IsValid(), bProgress);
				// A streamed result arrives as the final queued event; its JSON follows the SSE data prefix.
				const FHttpServerResponse& Response = *Responses[0];
				TUniquePtr<FHttpServerResponse> ResultResponse = MakeUnique<FHttpServerResponse>();
				ResultResponse->Body = Response.Body;
				if (bProgress)
				{
					const TArray<FString> Events = FServerAccessor::DrainStreamingBody(Response.StreamingBodyQueue);
					if (!TestEqual("The stream holds the opening comment and the result", Events.Num(), 2)) { return; }
					FString Body = Events.Last();
					if (!TestTrue("The final event is an SSE data message", Body.RemoveFromStart(TEXT("event: message\r\ndata: "), ESearchCase::CaseSensitive))) { return; }
					if (!TestTrue("The final event has its delimiter", Body.RemoveFromEnd(TEXT("\r\n\r\n"), ESearchCase::CaseSensitive))) { return; }
					const FTCHARToUTF8 BodyUtf8(*Body);
					ResultResponse->Body = TArray<uint8>(reinterpret_cast<const uint8*>(BodyUtf8.Get()), BodyUtf8.Length());
				}
				const TSharedPtr<FJsonObject> Envelope = ParseResponse(*ResultResponse);
				if (!Envelope.IsValid()) { return; }
				const TSharedPtr<FJsonObject>* Result = nullptr;
				if (!TestTrue("The response contains a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
				TestEqual("The selected version adds result fields", (*Result)->GetStringField(TEXT("resultType")), FString(TEXT("complete")));
				TestTrue("The tool content remains present", (*Result)->HasField(TEXT("content")));
			});
		}

		for (const bool bCompleteOnCancel : {false, true})
		{
			It(bCompleteOnCancel ? TEXT("isolates synchronous cancellation across servers") : TEXT("isolates deferred cancellation across servers"), [this, bCompleteOnCancel]()
			{
				TArray<int32> Writes = {0, 0, 0};
				const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
				Tool->Name = TEXT("sessionless_concurrent");
				Tool->bDeferCompletion = true;
				Tool->bCompleteOnCancel = bCompleteOnCancel;
				IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
				Module.AddTool(Tool);
				ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
				FModelContextProtocolServer FirstServer;
				FModelContextProtocolServer SecondServer;
				ON_SCOPE_EXIT { Tool->CompleteAllDeferred(); };
				TSharedPtr<FHttpConnectionLiveness> Liveness = MakeShared<FHttpConnectionLiveness>();
				FHttpServerRequest DisconnectedRequest;
				DisconnectedRequest.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(Liveness);
				const TSharedPtr<FJsonValue> ClientId = MakeShared<FJsonValueNumber>(1);
				FServerAccessor::RunToolCall(FirstServer, nullptr, ClientId, Tool->Name, FHttpServerRequest(), nullptr, [&Writes](TUniquePtr<FHttpServerResponse>&&) { ++Writes[0]; });
				FServerAccessor::RunToolCall(FirstServer, nullptr, ClientId, Tool->Name, DisconnectedRequest, nullptr, [&Writes](TUniquePtr<FHttpServerResponse>&&) { ++Writes[1]; });
				FServerAccessor::RunToolCall(SecondServer, nullptr, ClientId, Tool->Name, FHttpServerRequest(), nullptr, [&Writes](TUniquePtr<FHttpServerResponse>&&) { ++Writes[2]; });
				if (!TestEqual("All equal client IDs execute", Tool->DeferredCompletions.Num(), 3)) { return; }
				TestTrue("Equal IDs on one server have different invocation identities", Tool->DeferredCompletions[0].RequestId != Tool->DeferredCompletions[1].RequestId);
				TestTrue("Equal IDs on different servers have different invocation identities", Tool->DeferredCompletions[0].RequestId != Tool->DeferredCompletions[2].RequestId);
				Liveness.Reset();
				FServerAccessor::Tick(FirstServer, 0.016f);
				TestTrue("Only the disconnected invocation receives cancellation", Tool->LastCancelledRequestId == Tool->DeferredCompletions[1].RequestId);
				TestEqual("The first connected response remains pending", Writes[0], 0);
				TestEqual("The disconnected response closes once", Writes[1], 1);
				TestEqual("The other server response remains pending", Writes[2], 0);
				Tool->CompleteAllDeferred();
				TestEqual("The first call completes once", Writes[0], 1);
				TestEqual("A late result cannot reach the disconnected response", Writes[1], 1);
				TestEqual("The other server call completes once", Writes[2], 1);
				TestEqual("The first server has no sessions", FServerAccessor::GetSessionCount(FirstServer), 0);
				TestEqual("The second server has no sessions", FServerAccessor::GetSessionCount(SecondServer), 0);
			});
		}

		It("does not route a stopped invocation into a restarted server", [this]()
		{
			int32 OldWrites = 0;
			int32 NewWrites = 0;
			int32 ReentrantWrites = 0;
			EHttpServerResponseCodes ReentrantCode = EHttpServerResponseCodes::Ok;
			const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
			Tool->Name = TEXT("sessionless_restart");
			Tool->bDeferCompletion = true;
			IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
			Module.AddTool(Tool);
			ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
			FModelContextProtocolServer Server;
			ON_SCOPE_EXIT { Tool->CancelFunction = nullptr; Tool->CompleteAllDeferred(); };
			AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, -1);
			const uint32 ListenerPort = StartOnAvailablePort(Server, TEXT("/mcp-sessionless-test"));
			if (!TestNotEqual("The isolated listener starts", ListenerPort, uint32(0))) { return; }
			const TSharedPtr<FJsonValue> ClientId = MakeShared<FJsonValueNumber>(1);
			FServerAccessor::RunToolCall(Server, nullptr, ClientId, Tool->Name, FHttpServerRequest(), nullptr, [&OldWrites](TUniquePtr<FHttpServerResponse>&&) { ++OldWrites; });
			if (!TestEqual("The first invocation starts", Tool->DeferredCompletions.Num(), 1)) { return; }
			bool bReentrantCancellationHandled = false;
			Tool->CancelFunction = [this, &Server, &ClientId, &ReentrantWrites, &ReentrantCode, &bReentrantCancellationHandled, ListenerPort, ToolName = Tool->Name](const FModelContextProtocolToolRequestId&)
			{
				if (bReentrantCancellationHandled)
				{
					return;
				}
				bReentrantCancellationHandled = true;
				TestFalse("Stop removes routes before tool cancellation", Server.IsRunning());
				Server.Stop();
				Server.Start(ListenerPort, TEXT("/mcp-reentrant-test"));
				FServerAccessor::RunToolCall(Server, nullptr, ClientId, ToolName, FHttpServerRequest(), nullptr, [&ReentrantWrites, &ReentrantCode](TUniquePtr<FHttpServerResponse>&& Response) { ++ReentrantWrites; ReentrantCode = Response->Code; });
			};
			Server.Stop();
			TestTrue("Stop cancels the old invocation", Tool->bCancelAsyncCalled);
			TestEqual("Stop closes its response once", OldWrites, 1);
			TestEqual("Stop rejects reentrant requests", ReentrantWrites, 1);
			TestEqual("Reentrant requests receive service unavailable", ReentrantCode, EHttpServerResponseCodes::ServiceUnavail);
			TestFalse("Reentrant Start cannot leave a listener running", Server.IsRunning());
			Server.Start(ListenerPort, TEXT("/mcp-sessionless-test"));
			if (!TestTrue("The replacement listener starts", Server.IsRunning())) { return; }
			FServerAccessor::RunToolCall(Server, nullptr, ClientId, Tool->Name, FHttpServerRequest(), nullptr, [&NewWrites](TUniquePtr<FHttpServerResponse>&&) { ++NewWrites; });
			if (!TestEqual("The replacement invocation starts", Tool->DeferredCompletions.Num(), 2)) { return; }
			TestTrue("Restart does not reuse invocation identity", Tool->DeferredCompletions[0].RequestId != Tool->DeferredCompletions[1].RequestId);
			Tool->CompleteDeferredByOrder(0);
			TestEqual("Old completion cannot write to the replacement", NewWrites, 0);
			Tool->CompleteDeferredByOrder(1);
			TestEqual("The replacement completes once", NewWrites, 1);
			TestEqual("The stopped response has no late write", OldWrites, 1);
		});
	});

	It("does not execute a tool cancelled from the opening response", [this]()
	{
		TArray<TUniquePtr<FHttpServerResponse>> Responses;
		const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
		Tool->Name = TEXT("opening_cancel");
		Tool->bDeferCompletion = true;
		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		Module.AddTool(Tool);
		ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
		FModelContextProtocolServer Server;
		ON_SCOPE_EXIT { Tool->CompleteAllDeferred(); };
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("opening-cancel-session"));
		const FHttpResultCallback OnComplete = [this, &Server, &Session, &Responses](TUniquePtr<FHttpServerResponse>&& Response)
		{
			Responses.Add(MoveTemp(Response));
			if (Responses.Num() == 1)
			{
				FHttpServerRequest Request = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":1}}"));
				Request.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID});
				const TUniquePtr<FHttpServerResponse> CancelResponse = Send(Server, Request);
				if (CancelResponse.IsValid()) { TestEqual("The cancellation notification is accepted", CancelResponse->Code, EHttpServerResponseCodes::Accepted); }
			}
		};
		FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueNumber>(1), Tool->Name, FHttpServerRequest(), nullptr, OnComplete, true);
		TestFalse("Cancelled work never reaches RunAsync", Tool->bRunAsyncCalled);
		TestTrue("No cancelled invocation starts in the background", Tool->DeferredCompletions.IsEmpty());
		TestEqual("Only the opening write occurs", Responses.Num(), 1);
		TestTrue("The cancellation closes the stream", Responses.Num() == 1 && Responses[0].IsValid() && Responses[0]->StreamingBodyComplete.IsValid() && Responses[0]->StreamingBodyComplete->Load());
		TestTrue("Cancellation removes active routing", Session->RequestState.ActiveRequests.IsEmpty());
		TestTrue("Work that never started has no pending completion reservation", Session->RequestState.CancelledRequestsPendingCompletion.IsEmpty());
	});


	for (const EProtocolVersion Version : {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25})
	{
		It(FString::Printf(TEXT("sorts the tool response snapshot before pagination for version %d"), static_cast<int32>(Version)), [this, Version]()
		{
			IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
			TArray<TSharedRef<FMockModelContextProtocolTool>> AddedTools;
			const int32 SavedPageSize = PaginationPageSize;
			ON_SCOPE_EXIT { PaginationPageSize = SavedPageSize; for (const TSharedRef<FMockModelContextProtocolTool>& Tool : AddedTools) { Module.RemoveTool(Tool); } };
			for (const FString Name : {TEXT("zz_sort_b"), TEXT("zz_sort_a"), TEXT("ZZ_sort_d"), TEXT("ZZ_sort_c")})
			{
				const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
				Tool->Name = Name;
				if (!TestTrue("The distinct tool name is registered", Module.AddTool(Tool))) { return; }
				AddedTools.Add(Tool);
			}
			const TArray<TSharedRef<IModelContextProtocolTool>> RegisteredTools = Module.GetTools();
			TArray<FString> ExpectedNames;
			for (const TSharedRef<IModelContextProtocolTool>& Tool : RegisteredTools) { ExpectedNames.Add(Tool->GetName()); }
			ExpectedNames.Sort([](const FString& Left, const FString& Right) { return Left.Compare(Right, ESearchCase::CaseSensitive) < 0; });
			FModelContextProtocolServer Server;
			const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("catalog-order"), Version);
			for (const int32 PageSize : {0, 2})
			{
				PaginationPageSize = PageSize;
				TArray<FString> ActualNames;
				FString Cursor;
				for (int32 Page = 0; Page <= ExpectedNames.Num(); ++Page)
				{
					const FString Params = Cursor.IsEmpty() ? TEXT("{}") : FString::Printf(TEXT("{\"cursor\":\"%s\"}"), *Cursor);
					FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\",\"params\":%s}"), *Params));
					Request.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID});
					const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
					if (!Response.IsValid()) { return; }
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					if (!Envelope.IsValid()) { return; }
					const TSharedPtr<FJsonObject>* Result = nullptr;
					if (!TestTrue("The catalog request succeeds", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
					const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
					if (!TestTrue("The result contains a tool array", (*Result)->TryGetArrayField(TEXT("tools"), Tools))) { return; }
					if (PageSize > 0) { TestTrue("The page respects the configured size", Tools->Num() <= PageSize); }
					for (const TSharedPtr<FJsonValue>& Tool : *Tools) { ActualNames.Add(Tool->AsObject()->GetStringField(TEXT("name"))); }
					if (!(*Result)->TryGetStringField(TEXT("nextCursor"), Cursor)) { break; }
				}
				if (TestEqual("Pagination returns every registered tool once", ActualNames.Num(), ExpectedNames.Num()))
				{
					for (int32 Index = 0; Index < ExpectedNames.Num(); ++Index)
					{
						TestTrue(FString::Printf(TEXT("Tool %d uses exact-name order with page size %d"), Index, PageSize), ActualNames[Index].Equals(ExpectedNames[Index], ESearchCase::CaseSensitive));
					}
				}
				TestTrue("Response ordering leaves registry storage unchanged", Module.GetTools() == RegisteredTools);
			}
		});
	}


	for (const FString Trigger : {TEXT("Stop"), TEXT("Start"), TEXT("disconnect sweep")})
	{
		It(FString::Printf(TEXT("Sessionless: survives server destruction during %s cancellation"), *Trigger), [this, Trigger]()
		{
			int32 Writes = 0;
			int32 Cancellations = 0;
			const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
			Tool->Name = TEXT("sessionless_destroy");
			Tool->bDeferCompletion = true;
			IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
			Module.AddTool(Tool);
			ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
			TUniquePtr<FModelContextProtocolServer> Server = MakeUnique<FModelContextProtocolServer>();
			ON_SCOPE_EXIT { Tool->CancelFunction = nullptr; Tool->CompleteAllDeferred(); };
			AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, -1);
			const uint32 ListenerPort = StartOnAvailablePort(*Server, TEXT("/mcp-sessionless-test"));
			if (!TestNotEqual("The isolated listener starts", ListenerPort, uint32(0))) { return; }
			TSharedPtr<FHttpConnectionLiveness> Liveness = MakeShared<FHttpConnectionLiveness>();
			FHttpServerRequest Request;
			Request.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(Liveness);
			for (int32 Index = 0; Index < 2; ++Index)
			{
				FServerAccessor::RunToolCall(*Server, nullptr, MakeShared<FJsonValueNumber>(1), Tool->Name, Request, nullptr, [&Writes](TUniquePtr<FHttpServerResponse>&&) { ++Writes; });
			}
			if (!TestEqual("Both invocations start", Tool->DeferredCompletions.Num(), 2)) { return; }
			Tool->CancelFunction = [this, &Server, &Cancellations, &Trigger](const FModelContextProtocolToolRequestId&)
			{
				if (++Cancellations == 1)
				{
					if (Trigger != TEXT("disconnect sweep")) { TestFalse("Stop removes routes before destruction", Server->IsRunning()); }
					Server.Reset();
				}
			};
			if (Trigger == TEXT("Stop"))
			{
				Server->Stop();
			}
			else if (Trigger == TEXT("Start"))
			{
				AddExpectedError(TEXT("MCP server retains routes"), EAutomationExpectedErrorFlags::Contains, 1);
				Server->Start(ListenerPort, TEXT("/mcp-sessionless-test"));
			}
			else
			{
				Liveness.Reset();
				FServerAccessor::Tick(*Server, 0.016f);
			}
			TestFalse("Cancellation destroys the server", Server.IsValid());
			TestEqual("Both invocations receive one cancellation", Cancellations, 2);
			TestEqual("Both responses close once", Writes, 2);
			Tool->CompleteAllDeferred();
			TestEqual("Late results cannot write through the destroyed server", Writes, 2);
		});
	}

	It("does not execute a tool after the opening response destroys the server", [this]()
	{
		TArray<TUniquePtr<FHttpServerResponse>> Responses;
		const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
		Tool->Name = TEXT("opening_destroy");
		Tool->bDeferCompletion = true;
		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		Module.AddTool(Tool);
		ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
		TUniquePtr<FModelContextProtocolServer> Server = MakeUnique<FModelContextProtocolServer>();
		ON_SCOPE_EXIT { Tool->CompleteAllDeferred(); };
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(*Server, TEXT("opening-destroy-session"));
		const FHttpResultCallback OnComplete = [&Server, &Responses](TUniquePtr<FHttpServerResponse>&& Response)
		{
			Responses.Add(MoveTemp(Response));
			if (Responses.Num() == 1) { Server.Reset(); }
		};
		FServerAccessor::RunToolCall(*Server, Session, MakeShared<FJsonValueNumber>(1), Tool->Name, FHttpServerRequest(), nullptr, OnComplete, true);
		TestFalse("The opening response destroys the server", Server.IsValid());
		TestFalse("Destroyed routing cannot start tool execution", Tool->bRunAsyncCalled);
		TestTrue("No invocation starts in the background", Tool->DeferredCompletions.IsEmpty());
		TestEqual("Only the opening write occurs", Responses.Num(), 1);
		TestTrue("Teardown closes the stream", Responses.Num() == 1 && Responses[0].IsValid() && Responses[0]->StreamingBodyComplete.IsValid() && Responses[0]->StreamingBodyComplete->Load());
		TestTrue("Destruction removes active routing", Session->RequestState.ActiveRequests.IsEmpty());
	});


	Describe("UnfinishedInvocations", [this]()
	{
		for (const bool bSessionless : {false, true})
		{
			for (const bool bCompleteOnCancel : {false, true})
			{
				It(FString::Printf(TEXT("keeps %s accounting across servers and restart with %s cancellation"), bSessionless ? TEXT("sessionless") : TEXT("session"), bCompleteOnCancel ? TEXT("synchronous") : TEXT("deferred")), [this, bSessionless, bCompleteOnCancel]()
				{
					const int32 InitialCount = FServerAccessor::GetUnfinishedToolInvocationCount();
					int32 Writes = 0;
					const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
					Tool->Name = TEXT("unfinished_invocations");
					Tool->bDeferCompletion = true;
					Tool->bCompleteOnCancel = bCompleteOnCancel;
					IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
					Module.AddTool(Tool);
					ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
					FModelContextProtocolServer FirstServer;
					FModelContextProtocolServer SecondServer;
					ON_SCOPE_EXIT { Tool->CompleteAllDeferred(); };
					AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, -1);
					const uint32 FirstListenerPort = StartOnAvailablePort(FirstServer, TEXT("/mcp-accounting-test"));
					if (!TestNotEqual("The first isolated listener starts", FirstListenerPort, uint32(0))) { return; }
					const uint32 SecondListenerPort = StartOnAvailablePort(SecondServer, TEXT("/mcp-accounting-test"), 1);
					if (!TestNotEqual("The second isolated listener starts", SecondListenerPort, uint32(0))) { return; }
					const TSharedPtr<FModelContextProtocolSession> FirstSession = bSessionless ? TSharedPtr<FModelContextProtocolSession>() : FServerAccessor::AddInitializedSession(FirstServer, TEXT("first-accounting-session"));
					const TSharedPtr<FModelContextProtocolSession> SecondSession = bSessionless ? TSharedPtr<FModelContextProtocolSession>() : FServerAccessor::AddInitializedSession(SecondServer, TEXT("second-accounting-session"));
					TSharedPtr<FHttpConnectionLiveness> Liveness = MakeShared<FHttpConnectionLiveness>();
					FHttpServerRequest Request;
					Request.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(Liveness);
					const FHttpResultCallback OnComplete = [&Writes](TUniquePtr<FHttpServerResponse>&&) { ++Writes; };
					FServerAccessor::RunToolCall(FirstServer, FirstSession, MakeShared<FJsonValueNumber>(1), Tool->Name, Request, nullptr, OnComplete);
					FServerAccessor::RunToolCall(FirstServer, FirstSession, MakeShared<FJsonValueNumber>(2), Tool->Name, FHttpServerRequest(), nullptr, OnComplete);
					FServerAccessor::RunToolCall(SecondServer, SecondSession, MakeShared<FJsonValueNumber>(1), Tool->Name, FHttpServerRequest(), nullptr, OnComplete);
					if (!TestEqual("All three invocations start", Tool->DeferredCompletions.Num(), 3)) { return; }
					TestEqual("Accounting includes both servers", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount + 3);
					Liveness.Reset();
					FServerAccessor::Tick(FirstServer, 0.016f);
					TestEqual("Disconnect closes only its response", Writes, 1);
					TestEqual("Disconnect releases capacity only on completion", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount + (bCompleteOnCancel ? 2 : 3));
					FirstServer.Stop();
					SecondServer.Stop();
					TestEqual("Stop closes every old response", Writes, 3);
					const int32 DrainingCount = bCompleteOnCancel ? 0 : 3;
					TestEqual("Stopped servers retain unfinished accounting", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount + DrainingCount);
					FirstServer.Start(FirstListenerPort, TEXT("/mcp-accounting-test"));
					if (!TestTrue("The replacement listener starts", FirstServer.IsRunning())) { return; }
					const TSharedPtr<FModelContextProtocolSession> ReplacementSession = bSessionless ? TSharedPtr<FModelContextProtocolSession>() : FServerAccessor::AddInitializedSession(FirstServer, TEXT("replacement-accounting-session"));
					FServerAccessor::RunToolCall(FirstServer, ReplacementSession, MakeShared<FJsonValueNumber>(1), Tool->Name, FHttpServerRequest(), nullptr, OnComplete);
					TestEqual("Restart preserves the old unfinished count", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount + DrainingCount + 1);
					for (int32 Index = 0; Index < 3; ++Index) { Tool->CompleteDeferredByOrder(Index); }
					TestEqual("Old completions leave only the replacement charged", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount + 1);
					TestEqual("Old completions cannot write again", Writes, 3);
					Tool->CompleteDeferredByOrder(3);
					TestEqual("The replacement completes once", Writes, 4);
					TestEqual("All completed ownership is released", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount);
				});
			}

			for (const bool bDestroyServer : {false, true})
			{
				It(FString::Printf(TEXT("releases %s worker ownership on the game thread after %s"), bSessionless ? TEXT("sessionless") : TEXT("session"), bDestroyServer ? TEXT("server destruction") : TEXT("disconnect")), [this, bSessionless, bDestroyServer]()
				{
					const int32 InitialCount = FServerAccessor::GetUnfinishedToolInvocationCount();
					int32 Writes = 0;
					const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
					Tool->Name = TEXT("unfinished_worker");
					Tool->bDeferCompletion = true;
					IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
					Module.AddTool(Tool);
					ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
					TUniquePtr<FModelContextProtocolServer> Server = MakeUnique<FModelContextProtocolServer>();
					ON_SCOPE_EXIT { Tool->CompleteAllDeferred(); FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread); };
					const TSharedPtr<FModelContextProtocolSession> Session = bSessionless ? TSharedPtr<FModelContextProtocolSession>() : FServerAccessor::AddInitializedSession(*Server, TEXT("worker-accounting-session"));
					TSharedPtr<FHttpConnectionLiveness> Liveness = MakeShared<FHttpConnectionLiveness>();
					FHttpServerRequest Request;
					Request.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(Liveness);
					const FHttpResultCallback OnComplete = [&Writes](TUniquePtr<FHttpServerResponse>&&) { ++Writes; };
					FServerAccessor::RunToolCall(*Server, Session, MakeShared<FJsonValueNumber>(1), Tool->Name, Request, nullptr, OnComplete);
					FServerAccessor::RunToolCall(*Server, Session, MakeShared<FJsonValueNumber>(2), Tool->Name, FHttpServerRequest(), nullptr, OnComplete);
					if (!TestEqual("Both invocations start", Tool->DeferredCompletions.Num(), 2)) { return; }
					IModelContextProtocolTool::FResultCallback RetainedCompletion = Tool->DeferredCompletions[0].Completion;
					Async(EAsyncExecution::ThreadPool, [&Tool]() { Tool->CompleteDeferredByOrder(0); }).Wait();
					TestEqual("Worker completion does not release ownership before the game thread", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount + 2);
					TestEqual("Worker completion does not deliver a response", Writes, 0);
					Module.RemoveTool(Tool);
					Liveness.Reset();
					if (bDestroyServer) { Server.Reset(); } else { FServerAccessor::Tick(*Server, 0.016f); }
					const int32 CancellationWrites = bDestroyServer ? 2 : 1;
					TestEqual("Cancellation closes the selected responses", Writes, CancellationWrites);
					TestEqual("Cancellation does not release unfinished ownership", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount + 2);
					FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
					TestEqual("The game thread releases the completed invocation", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount + 1);
					TestEqual("The late result cannot write", Writes, CancellationWrites);
					Tool->CompleteDeferredByOrder(1);
					TestEqual("The last completion releases its ownership", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount);
					TestEqual("Only the connected survivor can write", Writes, 2);
					TestTrue("Retained callback copies do not retain the completed tool", Tool.IsUnique());
					Async(EAsyncExecution::ThreadPool, [&RetainedCompletion]() { RetainedCompletion(UE::ModelContextProtocol::MakeTextResult(TEXT("duplicate result"))); }).Wait();
					FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
					TestEqual("A duplicate completion cannot release capacity twice", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount);
					TestEqual("A duplicate completion cannot write", Writes, 2);
					Async(EAsyncExecution::ThreadPool, [RetainedCompletion = MoveTemp(RetainedCompletion)]() mutable { RetainedCompletion = nullptr; }).Wait();
					TestEqual("Worker callback destruction leaves accounting unchanged", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount);
				});
			}
		}

		It("charges synchronous execution and response delivery until ownership is released", [this]()
		{
			const int32 InitialCount = FServerAccessor::GetUnfinishedToolInvocationCount();
			const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
			Tool->Name = TEXT("unfinished_synchronous");
			Tool->RunFunction = [this, InitialCount](const TSharedPtr<FJsonObject>&)
			{
				TestEqual("Synchronous tool execution owns one invocation", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount + 1);
				return UE::ModelContextProtocol::MakeTextResult(TEXT("synchronous result"));
			};
			IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
			Module.AddTool(Tool);
			ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
			FModelContextProtocolServer Server;
			const FHttpResultCallback OnComplete = [this, InitialCount](TUniquePtr<FHttpServerResponse>&&)
			{
				TestEqual("Response delivery still owns its invocation", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount + 1);
			};
			FServerAccessor::RunToolCall(Server, nullptr, MakeShared<FJsonValueNumber>(1), Tool->Name, FHttpServerRequest(), nullptr, OnComplete);
			TestEqual("Synchronous completion releases ownership before returning", FServerAccessor::GetUnfinishedToolInvocationCount(), InitialCount);
		});
	});

	It("UnknownErrorRequestId", [this]()
	{
		Tests::RunTestCase(*this, "keeps JSON-RPC null for an unselected malformed request", [this]()
		{
			FModelContextProtocolServer Server;
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":null,\"method\":\"ping\"}")));
			if (!Response.IsValid()) { return; }
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			const TSharedPtr<FJsonValue> RequestId = Envelope->TryGetField(TEXT("id"));
			TestTrue("The unknown request ID is JSON null", RequestId.IsValid() && RequestId->IsNull());
		});

		Tests::RunTestCase(*this, "omits an invalid request ID for a request-metadata revision", [this]()
		{
			FModelContextProtocolServer Server;
			FHttpServerRequest Request = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":null,\"method\":\"server/discover\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}}}}"));
			Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2026-07-28")});
			Request.Headers.Add(TEXT("Mcp-Method"), {TEXT("server/discover")});
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
			if (!Response.IsValid()) { return; }
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			TestFalse("The modern error omits the unknown request ID", Envelope->HasField(TEXT("id")));
		});

		struct FSessionlessNotificationCase
		{
			const TCHAR* Name;
			const TCHAR* Method;
			const TCHAR* Body;
			const TCHAR* ProtocolVersion;
			EProtocolVersion MaximumProtocolVersion;
			/** The JSON-RPC error code of the existing rejection, or 0 when the notification is accepted. */
			int32 ExpectedErrorCode;
		};
		const FSessionlessNotificationCase SessionlessNotificationCases[] =
		{
			{TEXT("a request-metadata notification with empty params"), TEXT("notifications/roots/list_changed"), TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/roots/list_changed\",\"params\":{}}"), TEXT("2026-07-28"), DefaultMaximumProtocolVersion, 0},
			{TEXT("a request-metadata notification without params"), TEXT("notifications/roots/list_changed"), TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/roots/list_changed\"}"), TEXT("2026-07-28"), DefaultMaximumProtocolVersion, 0},
			{TEXT("a request-metadata notification with request metadata"), TEXT("notifications/roots/list_changed"), TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/roots/list_changed\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}}}}"), TEXT("2026-07-28"), DefaultMaximumProtocolVersion, 0},
			{TEXT("a request-metadata request with an id and a notification method"), TEXT("notifications/roots/list_changed"), TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"notifications/roots/list_changed\",\"params\":{}}"), TEXT("2026-07-28"), DefaultMaximumProtocolVersion, -32602},
			{TEXT("a request-metadata message without an id and with a request method"), TEXT("tools/list"), TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"tools/list\",\"params\":{}}"), TEXT("2026-07-28"), DefaultMaximumProtocolVersion, -32602},
			{TEXT("a request-metadata notification when that revision is disabled"), TEXT("notifications/roots/list_changed"), TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/roots/list_changed\",\"params\":{}}"), TEXT("2026-07-28"), EProtocolVersion::Version2025_11_25, -32602},
			{TEXT("a notification for an unsupported revision"), TEXT("notifications/roots/list_changed"), TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/roots/list_changed\",\"params\":{}}"), TEXT("2099-01-01"), DefaultMaximumProtocolVersion, -32602},
			{TEXT("an initialization-revision notification without a session"), TEXT("notifications/roots/list_changed"), TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/roots/list_changed\",\"params\":{}}"), TEXT("2025-11-25"), DefaultMaximumProtocolVersion, -32602}
		};
		for (const FSessionlessNotificationCase& Case : SessionlessNotificationCases)
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("%s %s"), Case.ExpectedErrorCode == 0 ? TEXT("accepts") : TEXT("rejects"), Case.Name), [this, Case]()
			{
				TGuardValue<EProtocolVersion> MaximumProtocolVersion(GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion, Case.MaximumProtocolVersion);
				FModelContextProtocolServer Server;
				FHttpServerRequest Request = MakeRequest(Case.Body);
				Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {Case.ProtocolVersion});
				Request.Headers.Add(TEXT("Mcp-Method"), {Case.Method});
				Request.Headers.Add(TEXT("Origin"), {TEXT("http://localhost:3000")});
				const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
				if (!TestTrue("The notification receives a response", Response.IsValid()))
				{
					return;
				}
				if (Case.ExpectedErrorCode == 0)
				{
					TestEqual("The notification is accepted", Response->Code, EHttpServerResponseCodes::Accepted);
					TestTrue("The accepted notification has no body", Response->Body.IsEmpty());
					TestTrue("The accepted notification keeps CORS headers", Response->Headers.Contains(TEXT("Access-Control-Allow-Origin")));
				}
				else
				{
					TestEqual("The message keeps its existing status", Response->Code, EHttpServerResponseCodes::BadRequest);
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					if (TestTrue("The rejection has a JSON body", Envelope.IsValid()))
					{
						const TSharedPtr<FJsonObject>* Error = nullptr;
						if (TestTrue("The message keeps its existing JSON-RPC error", Envelope->TryGetObjectField(TEXT("error"), Error)))
						{
							TestEqual("The message keeps its existing error code", (*Error)->GetNumberField(TEXT("code")), static_cast<double>(Case.ExpectedErrorCode));
						}
					}
				}
				TestEqual("The notification creates no session", FServerAccessor::GetSessionCount(Server), 0);
			});
		}

		Tests::RunTestCase(*this, "omits an unreadable request ID for malformed request-metadata JSON", [this]()
		{
			FModelContextProtocolServer Server;
			FHttpServerRequest Request = MakeRequest(TEXT("{"));
			Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2026-07-28")});
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
			if (!Response.IsValid()) { return; }
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			TestFalse("The modern parse error omits the unknown request ID", Envelope->HasField(TEXT("id")));
		});
	});

	It("InitializationSelection", [this]()
	{
		for (const FString HeaderVersion : {TEXT("2024-11-05"), TEXT("2025-06-18"), TEXT("2025-11-25"), TEXT("2026-07-28")})
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("negotiates from the body when the header version is '%s'"), *HeaderVersion), [this, HeaderVersion]()
			{
				FModelContextProtocolServer Server;
				FHttpServerRequest Request = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"initialize-selection\",\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":\"request-test\",\"version\":\"1\"}}}"));
				Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {HeaderVersion});
				const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
				if (!Response.IsValid()) { return; }
				TestEqual("Initialization succeeds", Response->Code, EHttpServerResponseCodes::Ok);
				const TArray<FString>* SessionHeaders = Response->Headers.Find(TEXT("Mcp-Session-Id"));
				TestTrue("Initialization issues a session", SessionHeaders && SessionHeaders->Num() == 1);
				const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
				if (!Envelope.IsValid()) { return; }
				const TSharedPtr<FJsonObject>* Result = nullptr;
				if (!TestTrue("Initialization returns a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
				TestEqual("Initialization negotiates the body version", (*Result)->GetStringField(TEXT("protocolVersion")), FString(TEXT("2025-11-25")));
			});
		}

		for (const FString HeaderVersion : {TEXT(""), TEXT("2099-01-01"), TEXT("2025-11-25 "), TEXT("2026-07-28")})
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("rejects invalid initialization header '%s'"), *HeaderVersion), [this, HeaderVersion]()
			{
				GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion = EProtocolVersion::Version2025_11_25;
				FModelContextProtocolServer Server;
				FHttpServerRequest Request = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":\"client\",\"version\":\"1\"}}}"));
				Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {HeaderVersion});
				const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
				if (!Response.IsValid()) { return; }
				TestEqual("Invalid protocol headers return 400", Response->Code, EHttpServerResponseCodes::BadRequest);
				TestEqual("Rejected initialization creates no session", FServerAccessor::GetSessionCount(Server), 0);
			});
		}

		Tests::RunTestCase(*this, "rejects invalid metadata keys during initialization", [this]()
		{
			FModelContextProtocolServer Server;
			FHttpServerRequest Request = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"metadata-test\",\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":\"client\",\"version\":\"1\"},\"_meta\":{\"io.example/bad/identifier\":false}}}"));
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
			if (!Response.IsValid()) { return; }
			TestEqual("Invalid initialization metadata returns 400", Response->Code, EHttpServerResponseCodes::BadRequest);
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			const TSharedPtr<FJsonObject>* Error = nullptr;
			if (!TestTrue("Invalid initialization metadata produces an error", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
			TestEqual("Invalid initialization metadata uses InvalidParams", (*Error)->GetNumberField(TEXT("code")), -32602.0);
			TestEqual("Invalid initialization metadata creates no session", FServerAccessor::GetSessionCount(Server), 0);
		});

		Tests::RunTestCase(*this, "rejects invalid metadata keys after session selection", [this]()
		{
			FModelContextProtocolServer Server;
			const FString SessionId = Initialize(Server, TEXT("2025-11-25"));
			if (SessionId.IsEmpty()) { return; }
			FHttpServerRequest Request = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"metadata-test\",\"method\":\"tools/list\",\"params\":{\"_meta\":{\"io.example/bad/identifier\":false}}}"));
			Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
			Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2025-11-25")});
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
			if (!Response.IsValid()) { return; }
			TestEqual("Invalid request metadata returns 400", Response->Code, EHttpServerResponseCodes::BadRequest);
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			const TSharedPtr<FJsonObject>* Error = nullptr;
			if (!TestTrue("Invalid request metadata produces an error", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
			TestEqual("Invalid request metadata uses InvalidParams", (*Error)->GetNumberField(TEXT("code")), -32602.0);
		});
	});

	It("MetadataSelection", [this]()
	{
		GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion = EProtocolVersion::Version2025_11_25;
		for (const FString Version : {TEXT("2024-11-05"), TEXT("2025-06-18"), TEXT("2025-11-25")})
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("rejects initialization revision '%s' in request metadata as invalid params"), *Version), [this, Version]()
			{
				FModelContextProtocolServer Server;
				CheckSelectionError(Server, MakeMetadataRequest(Version), -32602);
			});
		}

		for (const FString Version : {TEXT("2099-01-01"), TEXT("not-a-version"), TEXT(""), TEXT("2026-07-28")})
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("rejects unsupported version '%s' without session lookup"), *Version), [this, Version]()
			{
				FModelContextProtocolServer Server;
				const FString SessionId = Initialize(Server, TEXT("2025-11-25"));
				if (SessionId.IsEmpty()) { return; }
				FHttpServerRequest Request = MakeMetadataRequest(Version);
				CheckSelectionError(Server, Request, -32022);
				for (const FString& Header : {FString(), FString(TEXT("stale-session")), SessionId})
				{
					Request.Headers.Add(TEXT("Mcp-Session-Id"), {Header});
					CheckSelectionError(Server, Request, -32022);
					TestTrue("Selection leaves the existing session intact", FServerAccessor::HasSession(Server, SessionId));
				}
			});
		}

		for (const FString Metadata : {TEXT("null"), TEXT("false"), TEXT("[]"), TEXT("\"invalid\""), TEXT("{}"), TEXT("{\"io.modelcontextprotocol/clientCapabilities\":{}}"), TEXT("{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\"}"), TEXT("{\"io.modelcontextprotocol/protocolVersion\":42,\"io.modelcontextprotocol/clientCapabilities\":{}}"), TEXT("{\"io.modelcontextprotocol/protocolVersion\":null,\"io.modelcontextprotocol/clientCapabilities\":{}}"), TEXT("{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":[]}"), TEXT("{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":null}")})
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("rejects malformed metadata %s before session lookup"), *Metadata), [this, Metadata]()
			{
				FModelContextProtocolServer Server;
				FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"server/discover\",\"params\":{\"_meta\":%s}}"), *Metadata));
				Request.Headers.Add(TEXT("Mcp-Session-Id"), {TEXT("stale-session")});
				CheckSelectionError(Server, Request, -32602);
				Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2026-07-28")});
				Request.Headers.Add(TEXT("Mcp-Method"), {TEXT("server/discover")});
				CheckSelectionError(Server, Request, -32602);
			});
		}

		struct FModernMetadataCase
		{
			const TCHAR* Name;
			const TCHAR* Field;
			int32 ErrorCode;
		};
		const FModernMetadataCase ModernMetadataCases[] =
		{
			{TEXT("valid prefixed key"), TEXT("\"com.example/custom\":false"), -32022},
			{TEXT("invalid prefixed key"), TEXT("\"io.example/bad/identifier\":false"), -32602},
			{TEXT("valid traceparent"), TEXT("\"traceparent\":\"00-0af7651916cd43dd8448eb211c80319c-00f067aa0ba902b7-01\""), -32022},
			{TEXT("invalid traceparent"), TEXT("\"traceparent\":\"invalid\""), -32602}
		};
		for (const FModernMetadataCase& Case : ModernMetadataCases)
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("validates %s before version support"), Case.Name), [this, Case]()
			{
				FModelContextProtocolServer Server;
				FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"server/discover\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{},%s}}}"), Case.Field));
				Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2026-07-28")});
				Request.Headers.Add(TEXT("Mcp-Method"), {TEXT("server/discover")});
				CheckSelectionError(Server, Request, Case.ErrorCode);
			});
		}

		for (const FString Key : {TEXT("io.modelcontextprotocol/protocolVersion"), TEXT("io.modelcontextprotocol/clientCapabilities")})
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("does not fall back from malformed reserved field %s"), *Key), [this, Key]()
			{
				FModelContextProtocolServer Server;
				FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"tools/list\",\"params\":{\"_meta\":{\"%s\":false}}}"), *Key));
				Request.Headers.Add(TEXT("Mcp-Session-Id"), {TEXT("stale-session")});
				CheckSelectionError(Server, Request, -32602);
			});
		}

		for (const FString Field : {TEXT("\"io.modelcontextprotocol/clientInfo\":{\"name\":\"test\",\"version\":\"1\"}"), TEXT("\"io.modelcontextprotocol/logLevel\":\"info\"")})
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("does not fall back from incomplete modern metadata %s"), *Field), [this, Field]()
			{
				FModelContextProtocolServer Server;
				FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"tools/list\",\"params\":{\"_meta\":{%s}}}"), *Field));
				Request.Headers.Add(TEXT("Mcp-Session-Id"), {TEXT("stale-session")});
				CheckSelectionError(Server, Request, -32602);
			});
		}

		for (const FString Header : {TEXT("Mcp-Method"), TEXT("Mcp-Name")})
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("does not fall back from modern header %s"), *Header), [this, Header]()
			{
				FModelContextProtocolServer Server;
				FHttpServerRequest Request = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"tools/list\"}"));
				Request.Headers.Add(TEXT("Mcp-Session-Id"), {TEXT("stale-session")});
				Request.Headers.Add(Header, {TEXT("tools/list")});
				CheckSelectionError(Server, Request, -32602);
			});
		}

		Tests::RunTestCase(*this, "does not fall back from an unknown protocol version header", [this]()
		{
			FModelContextProtocolServer Server;
			FHttpServerRequest Request = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"tools/list\"}"));
			Request.Headers.Add(TEXT("Mcp-Session-Id"), {TEXT("stale-session")});
			Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2099-01-01")});
			CheckSelectionError(Server, Request, -32602);
		});

		for (const FString Header : {TEXT("Mcp-Protocol-Version"), TEXT("Mcp-Method")})
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("validates scalar %s before version support"), *Header), [this, Header]()
			{
				FModelContextProtocolServer Server;
				FHttpServerRequest Request = MakeMetadataRequest(TEXT("2026-07-28"));
				const FString Expected = Request.Headers[Header][0];
				Request.Headers.Remove(Header);
				CheckSelectionError(Server, Request, -32020);
				for (const TArray<FString>& Values : TArray<TArray<FString>>{{}, {TEXT("")}, {TEXT("wrong")}, {Expected, Expected}, {TEXT(""), Expected}, {Expected, TEXT("")}})
				{
					Request.Headers.Add(Header, Values);
					CheckSelectionError(Server, Request, -32020);
				}
			});
		}

		Tests::RunTestCase(*this, "uses case-sensitive method values and case-insensitive header names", [this]()
		{
			FModelContextProtocolServer Server;
			FHttpServerRequest Request = MakeMetadataRequest(TEXT("2026-07-28"));
			Request.Headers.Remove(TEXT("Mcp-Protocol-Version"));
			Request.Headers.Remove(TEXT("Mcp-Method"));
			Request.Headers.Add(TEXT("mCP-pROTOCOL-vERSION"), {TEXT("2026-07-28")});
			Request.Headers.Add(TEXT("mCP-mETHOD"), {TEXT("server/discover")});
			CheckSelectionError(Server, Request, -32022);
			Request.Headers[TEXT("mCP-mETHOD")] = {TEXT("SERVER/DISCOVER")};
			CheckSelectionError(Server, Request, -32020);
		});

		Tests::RunTestCase(*this, "validates encoded names before version support", [this]()
		{
			FModelContextProtocolServer Server;
			for (const FString Name : {TEXT(""), TEXT("tool"), TEXT(" padded "), TEXT("=?base64?literal?="), TEXT("mcp://resource/a,b"), TEXT("mcp://resource/\u00e9")})
			{
				FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"tools/call\",\"params\":{\"name\":\"%s\",\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}}}}"), *Name));
				Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2026-07-28")});
				Request.Headers.Add(TEXT("Mcp-Method"), {TEXT("tools/call")});
				CheckSelectionError(Server, Request, -32020);
				for (const FString Value : {TEXT("wrong"), TEXT("=?base64?="), TEXT("=?base64?!!!!?="), TEXT("=?base64?/w==?="), TEXT("=?base64?dG9vbA?="), TEXT("=?base64?dG9vbB==?=")})
				{
					Request.Headers.Add(TEXT("Mcp-Name"), {Value});
					CheckSelectionError(Server, Request, -32020);
				}
				Request.Headers.Add(TEXT("Mcp-Name"), {FString::Printf(TEXT("=?base64?%s?="), *FBase64::Encode(Name))});
				CheckSelectionError(Server, Request, -32022);
			}
		});

		for (const FString Field : {TEXT("\"io.modelcontextprotocol/clientInfo\":null"), TEXT("\"io.modelcontextprotocol/clientInfo\":{}"), TEXT("\"io.modelcontextprotocol/clientInfo\":{\"name\":42,\"version\":\"1\"}"), TEXT("\"io.modelcontextprotocol/clientInfo\":{\"name\":\"test\",\"version\":1}"), TEXT("\"io.modelcontextprotocol/logLevel\":null"), TEXT("\"io.modelcontextprotocol/logLevel\":42"), TEXT("\"io.modelcontextprotocol/logLevel\":\"DEBUG\""), TEXT("\"io.modelcontextprotocol/logLevel\":\"unknown\"")})
		{
			Tests::RunTestCase(*this, FString::Printf(TEXT("validates optional metadata %s"), *Field), [this, Field]()
			{
				FModelContextProtocolServer Server;
				FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"server/discover\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{},%s}}}"), *Field));
				Request.Headers.Add(TEXT("Mcp-Session-Id"), {TEXT("stale-session")});
				CheckSelectionError(Server, Request, -32602);
			});
		}

		Tests::RunTestCase(*this, "uses the catalogue header to detect missing metadata on a shared method", [this]()
		{
			FModelContextProtocolServer Server;
			FHttpServerRequest Request = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"tools/list\"}"));
			Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2026-07-28")});
			Request.Headers.Add(TEXT("Mcp-Session-Id"), {TEXT("stale-session")});
			CheckSelectionError(Server, Request, -32602);
		});

		Tests::RunTestCase(*this, "validates syntax and envelope before selection or session lookup", [this]()
		{
			FModelContextProtocolServer Server;
			for (const FString Body : {TEXT("{"), TEXT("{}"), TEXT("{\"jsonrpc\":2.0,\"id\":1,\"method\":\"ping\"}"), TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":42}")})
			{
				FHttpServerRequest Request = MakeRequest(Body);
				Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {TEXT("2026-07-28")});
				Request.Headers.Add(TEXT("Mcp-Session-Id"), {TEXT("stale-session")});
				const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
				if (!Response.IsValid()) { return; }
				TestEqual("Invalid syntax or envelopes return 400", Response->Code, EHttpServerResponseCodes::BadRequest);
				const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
				if (!Envelope.IsValid()) { return; }
				const TSharedPtr<FJsonObject>* Error = nullptr;
				if (!TestTrue("The response carries a JSON-RPC error", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
				TestEqual("Validation precedes request selection", (*Error)->GetNumberField(TEXT("code")), Body == TEXT("{") ? -32700.0 : -32600.0);
			}
		});

		Tests::RunTestCase(*this, "retains initialization selection for an ordinary progress token", [this]()
		{
			FModelContextProtocolServer Server;
			const FString SessionId = Initialize(Server, TEXT("2025-11-25"));
			if (SessionId.IsEmpty()) { return; }
			FHttpServerRequest Request = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"tools/list\",\"params\":{\"_meta\":{\"progressToken\":\"progress\"}}}"));
			Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
			if (!Response.IsValid()) { return; }
			TestEqual("The legacy request still succeeds", Response->Code, EHttpServerResponseCodes::Ok);
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			const TSharedPtr<FJsonObject>* Result = nullptr;
			if (!TestTrue("The legacy request has a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
			TestFalse("Legacy results have no resultType", (*Result)->HasField(TEXT("resultType")));
		});

		Tests::RunTestCase(*this, "keeps method names case-sensitive for initialization requests", [this]()
		{
			FModelContextProtocolServer Server;
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"selection\",\"method\":\"PING\"}")));
			if (!Response.IsValid()) { return; }
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			TestFalse("An uppercase method cannot call ping", Envelope->HasField(TEXT("result")));
			const TSharedPtr<FJsonObject>* Error = nullptr;
			if (!TestTrue("Unknown methods return an error", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
			TestEqual("Method names use exact comparison", (*Error)->GetNumberField(TEXT("code")), -32601.0);
		});
	});

	for (const EHttpServerRequestVerbs Verb : {EHttpServerRequestVerbs::VERB_POST, EHttpServerRequestVerbs::VERB_GET, EHttpServerRequestVerbs::VERB_DELETE, EHttpServerRequestVerbs::VERB_OPTIONS})
	{
		It(FString::Printf(TEXT("rejects ambiguous Origin headers on verb %u"), static_cast<uint32>(Verb)), [this, Verb]()
		{
			FModelContextProtocolServer Server;
			const FString SessionId = Initialize(Server, TEXT("2025-11-25"));
			if (SessionId.IsEmpty()) { return; }
			const TArray<TArray<FString>> InvalidOrigins = {{}, {TEXT("")}, {TEXT("http://localhost:3000"), TEXT("https://invalid.example")}, {TEXT("https://invalid.example"), TEXT("http://localhost:3000")}, {TEXT("http://localhost:3000"), TEXT("http://localhost:3000")}};
			AddExpectedError(TEXT("Rejected request with disallowed Origin"), EAutomationExpectedErrorFlags::Contains, 1);
			for (const TArray<FString>& Origins : InvalidOrigins)
			{
				FHttpServerRequest Request = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}"));
				Request.Verb = Verb;
				Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
				Request.Headers.Add(TEXT("Origin"), Origins);
				const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
				if (!Response.IsValid()) { return; }
				TestEqual("An ambiguous or empty Origin returns 403", Response->Code, EHttpServerResponseCodes::Forbidden);
				TestFalse("Rejection does not grant an Origin", Response->Headers.Contains(TEXT("Access-Control-Allow-Origin")));
				TestTrue("Rejection varies by Origin", Response->Headers.Contains(TEXT("Vary")));
				TestTrue("Rejected requests cannot delete a session", FServerAccessor::HasSession(Server, SessionId));
			}
		});
	}

	for (const FString Version : {TEXT("2025-06-18"), TEXT("2025-11-25")})
	{
		It(Version, [this, Version]()
		{
			for (const FString Method : {TEXT("ping"), TEXT("tools/list"), TEXT("unknown"), TEXT("notifications/initialized"), TEXT("GET"), TEXT("DELETE"), TEXT("OPTIONS")})
			{
				Tests::RunTestCase(*this, FString::Printf(TEXT("rejects a terminated session on %s"), *Method), [this, Version, Method]()
				{
					FModelContextProtocolServer Server;
					const FString SessionId = Initialize(Server, Version);
					if (SessionId.IsEmpty()) { return; }
					FHttpServerRequest DeleteRequest;
					DeleteRequest.Verb = EHttpServerRequestVerbs::VERB_DELETE;
					DeleteRequest.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
					const TUniquePtr<FHttpServerResponse> Deleted = Send(Server, DeleteRequest);
					if (!Deleted.IsValid()) { return; }
					TestEqual("Deletion succeeds", Deleted->Code, EHttpServerResponseCodes::Accepted);
					TestFalse("The session was removed", FServerAccessor::HasSession(Server, SessionId));
					FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"%s\",\"params\":{\"protocolVersion\":\"%s\",\"capabilities\":{},\"clientInfo\":{\"name\":\"request-test\",\"version\":\"1\"}}}"), *Method, *Version));
					if (Method == TEXT("notifications/initialized")) { Request = MakeRequest(TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}")); }
					if (Method == TEXT("GET")) { Request.Verb = EHttpServerRequestVerbs::VERB_GET; }
					if (Method == TEXT("DELETE")) { Request.Verb = EHttpServerRequestVerbs::VERB_DELETE; }
					if (Method == TEXT("OPTIONS")) { Request.Verb = EHttpServerRequestVerbs::VERB_OPTIONS; }
					Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
					Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {Version});
					Request.Headers.Add(TEXT("Origin"), {TEXT("http://localhost:3000")});
					const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
					if (!Response.IsValid()) { return; }
					TestEqual("A terminated session always returns 404", Response->Code, EHttpServerResponseCodes::NotFound);
					TestTrue("Rejection retains CORS headers", Response->Headers.Contains(TEXT("Access-Control-Allow-Origin")));
					TestFalse("Rejection does not issue another session", Response->Headers.Contains(TEXT("Mcp-Session-Id")));
					TestFalse("The terminated session stays absent", FServerAccessor::HasSession(Server, SessionId));
					TestFalse("Recovery without a session header succeeds", Initialize(Server, Version).IsEmpty());
				});
			}

			for (const FString Method : {TEXT("ping"), TEXT("tools/list"), TEXT("GET"), TEXT("DELETE"), TEXT("OPTIONS")})
			{
				Tests::RunTestCase(*this, FString::Printf(TEXT("validates protocol headers on %s"), *Method), [this, Version, Method]()
				{
					FModelContextProtocolServer Server;
					const FString SessionId = Initialize(Server, Version);
					if (SessionId.IsEmpty()) { return; }
					FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"%s\"}"), *Method));
					if (Method == TEXT("GET")) { Request.Verb = EHttpServerRequestVerbs::VERB_GET; }
					if (Method == TEXT("DELETE")) { Request.Verb = EHttpServerRequestVerbs::VERB_DELETE; }
					if (Method == TEXT("OPTIONS")) { Request.Verb = EHttpServerRequestVerbs::VERB_OPTIONS; }
					Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
					const TArray<TArray<FString>> InvalidHeaders = {{}, {TEXT("")}, {TEXT("2099-01-01")}, {TEXT("2026-07-28")}, {Version, Version}, {Version == TEXT("2025-11-25") ? TEXT("2025-06-18") : TEXT("2025-11-25")}};
					for (const TArray<FString>& Values : InvalidHeaders)
					{
						Request.Headers.Add(TEXT("Mcp-Protocol-Version"), Values);
						const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
						if (!Response.IsValid()) { return; }
						TestEqual("An invalid or conflicting header returns 400", Response->Code, EHttpServerResponseCodes::BadRequest);
						TestTrue("Invalid headers cannot delete a session", FServerAccessor::HasSession(Server, SessionId));
					}
				});
			}
		});
	}

	It("includes Allow on GET 405 without requiring a session", [this]()
	{
		FModelContextProtocolServer Server;
		FHttpServerRequest Request;
		Request.Verb = EHttpServerRequestVerbs::VERB_GET;
		const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
		if (!Response.IsValid()) { return; }
		TestEqual("GET streaming remains unsupported", Response->Code, EHttpServerResponseCodes::BadMethod);
		const TArray<FString>* Allowed = Response->Headers.Find(TEXT("Allow"));
		if (!TestTrue("405 includes Allow", Allowed && Allowed->Num() == 1)) { return; }
		if (!Allowed) { return; }
		TestEqual("Allow lists the served methods", (*Allowed)[0], FString(TEXT("POST, DELETE, OPTIONS")));
	});

	for (const FString Identifier : {TEXT("null"), TEXT("true"), TEXT("false"), TEXT("{}"), TEXT("[]"), TEXT("0.1"), TEXT("1.0000000000000001"), TEXT("9007199254740992.5"), TEXT("1e-99999999999999999999")})
	{
		It(FString::Printf(TEXT("rejects invalid request identifier %s"), *Identifier), [this, Identifier]()
		{
			FModelContextProtocolServer Server;
			const FString Body = FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":%s,\"method\":\"ping\"}"), *Identifier);
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, MakeRequest(Body));
			if (!Response.IsValid()) { return; }
			TestEqual("Invalid identifiers return 400", Response->Code, EHttpServerResponseCodes::BadRequest);
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			TestFalse("Invalid identifiers cannot produce successful results", Envelope->HasField(TEXT("result")));
			const TSharedPtr<FJsonObject>* Error = nullptr;
			if (!TestTrue("Invalid identifiers have an error", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
			TestEqual("The error is InvalidRequest", (*Error)->GetNumberField(TEXT("code")), -32600.0);
			const TSharedPtr<FJsonValue> ResponseId = Envelope->TryGetField(TEXT("id"));
			TestTrue("An invalid identifier is not echoed", ResponseId.IsValid() && ResponseId->IsNull());
		});
	}

	for (const FString Body : {TEXT("null"), TEXT("[]"), TEXT("[{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}]"), TEXT("true"), TEXT("42"), TEXT("\"text\""), TEXT("{}"), TEXT("{\"jsonrpc\":\"1.0\",\"id\":1,\"method\":\"ping\"}"), TEXT("{\"jsonrpc\":\"2.0\",\"id\":1}")})
	{
		It(FString::Printf(TEXT("classifies valid JSON as an invalid request [%s]"), *Body), [this, Body]()
		{
			FModelContextProtocolServer Server;
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, MakeRequest(Body));
			if (!Response.IsValid()) { return; }
			TestEqual("The invalid request returns 400", Response->Code, EHttpServerResponseCodes::BadRequest);
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			const TSharedPtr<FJsonObject>* Error = nullptr;
			if (!TestTrue("The invalid request has an error", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
			TestEqual("The error is InvalidRequest", (*Error)->GetNumberField(TEXT("code")), -32600.0);
		});
	}

	for (const FString Body : {TEXT(""), TEXT("{"), TEXT("nul"), TEXT("[}"), TEXT("{} {}"), TEXT("{},{}"), TEXT("null trailing"), TEXT("true false"), TEXT("null, "), TEXT("{}, ")})
	{
		It(FString::Printf(TEXT("classifies malformed JSON as a parse error [%s]"), *Body), [this, Body]()
		{
			FModelContextProtocolServer Server;
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, MakeRequest(Body));
			if (!Response.IsValid()) { return; }
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			const TSharedPtr<FJsonObject>* Error = nullptr;
			if (!TestTrue("The malformed request has an error", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
			TestEqual("The error is ParseError", (*Error)->GetNumberField(TEXT("code")), -32700.0);
			const TSharedPtr<FJsonValue> ResponseId = Envelope->TryGetField(TEXT("id"));
			TestTrue("The undetectable identifier is explicitly null", ResponseId.IsValid() && ResponseId->IsNull());
		});
	}

	for (const FString Method : {TEXT("unknown"), TEXT("ping"), TEXT("initialize"), TEXT("tools/list"), TEXT("tools/call"), TEXT("resources/read")})
	{
		It(FString::Printf(TEXT("rejects unsupported notification %s without a response identifier"), *Method), [this, Method]()
		{
			FModelContextProtocolServer Server;
			const FString SessionId = Initialize(Server, TEXT("2025-11-25"));
			if (SessionId.IsEmpty()) { return; }
			FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"%s\"}"), *Method));
			Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
			if (!Response.IsValid()) { return; }
			TestEqual("The unsupported notification returns 400", Response->Code, EHttpServerResponseCodes::BadRequest);
			if (!Response->Body.IsEmpty())
			{
				const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
				if (!Envelope.IsValid()) { return; }
				TestFalse("Notification rejections omit id", Envelope->HasField(TEXT("id")));
				TestFalse("Notification rejections have no result", Envelope->HasField(TEXT("result")));
				TestTrue("Notification rejections carry an error", Envelope->HasField(TEXT("error")));
			}
		});
	}

	for (const FString Identifier : {TEXT("9007199254740993"), TEXT("18446744073709551617"), TEXT("-9007199254740993"), TEXT("1.0"), TEXT("10e-1"), TEXT("1e99999999999999999999")})
	{
		It(FString::Printf(TEXT("preserves exact numeric response identifier %s"), *Identifier), [this, Identifier]()
		{
			FModelContextProtocolServer Server;
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":%s,\"method\":\"ping\"}"), *Identifier)));
			if (!Response.IsValid()) { return; }
			TestEqual("An integer identifier succeeds", Response->Code, EHttpServerResponseCodes::Ok);
			const FString Body(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response->Body.GetData()), Response->Body.Num()));
			TSharedPtr<FJsonObject> Envelope;
			if (!TestTrue("The result is valid JSON", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Envelope, FJsonSerializer::EFlags::StoreNumbersAsStrings))) { return; }
			const TSharedPtr<FJsonValue> ResponseId = Envelope->TryGetField(TEXT("id"));
			if (!TestTrue("The response retains a numeric identifier", ResponseId.IsValid() && ResponseId->Type == EJson::Number)) { return; }
			TestEqual("Serialization retains the exact number token", ResponseId->AsString(), Identifier);
		});
	}

	It("routes cancellation to the exact active request identity", [this]()
	{
		const TArray<FString> Identifiers = {TEXT("\"case\""), TEXT("\"CASE\""), TEXT("\"1\""), TEXT("1"), TEXT("9007199254740992"), TEXT("9007199254740993"), TEXT("\"a\\u0000b\""), TEXT("\"a\\u0000c\"")};
		TArray<int32> ResponseCounts;
		ResponseCounts.Init(0, Identifiers.Num());
		const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
		Tool->Name = TEXT("exact_identity_cancellation");
		Tool->bDeferCompletion = true;
		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		Module.AddTool(Tool);
		ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
		FModelContextProtocolServer Server;
		const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("identity-session"));
		ON_SCOPE_EXIT { Tool->CompleteAllDeferred(); };
		for (int32 Index = 0; Index < Identifiers.Num(); ++Index)
		{
			FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":%s,\"method\":\"tools/call\",\"params\":{\"name\":\"%s\"}}"), *Identifiers[Index], *Tool->Name));
			Request.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID});
			FServerAccessor::ProcessPostRequest(Server, Request, [&ResponseCounts, Index](TUniquePtr<FHttpServerResponse>&&) { ++ResponseCounts[Index]; });
			TestEqual("Accepted work has no response before completion", ResponseCounts[Index], 0);
		}
		if (!TestEqual("All distinct identifiers start their own invocation", Tool->DeferredCompletions.Num(), Identifiers.Num())) { return; }
		for (int32 Index = Identifiers.Num() - 1; Index >= 0; --Index)
		{
			const FString CancelIdentifier = Index == 3 ? TEXT("10e-1") : Identifiers[Index];
			FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":%s}}"), *CancelIdentifier));
			Request.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID});
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
			if (!Response.IsValid()) { return; }
			TestEqual("Cancellation is accepted", Response->Code, EHttpServerResponseCodes::Accepted);
			TestTrue("Cancellation reaches the dispatched invocation", Tool->LastCancelledRequestId == Tool->DeferredCompletions[Index].RequestId);
			TestEqual("Only this invocation receives its closing response", ResponseCounts[Index], 1);
			TestEqual("Other invocations remain active", Session->RequestState.ActiveRequests.Num(), Index);
			Tool->CompleteDeferredByOrder(Index);
			TestEqual("Late completion cannot write a second response", ResponseCounts[Index], 1);
			TestTrue("Completion releases its cancellation reservation", Session->RequestState.CancelledRequestsPendingCompletion.IsEmpty());
		}
	});

	for (const FString Identifier : {TEXT("null"), TEXT("true"), TEXT("0.1"), TEXT("1.0000000000000001")})
	{
		It(FString::Printf(TEXT("rejects invalid cancellation identifier %s"), *Identifier), [this, Identifier]()
		{
			FModelContextProtocolServer Server;
			const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("invalid-cancel-session"));
			FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":%s}}"), *Identifier));
			Request.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID});
			AddExpectedError(TEXT("Expected requestId for notifications/cancelled"), EAutomationExpectedErrorFlags::Contains, 1);
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
			if (!Response.IsValid()) { return; }
			TestEqual("Invalid cancellation identifiers return 400", Response->Code, EHttpServerResponseCodes::BadRequest);
			if (!Response->Body.IsEmpty())
			{
				const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
				if (!Envelope.IsValid()) { return; }
				TestFalse("Notification errors omit the request identifier", Envelope->HasField(TEXT("id")));
			}
		});
	}

	for (const FString Method : {TEXT("tools/list"), TEXT("resources/list")})
	{
		It(FString::Printf(TEXT("rejects non-string cursors for %s"), *Method), [this, Method]()
		{
			FModelContextProtocolServer Server;
			const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("cursor-session"));
			const int32 SavedPageSize = PaginationPageSize;
			ON_SCOPE_EXIT { PaginationPageSize = SavedPageSize; };
			AddExpectedError(TEXT("Expected a string pagination cursor"), EAutomationExpectedErrorFlags::Contains, 10);
			for (const int32 PageSize : {0, 2})
			{
				PaginationPageSize = PageSize;
				for (const FString Cursor : {TEXT("0"), TEXT("null"), TEXT("true"), TEXT("[]"), TEXT("{}")})
				{
					FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"%s\",\"params\":{\"cursor\":%s}}"), *Method, *Cursor));
					Request.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID});
					const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
					if (!Response.IsValid()) { return; }
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					if (!Envelope.IsValid()) { return; }
					const TSharedPtr<FJsonObject>* Error = nullptr;
					if (!TestTrue("An invalid cursor has an error", Envelope->TryGetObjectField(TEXT("error"), Error))) { continue; }
					TestEqual("The cursor error is Invalid params", (*Error)->GetNumberField(TEXT("code")), -32602.0);
				}
			}
		});
	}

	It("preserves valid request identifiers and accepted notifications", [this]()
	{
		FModelContextProtocolServer Server;
		const FString SessionId = Initialize(Server, TEXT("2025-11-25"));
		if (SessionId.IsEmpty()) { return; }
		for (const FString Identifier : {TEXT("\"\""), TEXT("\"request\""), TEXT("0"), TEXT("-1"), TEXT("123456789")})
		{
			FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":%s,\"method\":\"ping\"}"), *Identifier));
			Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
			if (!Response.IsValid()) { return; }
			TestEqual("A valid request identifier succeeds", Response->Code, EHttpServerResponseCodes::Ok);
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			TSharedPtr<FJsonObject> Input;
			if (!TestTrue("The identifier fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString::Printf(TEXT("{\"id\":%s}"), *Identifier)), Input)) || !Input.IsValid()) { return; }
			const TSharedPtr<FJsonValue> InputId = Input->TryGetField(TEXT("id"));
			const TSharedPtr<FJsonValue> ResponseId = Envelope->TryGetField(TEXT("id"));
			if (!TestTrue("The request and response contain identifiers", InputId.IsValid() && ResponseId.IsValid())) { return; }
			TestTrue("The response preserves the identifier", FJsonValue::CompareEqual(*InputId, *ResponseId));
		}
		for (const FString Method : {TEXT("notifications/initialized"), TEXT("notifications/cancelled")})
		{
			FHttpServerRequest Request = MakeRequest(FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"%s\",\"params\":{\"requestId\":\"not-active\"}}"), *Method));
			Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
			const TUniquePtr<FHttpServerResponse> Response = Send(Server, Request);
			if (!Response.IsValid()) { return; }
			TestEqual("A supported notification is accepted", Response->Code, EHttpServerResponseCodes::Accepted);
			TestTrue("An accepted notification has no response body", Response->Body.IsEmpty());
		}
	});

	for (const bool bStreaming : {false, true})
	{
		It(bStreaming ? TEXT("terminates malformed result SSE with an internal error") : TEXT("rejects malformed result JSON with an internal error"), [this, bStreaming]()
		{
			const bool bWasProtocolVersionSupported = IsProtocolVersionSupported(EProtocolVersion::Version2026_07_28, GetDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion);
			TArray<TUniquePtr<FHttpServerResponse>> Responses;
			FModelContextProtocolServer Server;
			const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
			Tool->Name = TEXT("malformed_result_metadata");
			Tool->RunFunction = [](const TSharedPtr<FJsonObject>&)
			{
				FModelContextProtocolToolResult Result = UE::ModelContextProtocol::MakeTextResult(TEXT("result"));
				Result.JsonObject->SetStringField(TEXT("_meta"), TEXT("invalid"));
				return Result;
			};
			IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
			Module.AddTool(Tool);
			ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
			const TSharedRef<FModelContextProtocolSession> Session = FServerAccessor::AddInitializedSession(Server, TEXT("injected-version"), EProtocolVersion::Version2026_07_28);
			const FHttpResultCallback OnComplete = [&Responses](TUniquePtr<FHttpServerResponse>&& Response) { Responses.Add(MoveTemp(Response)); };
			FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueNumber>(7), Tool->Name, FHttpServerRequest(), nullptr, OnComplete, bStreaming);
			if (!TestEqual("The call writes one response", Responses.Num(), 1) || !Responses[0].IsValid()) { return; }
			const FHttpServerResponse& Final = *Responses[0];
			TSharedPtr<FJsonObject> Envelope;
			if (bStreaming)
			{
				const TArray<FString> Events = FServerAccessor::DrainStreamingBody(Final.StreamingBodyQueue);
				if (!TestEqual("The stream holds the opening comment and the error", Events.Num(), 2)) { return; }
				TestTrue("The error terminates the stream", Final.StreamingBodyComplete.IsValid() && Final.StreamingBodyComplete->Load());
				FString Body = Events.Last();
				TestTrue("The final write is an SSE message", Body.RemoveFromStart(TEXT("event: message\r\ndata: ")));
				TestTrue("The SSE data is JSON", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Envelope));
			}
			else
			{
				TestEqual("The JSON result returns HTTP 500", Final.Code, EHttpServerResponseCodes::ServerError);
				Envelope = ParseResponse(Final);
			}
			if (!Envelope.IsValid()) { return; }
			TestFalse("A failed result has no result member", Envelope->HasField(TEXT("result")));
			TestEqual("The original identifier is retained", Envelope->GetNumberField(TEXT("id")), 7.0);
			const TSharedPtr<FJsonObject>* Error = nullptr;
			if (!TestTrue("A failed result has an error", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
			TestEqual("The result error is internal", (*Error)->GetNumberField(TEXT("code")), -32603.0);
			TestTrue("The invocation is removed", Session->RequestState.ActiveRequests.IsEmpty());
			TestTrue("No cancelled invocation remains", Session->RequestState.CancelledRequestsPendingCompletion.IsEmpty());
			Server.Stop();
			TestEqual("Teardown sends no extra write", Responses.Num(), 1);
			TestEqual("Teardown queues no extra event", FServerAccessor::DrainStreamingBody(Final.StreamingBodyQueue).Num(), 0);
			TestEqual("The injected version does not change support", IsProtocolVersionSupported(EProtocolVersion::Version2026_07_28, GetDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion), bWasProtocolVersionSupported);
		});
	}
}

#endif
