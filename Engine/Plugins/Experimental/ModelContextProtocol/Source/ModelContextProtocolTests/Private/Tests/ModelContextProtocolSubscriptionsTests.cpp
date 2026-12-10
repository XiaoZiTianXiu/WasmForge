// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolServerAccessor.h"
#include "ModelContextProtocolSettings.h"
#include "ModelContextProtocolTestUtilities.h"
#include "IModelContextProtocolModule.h"
#include "Mocks/MockModelContextProtocolResourceProvider.h"
#include "Mocks/MockModelContextProtocolTool.h"
#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "Dom/JsonObject.h"
#include "HttpServerModule.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopedSlowTask.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FModelContextProtocolSubscriptionsTests, "AIAssistant.ModelContextProtocol.Subscriptions", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	UE::ModelContextProtocol::EProtocolVersion PreviousMaximumProtocolVersion = UE::ModelContextProtocol::DefaultMaximumProtocolVersion;
	TUniquePtr<FHttpServerResponse> Post(FModelContextProtocolServer& Server, const FString& Filter, const FString& RequestId = TEXT("7"), TOptional<TWeakPtr<const FHttpConnectionLiveness>> Liveness = {}, bool bTasks = false);
	TSharedPtr<FJsonObject> Dequeue(FHttpServerResponse& Response);
END_DEFINE_SPEC(FModelContextProtocolSubscriptionsTests)

TUniquePtr<FHttpServerResponse> FModelContextProtocolSubscriptionsTests::Post(FModelContextProtocolServer& Server, const FString& Filter, const FString& RequestId, TOptional<TWeakPtr<const FHttpConnectionLiveness>> Liveness, bool bTasks)
{
	FHttpServerRequest Request;
	Request.Headers.Add(TEXT("Mcp-Protocol-Version"), { TEXT("2026-07-28") });
	Request.Headers.Add(TEXT("Mcp-Method"), { TEXT("subscriptions/listen") });
	Request.Headers.Add(TEXT("Origin"), { TEXT("http://localhost:3000") });
	Request.ConnectionLiveness = Liveness;
	const TCHAR* Capabilities = bTasks ? TEXT("{\"extensions\":{\"io.modelcontextprotocol/tasks\":{}}}") : TEXT("{}");
	const FString Body = FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":%s,\"method\":\"subscriptions/listen\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":%s},\"notifications\":%s}}"), *RequestId, Capabilities, *Filter);
	const FTCHARToUTF8 Encoded(*Body);
	Request.Body.Append(reinterpret_cast<const uint8*>(Encoded.Get()), Encoded.Length());
	TUniquePtr<FHttpServerResponse> Response;
	int32 Writes = 0;
	UE::ModelContextProtocol::FServerAccessor::ProcessPostRequest(Server, Request, [&](TUniquePtr<FHttpServerResponse>&& Result)
	{
		++Writes;
		Response = MoveTemp(Result);
	});
	TestEqual(TEXT("The opener invokes its response callback once"), Writes, 1);
	return Response;
}

TSharedPtr<FJsonObject> FModelContextProtocolSubscriptionsTests::Dequeue(FHttpServerResponse& Response)
{
	TArray<uint8> Frame;
	if (!Response.StreamingBodyQueue.IsValid() || !Response.StreamingBodyComplete.IsValid() || !Response.StreamingBodyQueue->Dequeue(Frame))
	{
		AddError(TEXT("Expected one queued SSE message"));
		return nullptr;
	}
	FString Text(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Frame.GetData()), Frame.Num()));
	TestTrue(TEXT("The frame uses the SSE message event"), Text.RemoveFromStart(TEXT("event: message\r\ndata: ")));
	TSharedPtr<FJsonObject> Message;
	TestTrue(TEXT("The frame contains a complete JSON message"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Message));
	return Message;
}

void FModelContextProtocolSubscriptionsTests::Define()
{
	using namespace UE::ModelContextProtocol;
	BeforeEach([this]()
	{
		auto* Settings = GetMutableDefault<UModelContextProtocolSettings>();
		PreviousMaximumProtocolVersion = Settings->MaximumProtocolVersion;
		Settings->MaximumProtocolVersion = DefaultMaximumProtocolVersion;
	});
	AfterEach([this]() { GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion = PreviousMaximumProtocolVersion; });

	It("acknowledges first and preserves integer and string request IDs", [this]()
	{
		for (const FString& Id : { FString(TEXT("7")), FString(TEXT("\"seven\"")) })
		{
			FModelContextProtocolServer Server;
			auto Response = Post(Server, TEXT("{\"toolsListChanged\":true,\"promptsListChanged\":true,\"unknown\":{}}"), Id);
			if (!Response.IsValid()) { return; }
			TestEqual(TEXT("The subscription opener returns HTTP success"), Response->Code, EHttpServerResponseCodes::Ok);
			const auto* CorsHeader = Response->Headers.Find(TEXT("Access-Control-Allow-Origin"));
			if (!TestNotNull(TEXT("The stream includes a CORS header"), CorsHeader) || !TestEqual(TEXT("The CORS header has one value"), CorsHeader->Num(), 1)) { return; }
			TestEqual(TEXT("The stream uses CORS headers"), (*CorsHeader)[0], FString(TEXT("http://localhost:3000")));
			TestEqual(TEXT("Queue completion controls stream framing"), Response->Flags, EHttpServerResponseFlags::None);
			Server.ScheduleToolsListChangedBroadcast();
			FServerAccessor::Tick(Server, 0.016f);
			auto Acknowledgment = Dequeue(*Response);
			if (!Acknowledgment.IsValid()) { return; }
			TestEqual(TEXT("The first message acknowledges the filter"), Acknowledgment->GetStringField(TEXT("method")), FString(TEXT("notifications/subscriptions/acknowledged")));
			const auto FindSubscriptionId = [](const TSharedPtr<FJsonObject>& Body) -> TSharedPtr<FJsonValue>
			{
				const TSharedPtr<FJsonObject>* Metadata = nullptr;
				return Body && Body->TryGetObjectField(TEXT("_meta"), Metadata) && Metadata->IsValid() ? (*Metadata)->TryGetField(TEXT("io.modelcontextprotocol/subscriptionId")) : nullptr;
			};
			const auto Params = Acknowledgment->GetObjectField(TEXT("params"));
			if (!TestTrue(TEXT("The acknowledgment includes params"), Params.IsValid())) { return; }
			const auto MatchesOpener = [&Id](const TSharedPtr<FJsonValue>& Value)
			{
				return Value && (Id == TEXT("7") ? Value->Type == EJson::Number && Value->AsNumber() == 7.0 : Value->Type == EJson::String && Value->AsString().Equals(TEXT("seven"), ESearchCase::CaseSensitive));
			};
			TestTrue(TEXT("The acknowledgment preserves the subscription ID"), MatchesOpener(FindSubscriptionId(Params)));
			const auto Accepted = Params->GetObjectField(TEXT("notifications"));
			if (!TestTrue(TEXT("The acknowledgment includes the accepted filter"), Accepted.IsValid())) { return; }
			TestTrue(TEXT("The accepted filter includes catalog notifications"), Accepted->GetBoolField(TEXT("toolsListChanged")));
			TestFalse(TEXT("Unsupported notification kinds are omitted"), Accepted->HasField(TEXT("promptsListChanged")));
			FServerAccessor::Tick(Server, 0.016f);
			auto Change = Dequeue(*Response);
			if (!Change.IsValid()) { return; }
			TestEqual(TEXT("The next message reports a catalog change"), Change->GetStringField(TEXT("method")), FString(TEXT("notifications/tools/list_changed")));
			const auto ChangeId = FindSubscriptionId(Change->GetObjectField(TEXT("params")));
			TestTrue(TEXT("The change preserves the subscription ID"), MatchesOpener(ChangeId));
			Server.Stop();
			auto Final = Dequeue(*Response);
			if (!Final.IsValid()) { return; }
			const auto RequestId = Final->TryGetField(TEXT("id"));
			const auto SubscriptionId = FindSubscriptionId(Final->GetObjectField(TEXT("result")));
			TestTrue(TEXT("Completion preserves the original request ID"), MatchesOpener(RequestId));
			TestTrue(TEXT("Completion metadata preserves the subscription ID"), MatchesOpener(SubscriptionId));
			TestTrue(TEXT("Stop completes the producer"), Response->StreamingBodyComplete->Load(EMemoryOrder::Relaxed));
		}
	});

	It("acknowledges before a catalog publication triggered during resource admission", [this]()
	{
		FModelContextProtocolServer Server;
		struct FPublishingProvider final : FMockModelContextProtocolResourceProvider
		{
			FModelContextProtocolServer* Server = nullptr;
			mutable bool bPublishedDuringAdmission = false;
			virtual bool CanReadResource(const FString& Uri) const override
			{
				bPublishedDuringAdmission = true;
				Server->ScheduleToolsListChangedBroadcast();
				return Uri == TEXT("unreal://test/setup-publication");
			}
		};
		auto Provider = MakeShared<FPublishingProvider>();
		Provider->Server = &Server;
		Provider->AddTextResource(TEXT("unreal://test/setup-publication"), TEXT("snapshot"));
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(Provider);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
		auto Response = Post(Server, TEXT("{\"toolsListChanged\":true,\"resourceSubscriptions\":[\"unreal://test/setup-publication\"]}"));
		if (!Response.IsValid()) { return; }
		TestTrue(TEXT("The provider publishes during listen setup"), Provider->bPublishedDuringAdmission);
		FServerAccessor::Tick(Server, 0.016f);
		const auto Acknowledgment = Dequeue(*Response);
		if (!Acknowledgment.IsValid()) { return; }
		TestEqual(TEXT("Admission publication cannot precede acknowledgment"), Acknowledgment->GetStringField(TEXT("method")), FString(TEXT("notifications/subscriptions/acknowledged")));
		FServerAccessor::Tick(Server, 0.016f);
		const auto Change = Dequeue(*Response);
		if (!Change.IsValid()) { return; }
		TestEqual(TEXT("The setup publication follows acknowledgment"), Change->GetStringField(TEXT("method")), FString(TEXT("notifications/tools/list_changed")));
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue(TEXT("The setup publication appears once"), Response->StreamingBodyQueue->IsEmpty());
	});

	It("publishes successful direct catalog mutations without refresh or rejected mutation events", [this]()
	{
		FModelContextProtocolServer Server;
		auto& Module = IModelContextProtocolModule::GetChecked();
		auto Tool = MakeShared<FMockModelContextProtocolTool>();
		Tool->Name = TEXT("subscription_catalog_mutation_test");
		int32 Refreshes = 0;
		const auto RefreshHandle = Module.OnRefreshTools().AddLambda([&Refreshes]() { ++Refreshes; });
		ON_SCOPE_EXIT
		{
			Module.OnRefreshTools().Remove(RefreshHandle);
			Module.RemoveTool(Tool);
		};
		AddExpectedError(TEXT("is already registered"), EAutomationExpectedErrorFlags::Contains, 2);
		auto Stream = Post(Server, TEXT("{\"toolsListChanged\":true}"));
		if (!Stream.IsValid() || !Dequeue(*Stream).IsValid()) { return; }
		TestTrue(TEXT("Direct tool addition succeeds"), Module.AddTool(Tool));
		TestFalse(TEXT("Duplicate addition is rejected"), Module.AddTool(Tool));
		FServerAccessor::Tick(Server, 0.016f);
		const auto Added = Dequeue(*Stream);
		if (!Added.IsValid()) { return; }
		TestEqual(TEXT("Addition publishes a catalog change"), Added->GetStringField(TEXT("method")), FString(TEXT("notifications/tools/list_changed")));
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue(TEXT("Repeated addition schedules coalesce"), Stream->StreamingBodyQueue->IsEmpty());
		TestFalse(TEXT("A second duplicate addition is rejected"), Module.AddTool(Tool));
		auto AbsentTool = MakeShared<FMockModelContextProtocolTool>();
		AbsentTool->Name = TEXT("subscription_absent_tool");
		TestFalse(TEXT("Removing an absent tool fails"), Module.RemoveTool(AbsentTool));
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue(TEXT("Rejected mutations publish no catalog change"), Stream->StreamingBodyQueue->IsEmpty());
		TestTrue(TEXT("Direct tool removal succeeds"), Module.RemoveTool(Tool));
		FServerAccessor::Tick(Server, 0.016f);
		const auto Removed = Dequeue(*Stream);
		if (!Removed.IsValid()) { return; }
		TestEqual(TEXT("Removal publishes a catalog change"), Removed->GetStringField(TEXT("method")), FString(TEXT("notifications/tools/list_changed")));
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue(TEXT("Removal publishes once"), Stream->StreamingBodyQueue->IsEmpty());
		TestEqual(TEXT("Registration mutations do not request tool refresh"), Refreshes, 0);
	});

	It("forwards module changes to independent servers and removes their bindings on stop", [this]()
	{
		FModelContextProtocolServer First;
		FModelContextProtocolServer Second;
		auto& Module = IModelContextProtocolModule::GetChecked();
		auto Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
		Provider->AddTextResource(TEXT("unreal://test/independent-forwarding"), TEXT("snapshot"));
		Module.AddResourceProvider(Provider);
		auto Tool = MakeShared<FMockModelContextProtocolTool>();
		Tool->Name = TEXT("independent_server_forwarding_test");
		ON_SCOPE_EXIT { Module.RemoveTool(Tool); Module.RemoveResourceProvider(Provider); };
		auto FirstStream = Post(First, TEXT("{\"toolsListChanged\":true,\"resourceSubscriptions\":[\"unreal://test/independent-forwarding\"]}"));
		auto SecondStream = Post(Second, TEXT("{\"toolsListChanged\":true,\"resourceSubscriptions\":[\"unreal://test/independent-forwarding\"]}"));
		if (!FirstStream.IsValid() || !SecondStream.IsValid() || !Dequeue(*FirstStream).IsValid() || !Dequeue(*SecondStream).IsValid()) { return; }
		Module.AddTool(Tool);
		Provider->OnResourceChanged().Broadcast(TEXT("unreal://test/independent-forwarding"));
		for (const auto& Entry : { TPair<FModelContextProtocolServer*, FHttpServerResponse*>(&First, FirstStream.Get()), TPair<FModelContextProtocolServer*, FHttpServerResponse*>(&Second, SecondStream.Get()) })
		{
			FServerAccessor::Tick(*Entry.Key, 0.016f);
			auto Catalog = Dequeue(*Entry.Value);
			if (!Catalog.IsValid()) { return; }
			TestEqual(TEXT("Each independent server observes catalog changes"), Catalog->GetStringField(TEXT("method")), FString(TEXT("notifications/tools/list_changed")));
			FServerAccessor::Tick(*Entry.Key, 0.016f);
			auto Resource = Dequeue(*Entry.Value);
			if (!Resource.IsValid()) { return; }
			TestEqual(TEXT("Each independent server observes resource changes"), Resource->GetStringField(TEXT("method")), FString(TEXT("notifications/resources/updated")));
		}
		First.Stop();
		TestEqual(TEXT("Stop removes both change notification bindings"), FServerAccessor::CountChangeNotificationBindings(First), 0);
		TestEqual(TEXT("The other server keeps both change notification bindings"), FServerAccessor::CountChangeNotificationBindings(Second), 2);
		Module.RemoveTool(Tool);
		FServerAccessor::Tick(Second, 0.016f);
		TestTrue(TEXT("The remaining server still publishes changes"), Dequeue(*SecondStream).IsValid());
	});

	It("coalesces catalog changes while its single queue slot is occupied", [this]()
	{
		FModelContextProtocolServer Server;
		auto Response = Post(Server, TEXT("{\"toolsListChanged\":true}"));
		if (!Response.IsValid()) { return; }
		for (int32 Index = 0; Index < 100; ++Index)
		{
			Server.ScheduleToolsListChangedBroadcast();
			FServerAccessor::Tick(Server, 0.016f);
		}
		if (!Dequeue(*Response)) { return; }
		TestTrue(TEXT("Only the acknowledgment occupied the queue"), Response->StreamingBodyQueue->IsEmpty());
		FServerAccessor::Tick(Server, 0.016f);
		Dequeue(*Response);
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue(TEXT("Repeated schedules produce one pending change"), Response->StreamingBodyQueue->IsEmpty());
	});

	It("keeps equal IDs on separate connections independent", [this]()
	{
		FModelContextProtocolServer Server;
		TSharedPtr<FHttpConnectionLiveness> FirstLiveness = MakeShared<FHttpConnectionLiveness>();
		auto First = Post(Server, TEXT("{\"toolsListChanged\":true}"), TEXT("1"), TWeakPtr<const FHttpConnectionLiveness>(FirstLiveness));
		auto Second = Post(Server, TEXT("{\"toolsListChanged\":true}"), TEXT("1"));
		if (!First.IsValid() || !Second.IsValid()) { return; }
		if (!Dequeue(*First) || !Dequeue(*Second)) { return; }
		FirstLiveness.Reset();
		Server.ScheduleToolsListChangedBroadcast();
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue(TEXT("The disconnected producer completes"), First->StreamingBodyComplete->Load(EMemoryOrder::Relaxed));
		TestTrue(TEXT("The disconnected observer receives no change"), First->StreamingBodyQueue->IsEmpty());
		TestFalse(TEXT("The other connection remains open"), Second->StreamingBodyComplete->Load(EMemoryOrder::Relaxed));
		Dequeue(*Second);
	});

	It("rejects malformed known filters before opening SSE", [this]()
	{
		for (const TCHAR* Filter : { TEXT("null"), TEXT("[]"), TEXT("{\"toolsListChanged\":1}"), TEXT("{\"promptsListChanged\":{}}"), TEXT("{\"resourcesListChanged\":\"true\"}"), TEXT("{\"resourceSubscriptions\":[1]}"), TEXT("{\"taskIds\":false}") })
		{
			FModelContextProtocolServer Server;
			auto Response = Post(Server, Filter, TEXT("7"), {}, true);
			if (!Response.IsValid()) { return; }
			TestFalse(TEXT("An invalid filter does not open a queue"), Response->StreamingBodyQueue.IsValid());
			TestEqual(TEXT("An invalid filter returns a client error"), Response->Code, EHttpServerResponseCodes::BadRequest);
			TSharedPtr<FJsonObject> Reply;
			const FString Body(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response->Body.GetData()), Response->Body.Num()));
			if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Reply) || !Reply.IsValid())
			{
				AddError(TEXT("The refusal must contain a JSON object"));
				return;
			}
			int32 ErrorCode = 0;
			TestTrue(TEXT("The server rejects the filter as invalid parameters"), Reply->GetObjectField(TEXT("error"))->TryGetNumberField(TEXT("code"), ErrorCode) && ErrorCode == -32602);
		}
	});

	It("releases a disconnected stream slot before admitting another stream", [this]()
	{
		FModelContextProtocolServer Server;
		TSharedPtr<FHttpConnectionLiveness> Liveness = MakeShared<FHttpConnectionLiveness>();
		TArray<TUniquePtr<FHttpServerResponse>> Streams;
		for (int32 Index = 0; Index < 32; ++Index)
		{
			Streams.Add(Post(Server, TEXT("{}"), TEXT("1"), TWeakPtr<const FHttpConnectionLiveness>(Liveness)));
		}
		auto Rejected = Post(Server, TEXT("{}"));
		if (!Rejected.IsValid()) { return; }
		TestEqual(TEXT("The stream cap rejects admission"), Rejected->Code, EHttpServerResponseCodes::ServiceUnavail);
		Liveness.Reset();
		auto Replacement = Post(Server, TEXT("{}"));
		if (!Replacement.IsValid()) { return; }
		TestTrue(TEXT("Disconnected slots are available at admission"), Replacement->StreamingBodyQueue.IsValid());
	});

	It("bounds the total retained resource URI length", [this]()
	{
		FModelContextProtocolServer Server;
		const FString Prefix = TEXT("test://subscription/");
		const FString Uri = Prefix + FString::ChrN(32768 - Prefix.Len() - 1, TEXT('x'));
		const auto AtLimit = Post(Server, *FString::Printf(TEXT("{\"resourceSubscriptions\":[\"%sa\",\"%sb\"]}"), *Uri, *Uri));
		const auto OverLimit = Post(Server, *FString::Printf(TEXT("{\"resourceSubscriptions\":[\"%sa\",\"%sbb\"]}"), *Uri, *Uri));
		if (!AtLimit.IsValid() || !OverLimit.IsValid()) { return; }
		TestTrue(TEXT("The limit permits a stream"), AtLimit->StreamingBodyQueue.IsValid());
		TestEqual(TEXT("One extra character exceeds capacity"), OverLimit->Code, EHttpServerResponseCodes::ServiceUnavail);
		TestFalse(TEXT("A capacity rejection does not allocate a stream"), OverLimit->StreamingBodyQueue.IsValid());
	});

	It("rejects an invalid resource URI before asking providers", [this]()
	{
		struct FPermissiveProvider final : FMockModelContextProtocolResourceProvider
		{
			mutable bool bAskedToRead = false;
			virtual bool CanReadResource(const FString& Uri) const override
			{
				bAskedToRead = true;
				return true;
			}
		};
		FModelContextProtocolServer Server;
		auto Provider = MakeShared<FPermissiveProvider>();
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(Provider);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
		auto Response = Post(Server, TEXT("{\"resourceSubscriptions\":[\"missing-scheme\"]}"));
		if (!Response.IsValid()) { return; }
		TestEqual(TEXT("An invalid URI returns a client error"), Response->Code, EHttpServerResponseCodes::BadRequest);
		TestFalse(TEXT("An invalid URI opens no stream"), Response->StreamingBodyQueue.IsValid());
		TestFalse(TEXT("The server rejects the URI before provider admission"), Provider->bAskedToRead);
	});

	It("completes a backed-up producer after its queued acknowledgment", [this]()
	{
		auto Server = MakeUnique<FModelContextProtocolServer>();
		auto Response = Post(*Server, TEXT("{}"));
		if (!Response.IsValid()) { return; }
		if (!TestTrue(TEXT("The stream has a completion flag"), Response->StreamingBodyComplete.IsValid())) { return; }
		Server.Reset();
		TestTrue(TEXT("Destruction completes the producer"), Response->StreamingBodyComplete->Load(EMemoryOrder::Relaxed));
		auto Message = Dequeue(*Response);
		if (!Message.IsValid()) { return; }
		TestEqual(TEXT("Queued data remains intact"), Message->GetStringField(TEXT("method")), FString(TEXT("notifications/subscriptions/acknowledged")));
		const auto Final = Dequeue(*Response);
		if (!Final.IsValid()) { return; }
		TestTrue(TEXT("A queued acknowledgment precedes the final response"), Final->HasField(TEXT("result")));
		TestTrue(TEXT("The final response drains the producer"), Response->StreamingBodyQueue->IsEmpty());
	});

	It("rejects modern subscriptions with an explicit older maximum", [this]()
	{
		FModelContextProtocolServer ModernMaximumServer;
		const FCapturedResponse ModernMaximumDiscovery = FServerAccessor::RunInitializeAndCaptureResponse(ModernMaximumServer);
		TSharedPtr<FJsonObject> ModernMaximumMessage;
		if (!TestTrue(TEXT("Legacy discovery under the modern maximum returns JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ModernMaximumDiscovery.Body), ModernMaximumMessage))) { return; }
		GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion = EProtocolVersion::Version2025_11_25;
		FModelContextProtocolServer Server;
		const FCapturedResponse OlderMaximumDiscovery = FServerAccessor::RunInitializeAndCaptureResponse(Server);
		TSharedPtr<FJsonObject> OlderMaximumMessage;
		if (!TestTrue(TEXT("Legacy discovery under the older maximum returns JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(OlderMaximumDiscovery.Body), OlderMaximumMessage))) { return; }
		const auto ModernCapabilities = ModernMaximumMessage->GetObjectField(TEXT("result"))->TryGetField(TEXT("capabilities"));
		const auto OlderCapabilities = OlderMaximumMessage->GetObjectField(TEXT("result"))->TryGetField(TEXT("capabilities"));
		if (!ModernCapabilities.IsValid() || ModernCapabilities->Type != EJson::Object || !OlderCapabilities.IsValid() || OlderCapabilities->Type != EJson::Object)
		{
			AddError(TEXT("Both discovery responses must include capabilities"));
			return;
		}
		const auto Capabilities = OlderCapabilities->AsObject();
		TestFalse(TEXT("Legacy discovery does not advertise Tasks"), Capabilities->HasField(TEXT("extensions")));
		TestFalse(TEXT("Legacy discovery does not advertise resource list changes"), Capabilities->GetObjectField(TEXT("resources"))->HasField(TEXT("listChanged")));
		TestTrue(TEXT("The maximum override preserves all legacy capabilities"), FJsonValue::CompareEqual(*ModernCapabilities, *OlderCapabilities));
		auto Response = Post(Server, TEXT("{}"));
		if (!Response.IsValid()) { return; }
		TestEqual(TEXT("An explicit older maximum rejects the modern request"), Response->Code, EHttpServerResponseCodes::BadRequest);
		TestFalse(TEXT("An unsupported protocol opens no stream"), Response->StreamingBodyQueue.IsValid());
	});

	It("delivers each pending resource while another resource keeps changing", [this]()
	{
		FModelContextProtocolServer Server;
		auto Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
		const FString FirstUri = TEXT("unreal://test/fairness/first");
		const FString SecondUri = TEXT("unreal://test/fairness/second");
		Provider->AddTextResource(FirstUri, TEXT("first"));
		Provider->AddTextResource(SecondUri, TEXT("second"));
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(Provider);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
		auto Response = Post(Server, TEXT("{\"resourceSubscriptions\":[\"unreal://test/fairness/first\",\"unreal://test/fairness/second\"]}"));
		if (!Response.IsValid() || !Dequeue(*Response).IsValid()) { return; }
		FServerAccessor::ScheduleResourceChanged(Server, FirstUri);
		FServerAccessor::ScheduleResourceChanged(Server, SecondUri);
		TSet<FString> ReceivedUris;
		for (int32 Publication = 0; Publication < 2; ++Publication)
		{
			for (int32 Change = 0; Change < 100; ++Change) { FServerAccessor::ScheduleResourceChanged(Server, FirstUri); }
			FServerAccessor::Tick(Server, 0.016f);
			const auto Notification = Dequeue(*Response);
			if (!Notification.IsValid()) { return; }
			ReceivedUris.Add(Notification->GetObjectField(TEXT("params"))->GetStringField(TEXT("uri")));
			TestTrue(TEXT("Repeated changes still produce at most one queued frame"), Response->StreamingBodyQueue->IsEmpty());
		}
		TestTrue(TEXT("The continuously changing resource is delivered"), ReceivedUris.Contains(FirstUri));
		TestTrue(TEXT("The other resource is delivered within two publication turns"), ReceivedUris.Contains(SecondUri));
		TestFalse(TEXT("Fair delivery does not read resource contents"), Provider->bReadResourceCalled);
	});

	It("accepts served resources and coalesces invalidations without reading them", [this]()
	{
		FModelContextProtocolServer Server;
		auto Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
		const FString Uri = TEXT("unreal://test/subscription-invalidation");
		Provider->AddTextResource(Uri, TEXT("snapshot"));
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(Provider);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
		auto Response = Post(Server, TEXT("{\"resourceSubscriptions\":[\"unreal://test/subscription-invalidation\",\"unreal://test/unknown\"]}"));
		if (!Response.IsValid()) { return; }
		auto Acknowledgment = Dequeue(*Response);
		if (!Acknowledgment.IsValid()) { return; }
		const auto& Accepted = Acknowledgment->GetObjectField(TEXT("params"))->GetObjectField(TEXT("notifications"))->GetArrayField(TEXT("resourceSubscriptions"));
		if (!TestEqual(TEXT("The served resource is accepted"), Accepted.Num(), 1)) { return; }
		TestEqual(TEXT("The accepted URI is preserved"), Accepted[0]->AsString(), Uri);
		TestFalse(TEXT("Admission does not read the resource"), Provider->bReadResourceCalled);
		for (int32 Index = 0; Index < 100; ++Index)
		{
			FServerAccessor::ScheduleResourceChanged(Server, Uri);
		}
		FServerAccessor::ScheduleResourceChanged(Server, TEXT("unreal://test/unknown"));
		FServerAccessor::Tick(Server, 0.016f);
		auto Change = Dequeue(*Response);
		if (!Change.IsValid()) { return; }
		TestEqual(TEXT("The resource notification names its URI"), Change->GetObjectField(TEXT("params"))->GetStringField(TEXT("uri")), Uri);
		TestEqual(TEXT("The notification uses the core resource method"), Change->GetStringField(TEXT("method")), FString(TEXT("notifications/resources/updated")));
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue(TEXT("Repeated invalidations coalesce"), Response->StreamingBodyQueue->IsEmpty());
		TestFalse(TEXT("Delivery does not read the resource"), Provider->bReadResourceCalled);
		FServerAccessor::ScheduleResourceChanged(Server, Uri);
		Module.RemoveResourceProvider(Provider);
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue(TEXT("Provider removal discards its pending publication"), Response->StreamingBodyQueue->IsEmpty());
		auto Replacement = Post(Server, TEXT("{\"resourceSubscriptions\":[\"unreal://test/subscription-invalidation\"]}"));
		if (!Replacement.IsValid()) { return; }
		auto ReplacementAcknowledgment = Dequeue(*Replacement);
		if (!ReplacementAcknowledgment.IsValid()) { return; }
		TestTrue(TEXT("An unregistered resource is omitted"), ReplacementAcknowledgment->GetObjectField(TEXT("params"))->GetObjectField(TEXT("notifications"))->GetArrayField(TEXT("resourceSubscriptions")).IsEmpty());
		auto ReadParameters = MakeShared<FJsonObject>();
		ReadParameters->SetStringField(TEXT("uri"), Uri);
		TSharedPtr<FJsonObject> ReadMessage;
		FServerAccessor::ProcessJsonRpcCall(Server, FHttpServerRequest(), MakeShared<FJsonValueNumber>(9), TEXT("resources/read"), ReadParameters, EProtocolVersion::Version2026_07_28, [this, &ReadMessage](TUniquePtr<FHttpServerResponse>&& ReadResponse)
		{
			const FString Body(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(ReadResponse->Body.GetData()), ReadResponse->Body.Num()));
			TestTrue(TEXT("Resource removal returns JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), ReadMessage));
		});
		if (!TestTrue(TEXT("Resource removal returns a response"), ReadMessage.IsValid())) { return; }
		TestEqual(TEXT("Resource removal returns the ordinary read error"), ReadMessage->GetObjectField(TEXT("error"))->GetNumberField(TEXT("code")), -32602.0);
	});

	It("keeps URI subscriptions after a provider is replaced", [this]()
	{
		FModelContextProtocolServer Server;
		const FString Uri = TEXT("unreal://test/provider-replacement");
		auto PreviousProvider = MakeShared<FMockModelContextProtocolResourceProvider>();
		auto ReplacementProvider = MakeShared<FMockModelContextProtocolResourceProvider>();
		PreviousProvider->AddTextResource(Uri, TEXT("previous"));
		ReplacementProvider->AddTextResource(Uri, TEXT("replacement"));
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(PreviousProvider);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(PreviousProvider); Module.RemoveResourceProvider(ReplacementProvider); };
		auto Stream = Post(Server, TEXT("{\"resourceSubscriptions\":[\"unreal://test/provider-replacement\"]}"));
		if (!Stream.IsValid() || !Dequeue(*Stream).IsValid()) { return; }
		FServerAccessor::ScheduleResourceChanged(Server, Uri);
		Module.RemoveResourceProvider(PreviousProvider);
		Module.AddResourceProvider(ReplacementProvider);
		FServerAccessor::Tick(Server, 0.016f);
		const auto Notification = Dequeue(*Stream);
		if (!Notification.IsValid()) { return; }
		TestEqual(TEXT("The existing subscription receives the replacement URI"), Notification->GetObjectField(TEXT("params"))->GetStringField(TEXT("uri")), Uri);
		TestFalse(TEXT("Replacement resolution does not read resource contents"), ReplacementProvider->bReadResourceCalled);
		FServerAccessor::ScheduleResourceChanged(Server, Uri);
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue(TEXT("The replacement remains subscribed"), Dequeue(*Stream).IsValid());
		FServerAccessor::ScheduleResourceChanged(Server, Uri);
		ReplacementProvider->Descriptors.Reset();
		ReplacementProvider->Resources.Reset();
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue(TEXT("A provider that no longer serves the URI does not publish"), Stream->StreamingBodyQueue->IsEmpty());
		Module.RemoveResourceProvider(ReplacementProvider);
		FServerAccessor::ScheduleResourceChanged(Server, Uri);
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue(TEXT("Removing the replacement still suppresses publication"), Stream->StreamingBodyQueue->IsEmpty());
	});

	It("keeps replacement publication stable when provider callbacks reenter Tick", [this]()
	{
		struct FReentrantProvider final : FMockModelContextProtocolResourceProvider
		{
			FModelContextProtocolServer* Server = nullptr;
			virtual bool CanReadResource(const FString&) const override
			{
				Server->ScheduleToolsListChangedBroadcast();
				FServerAccessor::MakeSubscriptionHeartbeatsDue(*Server);
				FServerAccessor::Tick(*Server, 0.016f);
				return true;
			}
		};
		FModelContextProtocolServer Server;
		auto Previous = MakeShared<FMockModelContextProtocolResourceProvider>();
		Previous->AddTextResource(TEXT("unreal://test/reentrant-replacement"), TEXT("previous"));
		auto Replacement = MakeShared<FReentrantProvider>();
		Replacement->Server = &Server;
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(Previous);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(Previous); Module.RemoveResourceProvider(Replacement); };
		auto Stream = Post(Server, TEXT("{\"toolsListChanged\":true,\"resourceSubscriptions\":[\"unreal://test/reentrant-replacement\"]}"));
		if (!Stream.IsValid() || !Dequeue(*Stream).IsValid()) { return; }
		Module.RemoveResourceProvider(Previous);
		Module.AddResourceProvider(Replacement);
		FServerAccessor::ScheduleResourceChanged(Server, TEXT("unreal://test/reentrant-replacement"));
		FServerAccessor::Tick(Server, 0.016f);
		TArray<uint8> Heartbeat;
		if (!TestTrue(TEXT("The nested tick queues a heartbeat"), Stream->StreamingBodyQueue->Dequeue(Heartbeat))) { return; }
		TestEqual(TEXT("The heartbeat precedes the resource notification"), FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Heartbeat.GetData()), Heartbeat.Num())), FString(TEXT(": keepalive\r\n\r\n")));
		auto Resource = Dequeue(*Stream);
		if (!Resource.IsValid()) { return; }
		TestEqual(TEXT("Replacement publishes after the heartbeat"), Resource->GetStringField(TEXT("method")), FString(TEXT("notifications/resources/updated")));
		FServerAccessor::Tick(Server, 0.016f);
		auto Catalog = Dequeue(*Stream);
		if (!Catalog.IsValid()) { return; }
		TestEqual(TEXT("The reentrant catalog change remains pending"), Catalog->GetStringField(TEXT("method")), FString(TEXT("notifications/tools/list_changed")));
	});

	It("returns safely when a replacement provider destroys the server during Tick", [this]()
	{
		struct FDestroyingProvider final : FMockModelContextProtocolResourceProvider
		{
			TUniquePtr<FModelContextProtocolServer>* Server = nullptr;
			virtual bool CanReadResource(const FString&) const override { Server->Reset(); return true; }
		};
		auto Server = MakeUnique<FModelContextProtocolServer>();
		auto Previous = MakeShared<FMockModelContextProtocolResourceProvider>();
		Previous->AddTextResource(TEXT("unreal://test/destroy-during-tick"), TEXT("previous"));
		auto Replacement = MakeShared<FDestroyingProvider>();
		Replacement->Server = &Server;
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(Previous);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(Previous); Module.RemoveResourceProvider(Replacement); };
		auto Stream = Post(*Server, TEXT("{\"resourceSubscriptions\":[\"unreal://test/destroy-during-tick\"]}"));
		if (!Stream.IsValid() || !Dequeue(*Stream).IsValid()) { return; }
		Module.RemoveResourceProvider(Previous);
		Module.AddResourceProvider(Replacement);
		FServerAccessor::ScheduleResourceChanged(*Server, TEXT("unreal://test/destroy-during-tick"));
		FServerAccessor::Tick(*Server, 0.016f);
		TestFalse(TEXT("The replacement callback destroys the server"), Server.IsValid());
		TestTrue(TEXT("Destruction completes the observer"), Stream->StreamingBodyComplete->Load());
	});

	It("matches resource URI paths and pending changes with exact case", [this]()
	{
		FModelContextProtocolServer Server;
		auto Upper = MakeShared<FMockModelContextProtocolResourceProvider>();
		auto Lower = MakeShared<FMockModelContextProtocolResourceProvider>();
		Upper->AddTextResource(TEXT("https://example.com/A"), TEXT("upper"));
		Lower->AddTextResource(TEXT("https://example.com/a"), TEXT("lower"));
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(Upper);
		Module.AddResourceProvider(Lower);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(Upper); Module.RemoveResourceProvider(Lower); };
		auto UpperStream = Post(Server, TEXT("{\"resourceSubscriptions\":[\"https://example.com/A\"]}"));
		auto BothStream = Post(Server, TEXT("{\"resourceSubscriptions\":[\"https://example.com/A\",\"https://example.com/a\"]}"));
		if (!UpperStream.IsValid() || !BothStream.IsValid() || !Dequeue(*UpperStream).IsValid()) { return; }
		const auto Acknowledgment = Dequeue(*BothStream);
		if (!Acknowledgment.IsValid()) { return; }
		TestEqual(TEXT("Case-distinct resources are both accepted"), Acknowledgment->GetObjectField(TEXT("params"))->GetObjectField(TEXT("notifications"))->GetArrayField(TEXT("resourceSubscriptions")).Num(), 2);
		FServerAccessor::ScheduleResourceChanged(Server, TEXT("https://example.com/a"));
		FServerAccessor::Tick(Server, 0.016f);
		TestTrue(TEXT("A different URI path does not notify the upper-only observer"), UpperStream->StreamingBodyQueue->IsEmpty());
		const auto LowerChange = Dequeue(*BothStream);
		if (!LowerChange.IsValid()) { return; }
		TestTrue(TEXT("The changed URI retains its case"), LowerChange->GetObjectField(TEXT("params"))->GetStringField(TEXT("uri")).Equals(TEXT("https://example.com/a"), ESearchCase::CaseSensitive));
		FServerAccessor::ScheduleResourceChanged(Server, TEXT("https://example.com/A"));
		FServerAccessor::ScheduleResourceChanged(Server, TEXT("https://example.com/a"));
		FServerAccessor::Tick(Server, 0.016f);
		const auto First = Dequeue(*BothStream);
		if (!First.IsValid()) { return; }
		FServerAccessor::Tick(Server, 0.016f);
		const auto Second = Dequeue(*BothStream);
		if (!Second.IsValid()) { return; }
		TestFalse(TEXT("Case-distinct pending changes are not coalesced"), First->GetObjectField(TEXT("params"))->GetStringField(TEXT("uri")).Equals(Second->GetObjectField(TEXT("params"))->GetStringField(TEXT("uri")), ESearchCase::CaseSensitive));
	});

	It("sends a final response after a queued complete notification", [this]()
	{
		FModelContextProtocolServer Server;
		auto Stream = Post(Server, TEXT("{\"toolsListChanged\":true}"));
		if (!Stream.IsValid() || !Dequeue(*Stream).IsValid()) { return; }
		Server.ScheduleToolsListChangedBroadcast();
		FServerAccessor::Tick(Server, 0.016f);
		Server.Stop();
		const auto Change = Dequeue(*Stream);
		const auto Final = Dequeue(*Stream);
		if (!Change.IsValid() || !Final.IsValid()) { return; }
		TestEqual(TEXT("The complete notification precedes closure"), Change->GetStringField(TEXT("method")), FString(TEXT("notifications/tools/list_changed")));
		TestTrue(TEXT("Closure sends a final JSON-RPC response"), Final->HasField(TEXT("result")));
	});

	It("binds each provider once and removes its forwarding binding", [this]()
	{
		auto Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
		auto& Module = IModelContextProtocolModule::GetChecked();
		TestFalse(TEXT("A new provider has no forwarding binding"), Provider->OnResourceChanged().IsBound());
		Module.AddResourceProvider(Provider);
		Module.AddResourceProvider(Provider);
		TestTrue(TEXT("Registration binds resource forwarding"), Provider->OnResourceChanged().IsBound());
		Module.RemoveResourceProvider(Provider);
		TestFalse(TEXT("One removal clears the forwarding binding"), Provider->OnResourceChanged().IsBound());
		Module.RemoveResourceProvider(Provider);
		Provider->OnResourceChanged().Broadcast(TEXT("unreal://test/removed"));
	});

	It("rejects listen admission safely when a provider stops the server", [this]()
	{
		FModelContextProtocolServer Server;
		struct FStoppingProvider final : FMockModelContextProtocolResourceProvider
		{
			FModelContextProtocolServer* Server = nullptr;
			virtual bool CanReadResource(const FString& Uri) const override
			{
				Server->Stop();
				return true;
			}
		};
		auto Provider = MakeShared<FStoppingProvider>();
		Provider->Server = &Server;
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(Provider);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
		auto Response = Post(Server, TEXT("{\"resourceSubscriptions\":[\"unreal://test/stopping\"]}"));
		if (!Response.IsValid()) { return; }
		TestFalse(TEXT("A stopped helper opens no stream"), Response->StreamingBodyQueue.IsValid());
		TestEqual(TEXT("The stopped admission returns an error"), Response->Code, EHttpServerResponseCodes::ServiceUnavail);
	});

	It("blocks new listens and defers publication during an interactive slow task", [this]()
	{
		if (!GIsEditor || IsRunningCommandlet())
		{
			AddInfo(TEXT("Interactive slow-task admission requires an editor process"));
			return;
		}
		FModelContextProtocolServer Server;
		auto Existing = Post(Server, TEXT("{\"toolsListChanged\":true}"));
		if (!Existing.IsValid()) { return; }
		if (!Dequeue(*Existing)) { return; }
		{
			FScopedSlowTask SlowTask(1.0f);
			auto Rejected = Post(Server, TEXT("{}"));
			if (!Rejected.IsValid()) { return; }
			TestEqual(TEXT("An interactive slow task rejects a new stream"), Rejected->Code, EHttpServerResponseCodes::BadRequest);
			Server.ScheduleToolsListChangedBroadcast();
			FServerAccessor::Tick(Server, 0.016f);
			TestTrue(TEXT("An ordinary tick defers publication while blocked"), Existing->StreamingBodyQueue->IsEmpty());
		}
		FServerAccessor::Tick(Server, 0.016f);
		Dequeue(*Existing);
	});

	It("reserves stream capacity before reentrant provider admission", [this]()
	{
		struct FReentrantProvider final : FMockModelContextProtocolResourceProvider
		{
			TFunction<void()> OpenStreams;
			mutable bool bOpened = false;
			virtual bool CanReadResource(const FString& Uri) const override
			{
				if (!bOpened)
				{
					bOpened = true;
					OpenStreams();
				}
				return true;
			}
		};
		FModelContextProtocolServer Server;
		TArray<TUniquePtr<FHttpServerResponse>> NestedStreams;
		auto Provider = MakeShared<FReentrantProvider>();
		Provider->OpenStreams = [this, &Server, &NestedStreams]()
		{
			for (int32 Index = 0; Index < 32; ++Index)
			{
				NestedStreams.Add(Post(Server, TEXT("{}")));
			}
		};
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(Provider);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
		auto Outer = Post(Server, TEXT("{\"resourceSubscriptions\":[\"unreal://test/reentrant-cap\"]}"));
		if (!Outer.IsValid()) { return; }
		if (!TestEqual(TEXT("Reentrant listeners consume the remaining capacity"), NestedStreams.Num(), 32) || !TestTrue(TEXT("Both final nested responses exist"), NestedStreams[30].IsValid() && NestedStreams[31].IsValid())) { return; }
		TestTrue(TEXT("The original admission retains its reserved slot"), Outer->StreamingBodyQueue.IsValid());
		TestTrue(TEXT("The first 31 nested listeners open streams"), NestedStreams[30]->StreamingBodyQueue.IsValid());
		TestEqual(TEXT("The final nested listener cannot exceed capacity"), NestedStreams[31]->Code, EHttpServerResponseCodes::ServiceUnavail);
	});

	It("refuses oversized request IDs without retaining a stream", [this]()
	{
		FModelContextProtocolServer Server;
		const FString Id = TEXT("\"") + FString::ChrN(1025, TEXT('x')) + TEXT("\"");
		auto Rejected = Post(Server, TEXT("{}"), Id);
		if (!Rejected.IsValid()) { return; }
		TestEqual(TEXT("A valid oversized ID exceeds retention capacity"), Rejected->Code, EHttpServerResponseCodes::ServiceUnavail);
		TestFalse(TEXT("The oversized ID opens no stream"), Rejected->StreamingBodyQueue.IsValid());
		TSharedPtr<FJsonObject> Error;
		const FString Body(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Rejected->Body.GetData()), Rejected->Body.Num()));
		if (!TestTrue(TEXT("The refusal contains JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Error))) { return; }
		TestEqual(TEXT("The refusal preserves the original ID"), Error->GetStringField(TEXT("id")), FString::ChrN(1025, TEXT('x')));
		auto Accepted = Post(Server, TEXT("{}"), TEXT("\"") + FString::ChrN(1024, TEXT('x')) + TEXT("\""));
		TestTrue(TEXT("An ID at the capacity boundary opens a stream"), Accepted.IsValid() && Accepted->StreamingBodyQueue.IsValid());
	});

	It("bounds preserved numeric request ID representations", [this]()
	{
		FModelContextProtocolServer Server;
		const FString Number = TEXT("1e+") + FString::ChrN(1021, TEXT('0')) + TEXT("1");
		auto Rejected = Post(Server, TEXT("{}"), Number);
		if (!Rejected.IsValid()) { return; }
		TestEqual(TEXT("An oversized numeric ID receives a capacity error"), Rejected->Code, EHttpServerResponseCodes::ServiceUnavail);
		TestFalse(TEXT("The oversized numeric ID opens no stream"), Rejected->StreamingBodyQueue.IsValid());
		TSharedPtr<FJsonObject> Error;
		const FString Body(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Rejected->Body.GetData()), Rejected->Body.Num()));
		if (!TestTrue(TEXT("The numeric refusal contains JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Error, FJsonSerializer::EFlags::StoreNumbersAsStrings))) { return; }
		const auto Id = Error->TryGetField(TEXT("id"));
		TestTrue(TEXT("The refusal preserves the numeric ID representation"), Id && Id->AsString() == Number);
		auto Accepted = Post(Server, TEXT("{}"), TEXT("1e+") + FString::ChrN(1020, TEXT('0')) + TEXT("1"));
		TestTrue(TEXT("The numeric boundary ID opens a stream"), Accepted.IsValid() && Accepted->StreamingBodyQueue.IsValid());
	});

	It("does not call a provider removed by an earlier admission callback", [this]()
	{
		struct FAdmissionProvider final : FMockModelContextProtocolResourceProvider
		{
			TFunction<void()> DuringAdmission;
			mutable int32 Calls = 0;
			virtual bool CanReadResource(const FString&) const override { ++Calls; if (DuringAdmission) { DuringAdmission(); } return false; }
		};
		auto First = MakeShared<FAdmissionProvider>();
		auto Removed = MakeShared<FAdmissionProvider>();
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(First);
		Module.AddResourceProvider(Removed);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(First); Module.RemoveResourceProvider(Removed); };
		First->DuringAdmission = [&Module, Removed]() { Module.RemoveResourceProvider(Removed); };
		FModelContextProtocolServer Server;
		auto Stream = Post(Server, TEXT("{\"resourceSubscriptions\":[\"unreal://test/removed-admission\"]}"));
		TestTrue(TEXT("The first provider runs during admission"), First->Calls > 0);
		TestEqual(TEXT("The removed provider is never called"), Removed->Calls, 0);
		TestTrue(TEXT("Admission still opens a stream"), Stream.IsValid() && Stream->StreamingBodyQueue.IsValid());
	});

	It("omits a URI when a later admission callback removes its provider", [this]()
	{
		struct FAdmissionProvider final : FMockModelContextProtocolResourceProvider
		{
			TFunction<void()> DuringAdmission;
			bool CanReadResource(const FString& Uri) const override
			{
				const bool bCanRead = FMockModelContextProtocolResourceProvider::CanReadResource(Uri);
				if (bCanRead) { DuringAdmission(); }
				return bCanRead;
			}
		};
		const FString FirstUri = TEXT("unreal://test/admission-first");
		const FString SecondUri = TEXT("unreal://test/admission-second");
		auto First = MakeShared<FMockModelContextProtocolResourceProvider>();
		auto Second = MakeShared<FAdmissionProvider>();
		First->AddTextResource(FirstUri, TEXT("first"));
		Second->AddTextResource(SecondUri, TEXT("second"));
		auto& Module = IModelContextProtocolModule::GetChecked();
		Second->DuringAdmission = [&Module, First]() { Module.RemoveResourceProvider(First); };
		Module.AddResourceProvider(First);
		Module.AddResourceProvider(Second);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(First); Module.RemoveResourceProvider(Second); };
		FModelContextProtocolServer Server;
		auto Stream = Post(Server, TEXT("{\"resourceSubscriptions\":[\"unreal://test/admission-first\",\"unreal://test/admission-second\"]}"));
		if (!Stream.IsValid()) { return; }
		const auto Acknowledgment = Dequeue(*Stream);
		if (!Acknowledgment.IsValid()) { return; }
		const auto Params = Acknowledgment->GetObjectField(TEXT("params"));
		if (!TestTrue(TEXT("The acknowledgment includes params"), Params.IsValid())) { return; }
		const auto Accepted = Params->GetObjectField(TEXT("notifications"));
		if (!TestTrue(TEXT("The acknowledgment includes the accepted filter"), Accepted.IsValid())) { return; }
		const auto& Uris = Accepted->GetArrayField(TEXT("resourceSubscriptions"));
		if (!TestEqual(TEXT("Only the still registered provider is acknowledged"), Uris.Num(), 1)) { return; }
		TestEqual(TEXT("The acknowledgment retains the second URI"), Uris[0]->AsString(), SecondUri);
	});

	It("retains resource changes during admission and acknowledges first", [this]()
	{
		struct FAdmissionProvider final : FMockModelContextProtocolResourceProvider
		{
			TFunction<void()> DuringAdmission;
			virtual bool CanReadResource(const FString&) const override { DuringAdmission(); return true; }
		};
		FModelContextProtocolServer Server;
		auto Provider = MakeShared<FAdmissionProvider>();
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(Provider);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
		Provider->DuringAdmission = [&Server]()
		{
			FServerAccessor::ScheduleResourceChanged(Server, TEXT("unreal://test/admission-first"));
			FServerAccessor::ScheduleResourceChanged(Server, TEXT("unreal://test/admission-second"));
			FServerAccessor::Tick(Server, 0.016f);
		};
		auto Stream = Post(Server, TEXT("{\"resourceSubscriptions\":[\"unreal://test/admission-first\",\"unreal://test/admission-second\"]}"));
		if (!Stream.IsValid()) { return; }
		auto Acknowledgment = Dequeue(*Stream);
		if (!Acknowledgment.IsValid()) { return; }
		TestEqual(TEXT("Acknowledgment precedes admission changes"), Acknowledgment->GetStringField(TEXT("method")), FString(TEXT("notifications/subscriptions/acknowledged")));
		for (const TCHAR* Uri : { TEXT("unreal://test/admission-first"), TEXT("unreal://test/admission-second") })
		{
			FServerAccessor::Tick(Server, 0.016f);
			auto Change = Dequeue(*Stream);
			if (!Change.IsValid()) { return; }
			TestEqual(TEXT("The admission change retains its URI"), Change->GetObjectField(TEXT("params"))->GetStringField(TEXT("uri")), FString(Uri));
		}
	});

	It("advertises the implemented capabilities under the existing modern default", [this]()
	{
		TestEqual(TEXT("The configured default stays modern"), DefaultMaximumProtocolVersion, EProtocolVersion::Version2026_07_28);
		FModelContextProtocolServer Server;
		FHttpServerRequest Request;
		Request.Headers.Add(TEXT("Mcp-Protocol-Version"), { TEXT("2026-07-28") });
		Request.Headers.Add(TEXT("Mcp-Method"), { TEXT("server/discover") });
		const FString Body = TEXT("{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"server/discover\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{}}}}");
		const FTCHARToUTF8 Encoded(*Body);
		Request.Body.Append(reinterpret_cast<const uint8*>(Encoded.Get()), Encoded.Length());
		TSharedPtr<FJsonObject> Message;
		FServerAccessor::ProcessPostRequest(Server, Request, [this, &Message](TUniquePtr<FHttpServerResponse>&& Response)
		{
			const FString Text(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response->Body.GetData()), Response->Body.Num()));
			TestTrue(TEXT("Discovery returns JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Message));
		});
		if (!Message.IsValid()) { return; }
		const auto Result = Message->GetObjectField(TEXT("result"));
		if (!TestTrue(TEXT("Discovery includes a result object"), Result.IsValid())) { return; }
		const auto Capabilities = Result->GetObjectField(TEXT("capabilities"));
		if (!TestTrue(TEXT("Discovery includes a capabilities object"), Capabilities.IsValid())) { return; }
		const auto Tools = Capabilities->GetObjectField(TEXT("tools"));
		if (!TestTrue(TEXT("Discovery includes tool capabilities"), Tools.IsValid())) { return; }
		TestTrue(TEXT("Discovery advertises tool list changes"), Tools->GetBoolField(TEXT("listChanged")));
		const auto Resources = Capabilities->GetObjectField(TEXT("resources"));
		if (!TestTrue(TEXT("Discovery includes resource capabilities"), Resources.IsValid())) { return; }
		TestTrue(TEXT("Discovery advertises resource subscriptions"), Resources->GetBoolField(TEXT("subscribe")));
		TestFalse(TEXT("Resource list changes remain unsupported"), Resources->HasField(TEXT("listChanged")));
		const auto Extensions = Capabilities->GetObjectField(TEXT("extensions"));
		if (!TestTrue(TEXT("Discovery includes extensions"), Extensions.IsValid())) { return; }
		TestTrue(TEXT("Discovery advertises the completed Tasks implementation"), Extensions->HasTypedField<EJson::Object>(TEXT("io.modelcontextprotocol/tasks")));
	});
	It("forwards provider changes across server restart and safe worker hops", [this]()
	{
		FModelContextProtocolServer Server;
		auto& Module = IModelContextProtocolModule::GetChecked();
		auto Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
		const FString Uri = TEXT("unreal://test/provider-lifecycle");
		uint32 TestPort = 0;
		Provider->AddTextResource(Uri, TEXT("provider lifecycle"));
		Module.AddResourceProvider(Provider);
		ON_SCOPE_EXIT
		{
			Module.RemoveResourceProvider(Provider);
			Server.Stop();
			if (TestPort != 0) { FHttpServerModule::Get().StopListener(TestPort); }
		};
		AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, 2);
		for (int32 Run = 0; Run < 2; ++Run)
		{
			if (Run == 0) { TestPort = Tests::StartOnAvailablePort(Server, TEXT("/mcp-provider-lifecycle")); }
			else { Server.Start(TestPort, TEXT("/mcp-provider-lifecycle")); }
			if (!TestTrue(TEXT("The test server starts"), Server.IsRunning())) { return; }
			auto Stream = Post(Server, TEXT("{\"resourceSubscriptions\":[\"unreal://test/provider-lifecycle\"]}"));
			if (!Stream.IsValid()) { return; }
			const auto Acknowledgment = Dequeue(*Stream);
			if (!Acknowledgment.IsValid()) { return; }
			TestEqual(TEXT("A provider registered before startup is accepted"), Acknowledgment->GetObjectField(TEXT("params"))->GetObjectField(TEXT("notifications"))->GetArrayField(TEXT("resourceSubscriptions")).Num(), 1);
			for (int32 Change = 0; Change < 10; ++Change) { Provider->OnResourceChanged().Broadcast(Uri); }
			FServerAccessor::Tick(Server, 0.016f);
			const auto Changed = Dequeue(*Stream);
			if (!Changed.IsValid()) { return; }
			TestEqual(TEXT("Provider changes reach the current server"), Changed->GetStringField(TEXT("method")), FString(TEXT("notifications/resources/updated")));
			FServerAccessor::Tick(Server, 0.016f);
			TestTrue(TEXT("Repeated provider changes coalesce after each startup"), Stream->StreamingBodyQueue->IsEmpty());
			const TWeakPtr<FMockModelContextProtocolResourceProvider> WeakProvider = Provider;
			auto Posted = Async(EAsyncExecution::ThreadPool, [WeakProvider, Uri]()
			{
				AsyncTask(ENamedThreads::GameThread, [WeakProvider, Uri]()
				{
					if (const auto Current = WeakProvider.Pin()) { Current->OnResourceChanged().Broadcast(Uri); }
				});
			});
			Posted.Wait();
			if (Run == 0)
			{
				FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
				FServerAccessor::Tick(Server, 0.016f);
				const auto WorkerChange = Dequeue(*Stream);
				if (WorkerChange.IsValid()) { TestEqual(TEXT("The worker hop delivers the resource URI"), WorkerChange->GetObjectField(TEXT("params"))->GetStringField(TEXT("uri")), Uri); }
			}
			else
			{
				Module.RemoveResourceProvider(Provider);
				TestFalse(TEXT("Removal detaches forwarding before the posted hop"), Provider->OnResourceChanged().IsBound());
				FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
				FServerAccessor::Tick(Server, 0.016f);
				TestTrue(TEXT("The removed provider emits no stale server event"), Stream->StreamingBodyQueue->IsEmpty());
			}
			Server.Stop();
			TestTrue(TEXT("Stop completes old observer ownership"), Stream->StreamingBodyComplete->Load(EMemoryOrder::Relaxed));
		}
		Provider->OnResourceChanged().Broadcast(Uri);
	});
	It("reports active streams pending identifiers and the bounded queue", [this]()
	{
		FModelContextProtocolServer Server;
		int32 ActiveStreams = -1;
		int32 PendingIdentifiers = -1;
		int32 QueuedChunks = -1;
		TSharedPtr<FHttpConnectionLiveness> Liveness = MakeShared<FHttpConnectionLiveness>();
		auto Response = Post(Server, TEXT("{\"toolsListChanged\":true}"), TEXT("7"), TWeakPtr<const FHttpConnectionLiveness>(Liveness));
		if (!Response.IsValid()) { return; }
		Server.ScheduleToolsListChangedBroadcast();
		FServerAccessor::Tick(Server, 0.016f);
		FServerAccessor::GetSubscriptionCounts(Server, ActiveStreams, PendingIdentifiers, QueuedChunks);
		TestEqual(TEXT("One stream is active"), ActiveStreams, 1);
		TestEqual(TEXT("The catalog identifier waits behind acknowledgment"), PendingIdentifiers, 1);
		TestEqual(TEXT("The acknowledgment owns one queued chunk"), QueuedChunks, 1);
		Dequeue(*Response);
		FServerAccessor::Tick(Server, 0.016f);
		FServerAccessor::GetSubscriptionCounts(Server, ActiveStreams, PendingIdentifiers, QueuedChunks);
		TestEqual(TEXT("Publication consumes the pending identifier"), PendingIdentifiers, 0);
		TestEqual(TEXT("Publication retains one queued chunk"), QueuedChunks, 1);
		Dequeue(*Response);
		FServerAccessor::GetSubscriptionCounts(Server, ActiveStreams, PendingIdentifiers, QueuedChunks);
		TestEqual(TEXT("The reader releases the queued chunk"), QueuedChunks, 0);
		for (int32 Reconnection = 0; Reconnection < 32; ++Reconnection)
		{
			Liveness.Reset();
			FServerAccessor::Tick(Server, 0.016f);
			FServerAccessor::GetSubscriptionCounts(Server, ActiveStreams, PendingIdentifiers, QueuedChunks);
			TestEqual(TEXT("Disconnect releases the active stream"), ActiveStreams, 0);
			TestEqual(TEXT("Disconnect releases pending identifiers"), PendingIdentifiers, 0);
			TestEqual(TEXT("Disconnect releases server queue ownership"), QueuedChunks, 0);
			Liveness = MakeShared<FHttpConnectionLiveness>();
			Response = Post(Server, TEXT("{\"toolsListChanged\":true}"), TEXT("7"), TWeakPtr<const FHttpConnectionLiveness>(Liveness));
			if (!Response.IsValid() || !Dequeue(*Response).IsValid()) { return; }
			for (int32 Publication = 0; Publication < 1000; ++Publication) { Server.ScheduleToolsListChangedBroadcast(); }
			FServerAccessor::Tick(Server, 0.016f);
			FServerAccessor::GetSubscriptionCounts(Server, ActiveStreams, PendingIdentifiers, QueuedChunks);
			TestEqual(TEXT("Reconnect retains one active stream"), ActiveStreams, 1);
			TestEqual(TEXT("Reconnect coalesces pending identifiers"), PendingIdentifiers, 0);
			TestEqual(TEXT("Reconnect retains one queued publication"), QueuedChunks, 1);
			if (!Dequeue(*Response).IsValid()) { return; }
		}
		Server.Stop();
		FServerAccessor::GetSubscriptionCounts(Server, ActiveStreams, PendingIdentifiers, QueuedChunks);
		TestEqual(TEXT("Stop removes all active streams"), ActiveStreams, 0);
		TestEqual(TEXT("Stop removes pending identifiers"), PendingIdentifiers, 0);
		TestEqual(TEXT("Stop detaches queued chunks from server accounting"), QueuedChunks, 0);
	});
}

#endif
