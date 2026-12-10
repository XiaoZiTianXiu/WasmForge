// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolServerAccessor.h"
#include "ModelContextProtocolSettings.h"
#include "ModelContextProtocolTestUtilities.h"
#include "ModelContextProtocolUtils.h"
#include "IModelContextProtocolModule.h"
#include "Mocks/MockModelContextProtocolTool.h"
#include "Mocks/MockModelContextProtocolResourceProvider.h"
#include "Async/Async.h"
#include "Async/TaskGraphInterfaces.h"
#include "Containers/StringView.h"
#include "Dom/JsonObject.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "HttpPath.h"
#include "HttpServerModule.h"
#include "IHttpRouter.h"
#include "SocketSubsystem.h"
#include "Sockets.h"
#include "IPAddress.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/ScopedSlowTask.h"
#include "Misc/ScopeExit.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/Archive.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	struct FTaskTestTool final : FMockModelContextProtocolTool
	{
		TFunction<void()> OnReadInputSchema;

		TSharedPtr<FJsonObject> GetInputJsonSchema() const override
		{
			if (OnReadInputSchema) { OnReadInputSchema(); }
			return FMockModelContextProtocolTool::GetInputJsonSchema();
		}
	};
}

BEGIN_DEFINE_SPEC(FModelContextProtocolTasksTests, "AIAssistant.ModelContextProtocol.Tasks", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	TUniquePtr<FModelContextProtocolServer> Server;
	TSharedPtr<FTaskTestTool> Tool;
	UE::ModelContextProtocol::EProtocolVersion PreviousMaximum;
	FDateTime Now;
	int32 InitialInvocations = 0;
	int32 Executions = 0;
	int32 Cancellations = 0;
	TFunction<void(const TSharedPtr<FJsonObject>&)> OnResponse;
	TFunction<void(const FHttpServerResponse&)> OnTransportResponse;
	TSharedPtr<FJsonObject> Call(const FString& Method, const TSharedPtr<FJsonObject>& Params = nullptr, bool bTasks = true, const TSharedPtr<FJsonValue>& Id = nullptr, const TMap<FString, TArray<FString>>& HeaderOverrides = {});
	TSharedPtr<FJsonObject> Create(bool bTasks = true, const TSharedPtr<FJsonValue>& Id = nullptr);
	TSharedPtr<FJsonObject> Get(const FString& TaskId, bool bTasks = true);
	TSharedPtr<FJsonObject> Cancel(const FString& TaskId);
	TUniquePtr<FHttpServerResponse> Listen(const TArray<FString>& TaskIds, TOptional<TWeakPtr<const FHttpConnectionLiveness>> Liveness = {}, bool bCompetingNotifications = false, EHttpServerResponseCodes ExpectedCode = EHttpServerResponseCodes::Ok);
	TSharedPtr<FJsonObject> Dequeue(FHttpServerResponse& Response);
	TSharedPtr<FJsonObject> GetReplyObject(const TSharedPtr<FJsonObject>& Reply, const TCHAR* FieldName);
	TSharedPtr<FJsonObject> GetReplyContent(const TSharedPtr<FJsonObject>& Result);
	static bool HasReplyField(const TSharedPtr<FJsonObject>& Reply, const TCHAR* FieldName);
END_DEFINE_SPEC(FModelContextProtocolTasksTests)

TSharedPtr<FJsonObject> FModelContextProtocolTasksTests::Call(const FString& Method, const TSharedPtr<FJsonObject>& Params, bool bTasks, const TSharedPtr<FJsonValue>& Id, const TMap<FString, TArray<FString>>& HeaderOverrides)
{
	auto Parameters = MakeShared<FJsonObject>();
	if (Params.IsValid()) { Parameters->Values = Params->Values; }
	auto Metadata = MakeShared<FJsonObject>();
	Metadata->SetStringField(TEXT("io.modelcontextprotocol/protocolVersion"), TEXT("2026-07-28"));
	auto Capabilities = MakeShared<FJsonObject>();
	if (bTasks)
	{
		auto Extensions = MakeShared<FJsonObject>();
		Extensions->SetObjectField(TEXT("io.modelcontextprotocol/tasks"), MakeShared<FJsonObject>());
		Capabilities->SetObjectField(TEXT("extensions"), Extensions);
	}
	Metadata->SetObjectField(TEXT("io.modelcontextprotocol/clientCapabilities"), Capabilities);
	Parameters->SetObjectField(TEXT("_meta"), Metadata);
	auto Body = MakeShared<FJsonObject>();
	Body->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
	Body->SetField(TEXT("id"), Id.IsValid() ? Id : MakeShared<FJsonValueNumber>(1));
	Body->SetStringField(TEXT("method"), Method);
	Body->SetObjectField(TEXT("params"), Parameters);
	FString Serialized;
	FJsonSerializer::Serialize(Body, TJsonWriterFactory<>::Create(&Serialized));
	const FTCHARToUTF8 Encoded(*Serialized);
	FHttpServerRequest Request;
	Request.Body.Append(reinterpret_cast<const uint8*>(Encoded.Get()), Encoded.Length());
	Request.Headers.Add(TEXT("Mcp-Protocol-Version"), { TEXT("2026-07-28") });
	Request.Headers.Add(TEXT("Mcp-Method"), { Method });
	if (Method == TEXT("tools/call")) { Request.Headers.Add(TEXT("Mcp-Name"), { Tool->Name }); }
	if (Method.StartsWith(TEXT("tasks/"), ESearchCase::CaseSensitive)) { Request.Headers.Add(TEXT("Mcp-Name"), { Parameters->GetStringField(TEXT("taskId")) }); }
	for (const auto& Header : HeaderOverrides)
	{
		Request.Headers.Add(Header.Key, Header.Value);
	}
	TSharedPtr<FJsonObject> Message;
	int32 Writes = 0;
	const auto DispatchToken = MakeShared<bool>(true);
	UE::ModelContextProtocol::FServerAccessor::ProcessPostRequest(*Server, Request, [&, WeakDispatchToken = TWeakPtr<bool>(DispatchToken)](TUniquePtr<FHttpServerResponse>&& Response)
	{
		if (!WeakDispatchToken.IsValid()) { return; }
		++Writes;
		if (!TestTrue(TEXT("The state request has a response"), Response.IsValid())) { return; }
		if (const auto Callback = OnTransportResponse) { OnTransportResponse = nullptr; Callback(*Response); }
		if (Response->BodyStream.IsValid())
		{
			const int64 RemainingBytes = Response->BodyStream->TotalSize() - Response->BodyStream->Tell();
			if (!TestTrue(TEXT("The archive body has a valid bounded length"), RemainingBytes >= 0 && RemainingBytes <= MAX_int32)) { return; }
			Response->Body.SetNumUninitialized(static_cast<int32>(RemainingBytes));
			Response->BodyStream->Serialize(Response->Body.GetData(), RemainingBytes);
			if (!TestFalse(TEXT("The archive body can be read"), Response->BodyStream->IsError())) { return; }
		}
		const FString Text(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response->Body.GetData()), Response->Body.Num()));
		TestTrue(TEXT("The response is JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Message));
		if (const auto Callback = OnResponse)
		{
			OnResponse = nullptr;
			Callback(Message);
		}
	});
	TestEqual(TEXT("A state request has one response"), Writes, 1);
	return Message;
}

TSharedPtr<FJsonObject> FModelContextProtocolTasksTests::Create(bool bTasks, const TSharedPtr<FJsonValue>& Id)
{
	auto Params = MakeShared<FJsonObject>();
	Params->SetStringField(TEXT("name"), Tool->Name);
	Params->SetObjectField(TEXT("arguments"), MakeShared<FJsonObject>());
	return Call(TEXT("tools/call"), Params, bTasks, Id);
}

TSharedPtr<FJsonObject> FModelContextProtocolTasksTests::Get(const FString& TaskId, bool bTasks)
{
	auto Params = MakeShared<FJsonObject>();
	Params->SetStringField(TEXT("taskId"), TaskId);
	return Call(TEXT("tasks/get"), Params, bTasks);
}

TSharedPtr<FJsonObject> FModelContextProtocolTasksTests::Cancel(const FString& TaskId)
{
	auto Params = MakeShared<FJsonObject>();
	Params->SetStringField(TEXT("taskId"), TaskId);
	return Call(TEXT("tasks/cancel"), Params);
}

TUniquePtr<FHttpServerResponse> FModelContextProtocolTasksTests::Listen(const TArray<FString>& TaskIds, TOptional<TWeakPtr<const FHttpConnectionLiveness>> Liveness, bool bCompetingNotifications, EHttpServerResponseCodes ExpectedCode)
{
	auto Notifications = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Ids;
	for (const auto& TaskId : TaskIds) { Ids.Add(MakeShared<FJsonValueString>(TaskId)); }
	Notifications->SetArrayField(TEXT("taskIds"), Ids);
	if (bCompetingNotifications)
	{
		Notifications->SetBoolField(TEXT("toolsListChanged"), true);
		Notifications->SetArrayField(TEXT("resourceSubscriptions"), { MakeShared<FJsonValueString>(TEXT("unreal://test/task-fairness")) });
	}
	FString Filter;
	FJsonSerializer::Serialize(Notifications, TJsonWriterFactory<>::Create(&Filter));
	const FString Body = FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":\"task-observer\",\"method\":\"subscriptions/listen\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{\"extensions\":{\"io.modelcontextprotocol/tasks\":{}}}},\"notifications\":%s}}"), *Filter);
	FHttpServerRequest Request;
	Request.Headers.Add(TEXT("Mcp-Protocol-Version"), { TEXT("2026-07-28") });
	Request.Headers.Add(TEXT("Mcp-Method"), { TEXT("subscriptions/listen") });
	Request.ConnectionLiveness = Liveness;
	const FTCHARToUTF8 Encoded(*Body);
	Request.Body.Append(reinterpret_cast<const uint8*>(Encoded.Get()), Encoded.Length());
	TUniquePtr<FHttpServerResponse> Response;
	UE::ModelContextProtocol::FServerAccessor::ProcessPostRequest(*Server, Request, [&Response](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); });
	if (!TestTrue(TEXT("The task observer receives the expected response"), Response.IsValid() && Response->Code == ExpectedCode)) { return nullptr; }
	if (ExpectedCode == EHttpServerResponseCodes::Ok && !TestTrue(TEXT("The task observer opens a complete streaming response"), Response->StreamingBodyQueue.IsValid() && Response->StreamingBodyComplete.IsValid())) { return nullptr; }
	return Response;
}

TSharedPtr<FJsonObject> FModelContextProtocolTasksTests::Dequeue(FHttpServerResponse& Response)
{
	TArray<uint8> Frame;
	if (!Response.StreamingBodyQueue.IsValid() || !Response.StreamingBodyQueue->Dequeue(Frame))
	{
		AddError(TEXT("Expected one queued task subscription frame"));
		return nullptr;
	}
	static constexpr uint8 Terminator[] = { '\r', '\n', '\r', '\n' };
	for (int32 ChunkIndex = 0; Frame.Num() < UE_ARRAY_COUNT(Terminator) || FMemory::Memcmp(Frame.GetData() + Frame.Num() - UE_ARRAY_COUNT(Terminator), Terminator, sizeof(Terminator)) != 0; ++ChunkIndex)
	{
		TArray<uint8> Chunk;
		UE::ModelContextProtocol::FServerAccessor::Tick(*Server, 0.016f);
		if (ChunkIndex >= 512 || !Response.StreamingBodyQueue->Dequeue(Chunk))
		{
			AddError(TEXT("The task notification ends before its chunk limit"));
			return nullptr;
		}
		Frame.Append(Chunk);
	}
	FString Text(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Frame.GetData()), Frame.Num()));
	TestTrue(TEXT("The response uses an SSE message event"), Text.RemoveFromStart(TEXT("event: message\r\ndata: ")));
	TestTrue(TEXT("The SSE message has a terminator"), Text.RemoveFromEnd(TEXT("\r\n\r\n")));
	TestFalse(TEXT("The JSON payload fits on one SSE data line"), Text.Contains(TEXT("\r")) || Text.Contains(TEXT("\n")));
	TSharedPtr<FJsonObject> Message;
	TestTrue(TEXT("The SSE frame is JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Message));
	return Message;
}

TSharedPtr<FJsonObject> FModelContextProtocolTasksTests::GetReplyObject(const TSharedPtr<FJsonObject>& Reply, const TCHAR* FieldName)
{
	const TSharedPtr<FJsonObject>* Object = nullptr;
	if (!Reply || !Reply->TryGetObjectField(FieldName, Object) || !Object->IsValid())
	{
		AddError(FString::Printf(TEXT("The reply must contain a %s object"), FieldName));
		return MakeShared<FJsonObject>();
	}
	return *Object;
}

TSharedPtr<FJsonObject> FModelContextProtocolTasksTests::GetReplyContent(const TSharedPtr<FJsonObject>& Result)
{
	const TArray<TSharedPtr<FJsonValue>>* Content = nullptr;
	const TSharedPtr<FJsonObject>* Object = nullptr;
	if (!Result || !Result->TryGetArrayField(TEXT("content"), Content) || Content->IsEmpty() || !(*Content)[0] || !(*Content)[0]->TryGetObject(Object) || !Object->IsValid())
	{
		AddError(TEXT("The result must contain a content object"));
		return MakeShared<FJsonObject>();
	}
	return *Object;
}

bool FModelContextProtocolTasksTests::HasReplyField(const TSharedPtr<FJsonObject>& Reply, const TCHAR* FieldName)
{
	return Reply && Reply->HasField(FieldName);
}

void FModelContextProtocolTasksTests::Define()
{
	using namespace UE::ModelContextProtocol;
	BeforeEach([this]()
	{
		PreviousMaximum = GetDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion;
		GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion = DefaultMaximumProtocolVersion;
		InitialInvocations = FServerAccessor::GetUnfinishedToolInvocationCount();
		Executions = 0;
		Cancellations = 0;
		OnResponse = nullptr;
		OnTransportResponse = nullptr;
		Now = FDateTime(2026, 11, 3, 0, 0, 0);
		Server = MakeUnique<FModelContextProtocolServer>();
		Tool = MakeShared<FTaskTestTool>();
		Tool->Name = TEXT("tasks_test_tool");
		Tool->RunFunction = [this](const auto&) { ++Executions; return MakeTextResult(TEXT("retained result")); };
		Tool->CancelFunction = [this](const auto&) { ++Cancellations; };
		IModelContextProtocolModule::GetChecked().AddTool(Tool.ToSharedRef());
		FServerAccessor::SetTaskClock(*Server, [this]() { return Now; });
	});
	AfterEach([this]()
	{
		OnResponse = nullptr;
		OnTransportResponse = nullptr;
		Server.Reset();
		Tool->CompleteAllDeferred();
		IModelContextProtocolModule::GetChecked().RemoveTool(Tool.ToSharedRef());
		Tool.Reset();
		GetMutableDefault<UModelContextProtocolSettings>()->MaximumProtocolVersion = PreviousMaximum;
		TestEqual(TEXT("All callback-owned invocations drain"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations);
	});

	It("rejects task admission when the tool schema getter stops the server", [this]()
	{
		Tool->OnReadInputSchema = [this]() { Server->Stop(); };
		OnTransportResponse = [this](const FHttpServerResponse& Response)
		{
			TestEqual(TEXT("Stopped server returns Service Unavailable"), Response.Code, EHttpServerResponseCodes::ServiceUnavail);
		};
		const auto Reply = Create();
		TestTrue(TEXT("The interrupted admission returns an error"), HasReplyField(Reply, TEXT("error")));
		FServerAccessor::Tick(*Server, 0.016f);
		TestFalse(TEXT("The interrupted call never starts the tool"), Tool->bRunAsyncCalled);
	});

	It("returns flat recoverable handles with the original request ID", [this]()
	{
		const TArray<TSharedPtr<FJsonValue>> RequestIds = { MakeShared<FJsonValueNumber>(17), MakeShared<FJsonValueString>(TEXT("seventeen")) };
		for (const TSharedPtr<FJsonValue>& Id : RequestIds)
		{
			const auto Message = Create(true, Id);
			if (!Message.IsValid()) { return; }
			const auto ResponseId = Message->TryGetField(TEXT("id"));
			TestTrue(TEXT("The response preserves the original ID"), ResponseId && ResponseId->Type == Id->Type && (Id->Type == EJson::Number ? ResponseId->AsNumber() == Id->AsNumber() : ResponseId->AsString().Equals(Id->AsString(), ESearchCase::CaseSensitive)));
			const auto Handle = GetReplyObject(Message, TEXT("result"));
			TestEqual(TEXT("The result is a task handle"), Handle->GetStringField(TEXT("resultType")), FString(TEXT("task")));
			TestEqual(TEXT("The new task is working"), Handle->GetStringField(TEXT("status")), FString(TEXT("working")));
			const auto Ttl = Handle->TryGetField(TEXT("ttlMs"));
			TestTrue(TEXT("Working TTL is null"), Ttl && Ttl->Type == EJson::Null);
			TestEqual(TEXT("The poll interval is one second"), Handle->GetNumberField(TEXT("pollIntervalMs")), 1000.0);
			TestFalse(TEXT("Task handles have no ordinary content"), Handle->HasField(TEXT("content")));
			TestFalse(TEXT("Task handles have no cache scope"), Handle->HasField(TEXT("cacheScope")));
			TestTrue(TEXT("Task handles include serverInfo"), GetReplyObject(Handle, TEXT("_meta"))->HasField(TEXT("io.modelcontextprotocol/serverInfo")));
			TestEqual(TEXT("The tool waits for the ordinary tick"), Executions, 0);
			const FString TaskId = Handle->GetStringField(TEXT("taskId"));
			FGuid ParsedTaskId;
			TestTrue(TEXT("The task ID contains 32 lowercase hexadecimal digits"), FGuid::ParseExact(TaskId, EGuidFormats::DigitsLower, ParsedTaskId) && TaskId.Equals(ParsedTaskId.ToString(EGuidFormats::DigitsLower), ESearchCase::CaseSensitive));
			TestEqual(TEXT("The task is queryable before execution"), GetReplyObject(Get(TaskId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("working")));
			Cancel(TaskId);
		}
	});

	It("retains inline completion and preserves ordinary opt-out", [this]()
	{
		const auto Handle = GetReplyObject(Create(), TEXT("result"));
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Task = GetReplyObject(Get(Handle->GetStringField(TEXT("taskId"))), TEXT("result"));
		TestEqual(TEXT("Inline completion is retained"), Task->GetStringField(TEXT("status")), FString(TEXT("completed")));
		TestTrue(TEXT("The retained result has content"), GetReplyObject(Task, TEXT("result"))->HasField(TEXT("content")));
		const auto Ordinary = GetReplyObject(Create(false), TEXT("result"));
		TestEqual(TEXT("Opt-out returns a complete result"), Ordinary->GetStringField(TEXT("resultType")), FString(TEXT("complete")));
		TestTrue(TEXT("Opt-out has ordinary content"), Ordinary->HasField(TEXT("content")));
		TestEqual(TEXT("Each accepted call executes once"), Executions, 2);
	});

	It("makes the task queryable before the creation callback returns", [this]()
	{
		bool bQueried = false;
		OnResponse = [this, &bQueried](const auto& Message)
		{
			const FString TaskId = GetReplyObject(Message, TEXT("result"))->GetStringField(TEXT("taskId"));
			TestEqual(TEXT("Reentrant polling sees the accepted task"), GetReplyObject(Get(TaskId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("working")));
			FServerAccessor::Tick(*Server, 0.016f);
			TestEqual(TEXT("A nested response tick cannot start the tool"), Executions, 0);
			bQueried = true;
		};
		Create();
		TestTrue(TEXT("Polling ran inside the creation callback"), bQueried);
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("The next ordinary tick starts the accepted task"), Executions, 1);
	});

	It("rejects a task method with different case as an unknown method", [this]()
	{
		const auto Response = Call(TEXT("TASKS/GET"));
		TestEqual(TEXT("A different case returns MethodNotFound"), GetReplyObject(Response, TEXT("error"))->GetNumberField(TEXT("code")), -32601.0);
	});

	It("requires the extension on each task state request", [this]()
	{
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		for (const TCHAR* Method : { TEXT("tasks/get"), TEXT("tasks/update"), TEXT("tasks/cancel") })
		{
			auto Params = MakeShared<FJsonObject>();
			Params->SetStringField(TEXT("taskId"), TaskId);
			Params->SetObjectField(TEXT("inputResponses"), MakeShared<FJsonObject>());
			const auto Response = Call(Method, Params, false);
			if (!Response.IsValid()) { return; }
			const TSharedPtr<FJsonObject>* ErrorObject = nullptr;
			if (!TestTrue(TEXT("Missing capability returns an error object"), Response->TryGetObjectField(TEXT("error"), ErrorObject))) { return; }
			const auto Error = *ErrorObject;
			TestEqual(TEXT("Missing capability has its specified code"), Error->GetNumberField(TEXT("code")), -32021.0);
			TestTrue(TEXT("The error names the required extension"), GetReplyObject(GetReplyObject(GetReplyObject(Error, TEXT("data")), TEXT("requiredCapabilities")), TEXT("extensions"))->HasField(TEXT("io.modelcontextprotocol/tasks")));
		}
		TestEqual(TEXT("Rejected cancellation does not cancel the task"), GetReplyObject(Get(TaskId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("working")));
	});

	It("requires the extension for task subscription filters", [this]()
	{
		auto Notifications = MakeShared<FJsonObject>();
		Notifications->SetArrayField(TEXT("taskIds"), {});
		auto Params = MakeShared<FJsonObject>();
		Params->SetObjectField(TEXT("notifications"), Notifications);
		const auto Response = Call(TEXT("subscriptions/listen"), Params, false);
		const TSharedPtr<FJsonObject>* Error = nullptr;
		if (!Response.IsValid() || !Response->TryGetObjectField(TEXT("error"), Error) || !Error || !Error->IsValid()) { AddError(TEXT("The server did not return a capability error")); return; }
		TestEqual(TEXT("An empty task filter still requires Tasks support"), (*Error)->GetNumberField(TEXT("code")), -32021.0);
	});

	It("validates the update map and ignores responses for unknown keys", [this]()
	{
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		auto Params = MakeShared<FJsonObject>();
		Params->SetStringField(TEXT("taskId"), TaskId);
		auto Inputs = MakeShared<FJsonObject>();
		auto Response = MakeShared<FJsonObject>();
		Response->SetStringField(TEXT("action"), TEXT("accept"));
		Inputs->SetObjectField(TEXT("unknown"), Response);
		Params->SetObjectField(TEXT("inputResponses"), Inputs);
		const auto Accepted = GetReplyObject(Call(TEXT("tasks/update"), Params), TEXT("result"));
		TestEqual(TEXT("Unknown keys receive an acknowledgment"), Accepted->GetStringField(TEXT("resultType")), FString(TEXT("complete")));
		TestEqual(TEXT("Unknown keys cannot run the tool"), Executions, 0);
		Inputs->SetStringField(TEXT("unknown"), TEXT("ignored"));
		TestEqual(TEXT("Unknown entries need no response validation"), GetReplyObject(Call(TEXT("tasks/update"), Params), TEXT("result"))->GetStringField(TEXT("resultType")), FString(TEXT("complete")));
		Params->SetArrayField(TEXT("inputResponses"), {});
		TestEqual(TEXT("Malformed update maps are rejected"), GetReplyObject(Call(TEXT("tasks/update"), Params), TEXT("error"))->GetNumberField(TEXT("code")), -32602.0);
		TestEqual(TEXT("Updates do not alter the queued task state"), GetReplyObject(Get(TaskId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("working")));
	});

	It("cancels queued work without executing or calling the tool", [this]()
	{
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		Cancel(TaskId);
		Cancel(TaskId);
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("Queued work never executes"), Executions, 0);
		TestEqual(TEXT("Queued work never calls CancelAsync"), Cancellations, 0);
		TestEqual(TEXT("Queued cancellation is terminal"), GetReplyObject(Get(TaskId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("cancelled")));
		TestEqual(TEXT("Queued cancellation releases invocation ownership"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations);
	});

	It("keeps started cancellation cooperative until the callback completes", [this]()
	{
		Tool->bDeferCompletion = true;
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		Cancel(TaskId);
		Cancel(TaskId);
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("Started work receives one cancellation"), Cancellations, 1);
		TestEqual(TEXT("Cancellation does not invent termination"), GetReplyObject(Get(TaskId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("working")));
		TestEqual(TEXT("Started cancellation keeps invocation ownership"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations + 1);
		Tool->CompleteDeferredByOrder(0);
		TestEqual(TEXT("A returned tool result completes the task"), GetReplyObject(Get(TaskId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("completed")));
	});

	It("matches millisecond wire timestamps to terminal expiry", [this]()
	{
		Tool->bDeferCompletion = true;
		Now += FTimespan::FromMilliseconds(123);
		const auto Handle = GetReplyObject(Create(), TEXT("result"));
		const FString TaskId = Handle->GetStringField(TEXT("taskId"));
		TestEqual(TEXT("Creation preserves milliseconds"), Handle->GetStringField(TEXT("createdAt")), FString(TEXT("2026-11-03T00:00:00.123Z")));
		FServerAccessor::Tick(*Server, 0.016f);
		auto Stream = Listen({ TaskId });
		if (!Stream.IsValid()) { return; }
		FServerAccessor::Tick(*Server, 0.016f);
		if (!Dequeue(*Stream).IsValid()) { return; }
		Now += FTimespan::FromMilliseconds(4567);
		Tool->CompleteDeferredByOrder(0);
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Message = Dequeue(*Stream);
		if (!Message.IsValid()) { return; }
		const auto Notification = GetReplyObject(Message, TEXT("params"));
		const auto Completed = GetReplyObject(Get(TaskId), TEXT("result"));
		TestEqual(TEXT("Completion preserves milliseconds"), Completed->GetStringField(TEXT("lastUpdatedAt")), FString(TEXT("2026-11-03T00:00:04.690Z")));
		TestEqual(TEXT("Terminal TTL includes elapsed milliseconds"), Completed->GetNumberField(TEXT("ttlMs")), 3604567.0);
		TestEqual(TEXT("Notification creation time matches polling"), Notification->GetStringField(TEXT("createdAt")), Completed->GetStringField(TEXT("createdAt")));
		TestEqual(TEXT("Notification completion time matches polling"), Notification->GetStringField(TEXT("lastUpdatedAt")), Completed->GetStringField(TEXT("lastUpdatedAt")));
		TestEqual(TEXT("Notification TTL matches polling"), Notification->GetNumberField(TEXT("ttlMs")), Completed->GetNumberField(TEXT("ttlMs")));
		FDateTime CreatedAt;
		if (!TestTrue(TEXT("The wire creation timestamp parses"), FDateTime::ParseIso8601(*Completed->GetStringField(TEXT("createdAt")), CreatedAt))) { return; }
		Now = CreatedAt + FTimespan::FromMilliseconds(Completed->GetNumberField(TEXT("ttlMs"))) - FTimespan::FromMilliseconds(1);
		TestTrue(TEXT("The task exists one millisecond before its wire expiry"), HasReplyField(Get(TaskId), TEXT("result")));
		Now += FTimespan::FromMilliseconds(1);
		TestEqual(TEXT("The task expires at its wire expiry"), GetReplyObject(Get(TaskId), TEXT("error"))->GetNumberField(TEXT("code")), -32602.0);
	});

	It("retains terminal results for one hour after long execution", [this]()
	{
		Tool->bDeferCompletion = true;
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		Now += FTimespan::FromHours(2);
		const auto Working = GetReplyObject(Get(TaskId), TEXT("result"));
		const auto Ttl = Working->TryGetField(TEXT("ttlMs"));
		TestTrue(TEXT("Unfinished work has no expiry"), Ttl && Ttl->Type == EJson::Null);
		Tool->CompleteDeferredByOrder(0);
		const auto Completed = GetReplyObject(Get(TaskId), TEXT("result"));
		TestEqual(TEXT("TTL includes execution and terminal retention"), Completed->GetNumberField(TEXT("ttlMs")), 10800000.0);
		Now += FTimespan::FromHours(1) - FTimespan::FromMilliseconds(1);
		TestTrue(TEXT("The record exists one millisecond before expiry"), HasReplyField(Get(TaskId), TEXT("result")));
		Now += FTimespan::FromMilliseconds(1);
		TestEqual(TEXT("The record disappears at advertised expiry"), GetReplyObject(Get(TaskId), TEXT("error"))->GetNumberField(TEXT("code")), -32602.0);
	});

	It("rejects removed and replaced tools after an interactive slow-task delay", [this]()
	{
		if (!GIsEditor || IsRunningCommandlet()) { AddInfo(TEXT("Interactive slow-task admission requires an editor process")); return; }
		AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, 1);
		const uint32 TestPort = Tests::StartOnAvailablePort(*Server, TEXT("/mcp-tasks-modal"));
		if (!TestTrue(TEXT("The modal transport listener starts"), TestPort != 0)) { return; }
		ON_SCOPE_EXIT { Server->Stop(); FHttpServerModule::Get().StopListener(TestPort); };
		auto& Module = IModelContextProtocolModule::GetChecked();
		for (bool bReplace : { false, true })
		{
			const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
			auto Stream = Listen({ TaskId });
			if (!Stream.IsValid() || !Dequeue(*Stream).IsValid()) { return; }
			auto Replacement = MakeShared<FMockModelContextProtocolTool>();
			Replacement->Name = Tool->Name;
			ON_SCOPE_EXIT
			{
				Module.RemoveTool(Replacement);
				if (!Module.FindTool(Tool->Name).IsValid()) { Module.AddTool(Tool.ToSharedRef()); }
			};
			Module.RemoveTool(Tool.ToSharedRef());
			if (bReplace) { Module.AddTool(Replacement); }
			{
				FScopedSlowTask SlowTask(1.0f);
				Server->TickDuringModalLoop(0.016f);
				FServerAccessor::Tick(*Server, 0.016f);
				TestEqual(TEXT("Blocked registration changes cannot start the accepted tool"), Executions, 0);
				TestFalse(TEXT("Blocked registration changes cannot start the replacement"), Replacement->bRunAsyncCalled);
				TestEqual(TEXT("The accepted task remains working while blocked"), GetReplyObject(Get(TaskId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("working")));
			}
			FServerAccessor::Tick(*Server, 0.016f);
			FServerAccessor::Tick(*Server, 0.016f);
			const auto Task = GetReplyObject(Get(TaskId), TEXT("result"));
			const auto Notification = Dequeue(*Stream);
			if (!Notification.IsValid()) { return; }
			TestEqual(TEXT("Registration loss produces retained failure"), Task->GetStringField(TEXT("status")), FString(TEXT("failed")));
			TestEqual(TEXT("The failure uses unknown-tool code"), GetReplyObject(Task, TEXT("error"))->GetNumberField(TEXT("code")), -32602.0);
			TestEqual(TEXT("The observer receives the retained registration failure"), GetReplyObject(Notification, TEXT("params"))->GetStringField(TEXT("status")), FString(TEXT("failed")));
			TestEqual(TEXT("Registration failure releases execution capacity"), FServerAccessor::GetUnfinishedTaskCount(*Server), 0);
			TestEqual(TEXT("The removed implementation never runs"), Executions, 0);
			TestFalse(TEXT("The replacement implementation never runs"), Replacement->bRunAsyncCalled);
		}
	});

	It("rejects a removed or replaced tool before execution", [this]()
	{
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		IModelContextProtocolModule::GetChecked().RemoveTool(Tool.ToSharedRef());
		auto Replacement = MakeShared<FMockModelContextProtocolTool>();
		Replacement->Name = Tool->Name;
		IModelContextProtocolModule::GetChecked().AddTool(Replacement);
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Task = GetReplyObject(Get(TaskId), TEXT("result"));
		TestEqual(TEXT("The accepted implementation does not run"), Executions, 0);
		TestFalse(TEXT("The replacement does not run"), Replacement->bRunAsyncCalled);
		TestEqual(TEXT("The task records a protocol failure"), Task->GetStringField(TEXT("status")), FString(TEXT("failed")));
		TestEqual(TEXT("The failure uses ordinary unknown-tool code"), GetReplyObject(Task, TEXT("error"))->GetNumberField(TEXT("code")), -32602.0);
		IModelContextProtocolModule::GetChecked().RemoveTool(Replacement);
	});

	It("falls back before execution when all eight execution slots are occupied", [this]()
	{
		const FString Text = FString::ChrN(2047, TEXT('a')) + TEXT("\U0001F600");
		const auto Result = MakeTextResult(Text);
		Tool->RunFunction = [this, Result](const auto&) { ++Executions; return Result; };
		TArray<FString> TaskIds;
		for (int32 Index = 0; Index < 8; ++Index)
		{
			TaskIds.Add(GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId")));
		}
		const auto Fallback = GetReplyObject(Create(), TEXT("result"));
		TestEqual(TEXT("Capacity fallback returns ordinary content"), Fallback->GetStringField(TEXT("resultType")), FString(TEXT("complete")));
		TestEqual(TEXT("Capacity fallback preserves text across a JSON write boundary"), GetReplyContent(Fallback)->GetStringField(TEXT("text")), Text);
		TestEqual(TEXT("Only the ordinary path executes immediately"), Executions, 1);
		uint64 ExecutionFallbacks = 0;
		uint64 RecordFallbacks = 0;
		uint64 PayloadFallbacks = 0;
		FServerAccessor::GetTaskFallbackCounts(*Server, ExecutionFallbacks, RecordFallbacks, PayloadFallbacks);
		TestEqual(TEXT("The ExecutionFallbacks counter records its own admission reason"), ExecutionFallbacks, uint64(1));
		TestEqual(TEXT("The RecordFallbacks counter records its own admission reason"), RecordFallbacks, uint64(0));
		TestEqual(TEXT("The PayloadFallbacks counter records its own admission reason"), PayloadFallbacks, uint64(0));

		for (const FString& TaskId : TaskIds) { TestTrue(TEXT("Every accepted handle stays available"), HasReplyField(Get(TaskId), TEXT("result"))); }
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("All calls execute exactly once"), Executions, 9);
	});

	It("keeps tool isError results completed", [this]()
	{
		Tool->RunFunction = [this](const auto&) { ++Executions; return MakeErrorResult(TEXT("tool failure")); };
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Task = GetReplyObject(Get(TaskId), TEXT("result"));
		TestEqual(TEXT("A tool error is still a completed call"), Task->GetStringField(TEXT("status")), FString(TEXT("completed")));
		TestTrue(TEXT("The tool error is preserved"), GetReplyObject(Task, TEXT("result"))->GetBoolField(TEXT("isError")));
		TestFalse(TEXT("A completed tool error has no protocol failure message"), Task->HasField(TEXT("statusMessage")));
	});

	It("snapshots nested result values before returning from the callback", [this]()
	{
		auto Nested = MakeShared<FJsonObject>();
		Nested->SetStringField(TEXT("value"), TEXT("original"));
		auto Result = MakeTextResult(TEXT("immutable"));
		Result.JsonObject->SetObjectField(TEXT("structuredContent"), Nested);
		TWeakPtr<FJsonObject> WeakResult = Result.JsonObject;
		Tool->RunFunction = [Result](const auto&) { return Result; };
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		Nested->SetStringField(TEXT("value"), TEXT("changed"));
		Result.JsonObject.Reset();
		Tool->RunFunction = nullptr;
		TestFalse(TEXT("The server holds no result DOM"), WeakResult.IsValid());
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const auto Retained = GetReplyObject(GetReplyObject(Get(TaskId), TEXT("result")), TEXT("result"));
			TestEqual(TEXT("Retained nested content does not change"), GetReplyObject(Retained, TEXT("structuredContent"))->GetStringField(TEXT("value")), FString(TEXT("original")));
		}
	});

	It("clears records at Stop and retains callback ownership until late completion", [this]()
	{
		Tool->bDeferCompletion = true;
		const FString StartedId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		const FString QueuedId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		Server->Stop();
		Server->Stop();
		TestEqual(TEXT("Stop cancels started work once"), Cancellations, 1);
		TestEqual(TEXT("Only started work keeps invocation ownership"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations + 1);
		TestEqual(TEXT("Only one invocation started"), Tool->DeferredCompletions.Num(), 1);
		TestTrue(TEXT("Started IDs are unavailable after Stop"), HasReplyField(Get(StartedId), TEXT("error")));
		TestTrue(TEXT("Queued IDs are unavailable after Stop"), HasReplyField(Get(QueuedId), TEXT("error")));
		Tool->CompleteDeferredByOrder(0);
		TestEqual(TEXT("Late completion releases ownership"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations);
	});

	It("snapshots worker completion before the result owner can change it", [this]()
	{
		Tool->bDeferCompletion = true;
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		if (!TestEqual(TEXT("The worker task stores one deferred completion"), Tool->DeferredCompletions.Num(), 1)) { return; }
		auto RetainedCompletion = Tool->DeferredCompletions[0].Completion;
		auto Result = MakeTextResult(TEXT("worker original"));
		Async(EAsyncExecution::ThreadPool, [&RetainedCompletion, &Result]() { RetainedCompletion(Result); }).Wait();
		Result.JsonObject->SetArrayField(TEXT("content"), { MakeShared<FJsonValueObject>(MakeTextContentObject(TEXT("worker changed"))) });
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		const auto Retained = GetReplyObject(GetReplyObject(Get(TaskId), TEXT("result")), TEXT("result"));
		TestEqual(TEXT("Worker snapshots precede callback return"), GetReplyContent(Retained)->GetStringField(TEXT("text")), FString(TEXT("worker original")));
		Async(EAsyncExecution::ThreadPool, [&RetainedCompletion]() { RetainedCompletion(MakeTextResult(TEXT("duplicate"))); }).Wait();
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		TestEqual(TEXT("Duplicate completion cannot change terminal state"), GetReplyContent(GetReplyObject(GetReplyObject(Get(TaskId), TEXT("result")), TEXT("result")))->GetStringField(TEXT("text")), FString(TEXT("worker original")));
		Async(EAsyncExecution::ThreadPool, [RetainedCompletion = MoveTemp(RetainedCompletion)]() mutable { RetainedCompletion = nullptr; }).Wait();
	});

	It("keeps a queued worker result charged after server stop", [this]()
	{
		Tool->bDeferCompletion = true;
		if (!Create().IsValid()) { return; }
		FServerAccessor::Tick(*Server, 0.016f);
		if (!TestEqual(TEXT("The worker task stores one deferred completion"), Tool->DeferredCompletions.Num(), 1)) { return; }
		const auto Completion = Tool->DeferredCompletions[0].Completion;
		Async(EAsyncExecution::ThreadPool, [&Completion]() { Completion(MakeTextResult(TEXT("queued result"))); }).Wait();
		ON_SCOPE_EXIT { FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread); };
		Server = MakeUnique<FModelContextProtocolServer>();
		Tool->bDeferCompletion = false;
		for (int32 Index = 0; Index < 7; ++Index)
		{
			const auto Created = Create();
			if (!Created || !TestTrue(TEXT("The new server can reserve remaining result capacity"), GetReplyObject(Created, TEXT("result"))->HasField(TEXT("taskId")))) { return; }
		}
		const auto Fallback = Create();
		if (!Fallback) { return; }
		TestFalse(TEXT("The queued completion keeps its reservation across stop"), GetReplyObject(Fallback, TEXT("result"))->HasField(TEXT("taskId")));
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		const auto Accepted = Create();
		TestTrue(TEXT("Discarding the queued completion restores capacity"), Accepted && GetReplyObject(Accepted, TEXT("result"))->HasField(TEXT("taskId")));
	});

	It("uses ordinary results when request IDs exceed task retention capacity", [this]()
	{
		const FString OversizedId = FString::ChrN(1025, TEXT('x'));
		const auto Ordinary = Create(true, MakeShared<FJsonValueString>(OversizedId));
		if (!Ordinary.IsValid()) { return; }
		TestEqual(TEXT("The ordinary response preserves the valid oversized ID"), Ordinary->GetStringField(TEXT("id")), OversizedId);
		TestTrue(TEXT("The fallback returns tool content"), GetReplyObject(Ordinary, TEXT("result"))->HasField(TEXT("content")));
		TestEqual(TEXT("The fallback retains no task record"), FServerAccessor::GetTaskRecordCount(*Server), 0);
		const auto Task = Create(true, MakeShared<FJsonValueString>(FString::ChrN(1024, TEXT('x'))));
		TestTrue(TEXT("The boundary ID can create a task"), Task.IsValid() && GetReplyObject(Task, TEXT("result"))->HasField(TEXT("taskId")));
	});

	It("uses ordinary results for oversized numeric ID representations", [this]()
	{
		const FString Number = TEXT("1e+") + FString::ChrN(1021, TEXT('0')) + TEXT("1");
		const auto Ordinary = Create(true, MakeShared<FJsonValueNumberString>(Number));
		if (!Ordinary.IsValid()) { return; }
		TestEqual(TEXT("The ordinary result preserves the numeric ID value"), Ordinary->GetNumberField(TEXT("id")), 10.0);
		TestTrue(TEXT("The numeric fallback returns ordinary tool content"), GetReplyObject(Ordinary, TEXT("result"))->HasField(TEXT("content")));
		TestEqual(TEXT("The numeric fallback retains no task"), FServerAccessor::GetTaskRecordCount(*Server), 0);
		const auto Accepted = Create(true, MakeShared<FJsonValueNumberString>(TEXT("1e+") + FString::ChrN(1020, TEXT('0')) + TEXT("1")));
		TestTrue(TEXT("The numeric boundary can create a task"), Accepted.IsValid() && GetReplyObject(Accepted, TEXT("result"))->HasField(TEXT("taskId")));
	});

	It("uses ordinary results when tool arguments exceed task retention capacity", [this]()
	{
		auto Arguments = MakeShared<FJsonObject>();
		Arguments->SetStringField(TEXT("data"), FString::ChrN(64 * 1024, TEXT('x')));
		auto Params = MakeShared<FJsonObject>();
		Params->SetStringField(TEXT("name"), Tool->Name);
		Params->SetObjectField(TEXT("arguments"), Arguments);
		const auto Ordinary = Call(TEXT("tools/call"), Params);
		if (!Ordinary.IsValid()) { return; }
		TestTrue(TEXT("The fallback returns ordinary tool content"), GetReplyObject(Ordinary, TEXT("result"))->HasField(TEXT("content")));
		TestEqual(TEXT("The fallback retains no task record"), FServerAccessor::GetTaskRecordCount(*Server), 0);
	});

	It("bounds the request body for streamed task polls", [this]()
	{
		const auto Created = Create();
		if (!Created.IsValid()) { return; }
		auto Params = MakeShared<FJsonObject>();
		Params->SetStringField(TEXT("taskId"), GetReplyObject(Created, TEXT("result"))->GetStringField(TEXT("taskId")));
		OnTransportResponse = [this](const FHttpServerResponse& Response)
		{
			TestEqual(TEXT("An oversized poll returns HTTP 413"), Response.Code, EHttpServerResponseCodes::RequestTooLarge);
			TestFalse(TEXT("An oversized poll creates no result reader"), Response.BodyStream.IsValid());
		};
		const auto Refused = Call(TEXT("tasks/get"), Params, true, MakeShared<FJsonValueString>(FString::ChrN(64 * 1024, TEXT('x'))));
		if (!Refused.IsValid()) { return; }
		TestFalse(TEXT("The transport refusal does not echo the oversized ID"), Refused->HasField(TEXT("id")));
		const FString AcceptedId = FString::ChrN(2047, TEXT('x')) + TEXT("\U0001F600");
		const auto Accepted = Call(TEXT("tasks/get"), Params, true, MakeShared<FJsonValueString>(AcceptedId));
		if (!Accepted.IsValid()) { return; }
		TestEqual(TEXT("The accepted poll preserves the request ID"), Accepted->GetStringField(TEXT("id")), AcceptedId);
		TestTrue(TEXT("The accepted poll returns the result"), Accepted->HasTypedField<EJson::Object>(TEXT("result")));
		const auto Cancelled = Call(TEXT("tasks/cancel"), Params, true, MakeShared<FJsonValueString>(AcceptedId));
		if (!TestTrue(TEXT("The cancel request succeeds"), Cancelled.IsValid() && Cancelled->HasField(TEXT("result")))) { return; }
		TestEqual(TEXT("The cancel response preserves the request ID"), Cancelled->GetStringField(TEXT("id")), AcceptedId);
		Params->SetStringField(TEXT("taskId"), TEXT("unknown-task"));
		const auto MissingTask = Call(TEXT("tasks/get"), Params, true, MakeShared<FJsonValueString>(AcceptedId));
		if (!TestTrue(TEXT("The unknown task returns an error"), MissingTask.IsValid() && MissingTask->HasField(TEXT("error")))) { return; }
		TestEqual(TEXT("The error preserves the request ID"), MissingTask->GetStringField(TEXT("id")), AcceptedId);
	});

	It("rejects cyclic tool results without retaining unfinished invocations", [this]()
	{
		const auto Result = MakeTextResult(TEXT("cyclic result"));
		Result.JsonObject->SetObjectField(TEXT("structuredContent"), Result.JsonObject);
		ON_SCOPE_EXIT { Result.JsonObject->RemoveField(TEXT("structuredContent")); };
		Tool->RunFunction = [Result](const auto&) { return Result; };
		const auto Created = Create();
		if (!Created.IsValid()) { return; }
		const FString TaskId = GetReplyObject(Created, TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Polled = Get(TaskId);
		if (!Polled.IsValid()) { return; }
		TestEqual(TEXT("A cyclic graph becomes a failed task"), GetReplyObject(Polled, TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("failed")));
		TestEqual(TEXT("Cyclic results release invocation ownership"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations);
		const auto Ordinary = Create(false);
		if (!Ordinary.IsValid()) { return; }
		TestEqual(TEXT("Ordinary cyclic results also return a bounded error"), GetReplyObject(Ordinary, TEXT("error"))->GetNumberField(TEXT("code")), -32603.0);
	});

	It("does not cancel work completed by another shutdown cancellation callback", [this]()
	{
		Tool->bDeferCompletion = true;
		if (!Create().IsValid() || !Create().IsValid()) { return; }
		FServerAccessor::Tick(*Server, 0.016f);
		if (!TestEqual(TEXT("Both task invocations started"), Tool->DeferredCompletions.Num(), 2)) { return; }
		Tool->CancelFunction = [this](const auto&) { ++Cancellations; Tool->CompleteAllDeferred(); };
		Server->Stop();
		TestEqual(TEXT("The first cancellation completes both tasks"), Cancellations, 1);
		TestEqual(TEXT("Shutdown releases both callback-owned invocations"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations);
	});

	It("releases the original request ID when a task completes", [this]()
	{
		Tool->bDeferCompletion = true;
		const FString TaskId = GetReplyObject(Create(true, MakeShared<FJsonValueString>(TEXT("retained-request-id"))), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		const TWeakPtr<FJsonValue> RequestId = Tool->LastRunAsyncRequestId.GetRequestId();
		Tool->LastRunAsyncRequestId = FModelContextProtocolToolRequestId();
		if (!TestEqual(TEXT("One task invocation is deferred"), Tool->DeferredCompletions.Num(), 1)) { return; }
		Tool->DeferredCompletions[0].RequestId = FModelContextProtocolToolRequestId();
		TestTrue(TEXT("Working tasks preserve cancellation identity"), RequestId.IsValid());
		Tool->CompleteDeferredByOrder(0);
		TestFalse(TEXT("Completion releases the retained client ID"), RequestId.IsValid());
		TestEqual(TEXT("The terminal result remains available"), GetReplyObject(Get(TaskId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("completed")));
	});

	It("bounds retained results after JSON escaping expands the source text", [this]()
	{
		const auto Result = MakeTextResult(FString::ChrN(3 * 1024 * 1024, TCHAR(1)));
		Tool->RunFunction = [Result](const auto&) { return Result; };
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Task = GetReplyObject(Get(TaskId), TEXT("result"));
		TestEqual(TEXT("Escaping beyond the byte capacity fails retention"), Task->GetStringField(TEXT("status")), FString(TEXT("failed")));
		TestTrue(TEXT("The retained error replaces the expanded payload"), FServerAccessor::GetTaskStoredResultBytes(*Server) < 1024);
	});

	It("releases unused reservations to the exact retained UTF8 size", [this]()
	{
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		TestEqual(TEXT("Creation reserves the complete result allowance"), FServerAccessor::GetTaskReservedResultBytes(*Server), 16ull * 1024 * 1024);
		TestEqual(TEXT("A working reservation contains no retained result"), FServerAccessor::GetTaskStoredResultBytes(*Server), uint64(0));
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Retained = GetReplyObject(GetReplyObject(Get(TaskId), TEXT("result")), TEXT("result"));
		FUtf8String Serialized;
		FJsonSerializer::Serialize(Retained.ToSharedRef(), TJsonWriterFactory<UTF8CHAR, TCondensedJsonPrintPolicy<UTF8CHAR>>::Create(&Serialized));
		TestEqual(TEXT("The stored payload has no spare serializer capacity"), FServerAccessor::GetTaskReservedResultBytes(*Server), static_cast<uint64>(Serialized.Len()));
		TestEqual(TEXT("Stored-result diagnostics exclude unused reservations"), FServerAccessor::GetTaskStoredResultBytes(*Server), static_cast<uint64>(Serialized.Len()));
		TestEqual(TEXT("Completion releases its execution slot"), FServerAccessor::GetUnfinishedTaskCount(*Server), 0);
	});

	It("keeps task starts stable when RunAsync changes tool registration and reenters the server", [this]()
	{
		auto& Module = IModelContextProtocolModule::GetChecked();
		FString ReentrantTaskId;
		Tool->RunFunction = [this, &Module, &ReentrantTaskId](const auto&)
		{
			++Executions;
			if (Executions == 1)
			{
				TestTrue(TEXT("The running tool unregisters"), Module.RemoveTool(Tool.ToSharedRef()));
				TestTrue(TEXT("The running tool registers again"), Module.AddTool(Tool.ToSharedRef()));
				ReentrantTaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
				FServerAccessor::Tick(*Server, 0.016f);
				TestEqual(TEXT("A nested tick does not start an invocation"), Executions, 1);
			}
			return MakeTextResult(TEXT("reentrant result"));
		};
		const FString FirstTaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		const FString SecondTaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("The original start snapshot executes once for each task"), Executions, 2);
		if (!TestFalse(TEXT("The nested call returns a task handle"), ReentrantTaskId.IsEmpty())) { return; }
		TestEqual(TEXT("Nested work waits for a later ordinary tick"), GetReplyObject(Get(ReentrantTaskId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("working")));
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("All three accepted calls execute once"), Executions, 3);
		for (const FString& TaskId : { FirstTaskId, SecondTaskId, ReentrantTaskId })
		{
			const auto Task = GetReplyObject(Get(TaskId), TEXT("result"));
			TestEqual(TEXT("Each task remains recoverable after refresh"), Task->GetStringField(TEXT("status")), FString(TEXT("completed")));
			TestEqual(TEXT("Each task retains the tool result"), GetReplyContent(GetReplyObject(Task, TEXT("result")))->GetStringField(TEXT("text")), FString(TEXT("reentrant result")));
		}
	});

	It("keeps reentrant starts queued until a later ordinary tick", [this]()
	{
		Tool->RunFunction = [this](const auto&)
		{
			++Executions;
			if (Executions == 1)
			{
				Create();
				FServerAccessor::Tick(*Server, 0.016f);
			}
			return MakeTextResult(TEXT("reentrant result"));
		};
		Create();
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("The start snapshot excludes reentrant admission"), Executions, 1);
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("The next ordinary tick starts the reentrant task"), Executions, 2);
	});

	It("survives server destruction from RunAsync", [this]()
	{
		Tool->RunFunction = [this](const auto&)
		{
			++Executions;
			Server.Reset();
			return MakeTextResult(TEXT("completion after destruction"));
		};
		Create();
		Create();
		FServerAccessor::Tick(*Server, 0.016f);
		TestFalse(TEXT("The tool destroyed its server"), Server.IsValid());
		TestEqual(TEXT("The remaining start snapshot never executes"), Executions, 1);
		TestEqual(TEXT("Stop requests cancellation of the started call once"), Cancellations, 1);
		TestEqual(TEXT("The final callback releases invocation ownership"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations);
	});

	It("defers starts and cancellation during an interactive slow task", [this]()
	{
		if (!GIsEditor || IsRunningCommandlet())
		{
			AddInfo(TEXT("Interactive slow-task admission requires an editor process"));
			return;
		}
		Tool->bDeferCompletion = true;
		const FString FirstId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		const FString QueuedId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		{
			FScopedSlowTask SlowTask(1.0f);
			Cancel(FirstId);
			auto Update = MakeShared<FJsonObject>();
			Update->SetStringField(TEXT("taskId"), QueuedId);
			Update->SetObjectField(TEXT("inputResponses"), MakeShared<FJsonObject>());
			TestEqual(TEXT("A slow task acknowledges updates"), GetReplyObject(Call(TEXT("tasks/update"), Update), TEXT("result"))->GetStringField(TEXT("resultType")), FString(TEXT("complete")));
			Server->TickDuringModalLoop(0.016f);
			FServerAccessor::Tick(*Server, 0.016f);
			TestEqual(TEXT("A slow task defers CancelAsync"), Cancellations, 0);
			TestEqual(TEXT("A slow task defers queued RunAsync"), Tool->DeferredCompletions.Num(), 1);
			TestTrue(TEXT("State reads remain available while blocked"), HasReplyField(Get(QueuedId), TEXT("result")));
		}
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("Cancellation runs once after the scope ends"), Cancellations, 1);
		TestEqual(TEXT("Queued work starts after the scope ends"), Tool->DeferredCompletions.Num(), 2);
	});

	It("retains sustained small calls and falls back only after 4096 records", [this]()
	{
		FString FirstId;
		for (int32 Index = 0; Index < 4096; ++Index)
		{
			Tool->bDeferCompletion = Index == 3600;
			const auto Handle = GetReplyObject(Create(), TEXT("result"));
			if (Index == 0) { FirstId = Handle->GetStringField(TEXT("taskId")); }
			TestEqual(TEXT("Small calls receive recoverable handles"), Handle->GetStringField(TEXT("resultType")), FString(TEXT("task")));
			FServerAccessor::Tick(*Server, 0.016f);
			if (Index == 3600)
			{
				const FString DeferredId = Handle->GetStringField(TEXT("taskId"));
				TestEqual(TEXT("The finite call starts after 3600 completions"), GetReplyObject(Get(DeferredId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("working")));
				Tool->CompleteAllDeferred();
				TestEqual(TEXT("A finite call stays recoverable after 3600 completions"), GetReplyObject(Get(DeferredId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("completed")));
			}
		}
		TestEqual(TEXT("All 4096 records remain live"), FServerAccessor::GetTaskRecordCount(*Server), 4096);
		const auto Fallback = GetReplyObject(Create(), TEXT("result"));
		TestEqual(TEXT("Call 4097 uses ordinary fallback"), Fallback->GetStringField(TEXT("resultType")), FString(TEXT("complete")));
		TestTrue(TEXT("Capacity fallback preserves ordinary content"), Fallback->HasTypedField<EJson::Array>(TEXT("content")));
		TestEqual(TEXT("Every call executes once"), Executions, 4097);
		uint64 ExecutionFallbacks = 0;
		uint64 RecordFallbacks = 0;
		uint64 PayloadFallbacks = 0;
		FServerAccessor::GetTaskFallbackCounts(*Server, ExecutionFallbacks, RecordFallbacks, PayloadFallbacks);
		TestEqual(TEXT("The ExecutionFallbacks counter records its own admission reason"), ExecutionFallbacks, uint64(0));
		TestEqual(TEXT("The RecordFallbacks counter records its own admission reason"), RecordFallbacks, uint64(1));
		TestEqual(TEXT("The PayloadFallbacks counter records its own admission reason"), PayloadFallbacks, uint64(0));

		TestTrue(TEXT("Fallback preserves the earliest live handle"), HasReplyField(Get(FirstId), TEXT("result")));
	});

	It("measures actual near-limit task transport with concurrent progressing readers", [this]()
	{
		constexpr int32 ResultLimit = 16 * 1024 * 1024;
		constexpr int32 ChunkLimit = 64 * 1024;
		ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		if (!TestNotNull(TEXT("The task transport socket subsystem exists"), SocketSubsystem)) { return; }
		AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, 1);
		const uint32 TestPort = Tests::StartOnAvailablePort(*Server, TEXT("/mcp-task-wire"));
		if (!TestTrue(TEXT("The task transport server starts"), TestPort != 0)) { return; }
		ON_SCOPE_EXIT { if (Server.IsValid()) { Server->Stop(); } FHttpServerModule::Get().StopListener(TestPort); };
		const auto Result = MakeTextResult(FString::ChrN(ResultLimit - 1024, TEXT('a')));
		Tool->RunFunction = [this, Result](const auto&) { ++Executions; return Result; };
		Tool->bDeferCompletion = true;
		FString FirstId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FString SecondId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		const FTCHARToUTF8 FirstTaskMarker(*FString::Printf(TEXT("\"taskId\":\"%s\""), *FirstId));
		const FTCHARToUTF8 SecondTaskMarker(*FString::Printf(TEXT("\"taskId\":\"%s\""), *SecondId));
		const FUtf8StringView FirstMarker(reinterpret_cast<const UTF8CHAR*>(FirstTaskMarker.Get()), FirstTaskMarker.Length());
		const FUtf8StringView SecondMarker(reinterpret_cast<const UTF8CHAR*>(SecondTaskMarker.Get()), SecondTaskMarker.Length());
		const int32 TaskMarkerOverlap = FMath::Max(FirstMarker.Len(), SecondMarker.Len()) - 1;
		FServerAccessor::Tick(*Server, 0.01f);
		if (!TestEqual(TEXT("Both near-limit tasks start before observer admission"), Tool->DeferredCompletions.Num(), 2)) { return; }
		struct FReaderMeasurement
		{
			FUniqueSocket Socket;
			TWeakPtr<const FHttpConnectionLiveness> Liveness;
			TWeakPtr<TQueue<TArray<uint8>, EQueueMode::Spsc>> Queue;
			const FHttpServerResponse* Response = nullptr;
			TWeakPtr<TAtomic<bool>> Complete;
			TArray<uint8> Tail;
			uint64 DrainedBytes = 0;
			bool bTerminated = false;
			bool bSawFirstTask = false;
			bool bSawSecondTask = false;
			uint64 ReceivedBytes = 0;
			int32 PositiveReads = 0;
			int32 TwoFrameSamples = 0;
			uint64 PeakBodyBytes = 0;
			uint64 PeakQueuedBytes = 0;
			uint64 PeakBodyAllocationBytes = 0;
			uint64 PeakQueuedAllocationBytes = 0;
		};
		FReaderMeasurement Readers[2];
		int32 NextReader = 0;
		const auto Router = FHttpServerModule::Get().GetHttpRouter(TestPort, true);
		if (!TestTrue(TEXT("The measurement router exists"), Router.IsValid())) { return; }
		FHttpRouteOptions RouteOptions;
		RouteOptions.bDetectClientDisconnect = true;
		const auto Route = Router->BindRoute(FHttpPath(TEXT("/mcp-task-wire-measured")), EHttpServerRequestVerbs::VERB_POST, FHttpRequestHandler::CreateLambda([this, &Readers, &NextReader](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
		{
			if (NextReader >= 2) { return false; }
			FReaderMeasurement& Reader = Readers[NextReader++];
			Reader.Liveness = Request.ConnectionLiveness.Get(TWeakPtr<const FHttpConnectionLiveness>());
			return FServerAccessor::ProcessPostRequest(*Server, Request, [&Reader, OnComplete](TUniquePtr<FHttpServerResponse>&& Response)
			{
				Reader.Response = Response.Get();
				Reader.Queue = Response->StreamingBodyQueue;
				Reader.Complete = Response->StreamingBodyComplete;
				OnComplete(MoveTemp(Response));
			});
		}), RouteOptions);
		const auto Pump = [this, TestPort]()
		{
			FHttpServerModule::Get().TickListener(TestPort, 0.01f);
			if (Server) { FServerAccessor::Tick(*Server, 0.01f); }
		};
		ON_SCOPE_EXIT
		{
			if (Route.IsValid()) { Router->UnbindRoute(Route); }
			for (auto& Reader : Readers) { Reader.Socket.Reset(); }
			const double Deadline = FPlatformTime::Seconds() + 5.0;
			while ((Readers[0].Liveness.IsValid() || Readers[1].Liveness.IsValid()) && FPlatformTime::Seconds() < Deadline) { Pump(); FPlatformProcess::Sleep(0.001f); }
			if (Server) { Server->Stop(); }
		};
		if (!TestTrue(TEXT("The measured POST route binds"), Route.IsValid())) { return; }
		const auto ConnectReaders = [&]()
		{
			for (int32 ReaderIndex = 0; ReaderIndex < 2; ++ReaderIndex)
			{
				auto& Reader = Readers[ReaderIndex];
				Reader.Socket = SocketSubsystem->CreateUniqueSocket(NAME_Stream, TEXT("McpNearLimitTaskReader"));
				if (!TestTrue(TEXT("The slow reader socket opens"), Reader.Socket.IsValid())) { return false; }
				int32 BufferSize = 0;
				Reader.Socket->SetReceiveBufferSize(4096, BufferSize);
				const auto Address = SocketSubsystem->CreateInternetAddr();
				Address->SetLoopbackAddress();
				Address->SetPort(TestPort);
				if (!TestTrue(TEXT("The slow reader connects"), Reader.Socket->Connect(*Address))) { return false; }
				Reader.Socket->SetNonBlocking(true);
				const FString Body = FString::Printf(TEXT("{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"subscriptions/listen\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\",\"io.modelcontextprotocol/clientCapabilities\":{\"extensions\":{\"io.modelcontextprotocol/tasks\":{}}}},\"notifications\":{\"taskIds\":[\"%s\",\"%s\"]}}}"), ReaderIndex + 1, *FirstId, *SecondId);
				const FTCHARToUTF8 EncodedBody(*Body);
				const FString Request = FString::Printf(TEXT("POST /mcp-task-wire-measured HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\nContent-Type: application/json\r\nAccept: text/event-stream\r\nMcp-Protocol-Version: 2026-07-28\r\nMcp-Method: subscriptions/listen\r\nContent-Length: %d\r\n\r\n%s"), EncodedBody.Length(), *Body);
				const FTCHARToUTF8 EncodedRequest(*Request);
				int32 SentBytes = 0;
				if (!TestTrue(TEXT("The slow reader sends its subscription"), Reader.Socket->Send(reinterpret_cast<const uint8*>(EncodedRequest.Get()), EncodedRequest.Length(), SentBytes)) || !TestEqual(TEXT("The subscription request sends completely"), SentBytes, EncodedRequest.Length())) { return false; }
			}
			return true;
		};
		if (!ConnectReaders()) { return; }
		const double AdmissionDeadline = FPlatformTime::Seconds() + 5.0;
		while (NextReader < 2 && FPlatformTime::Seconds() < AdmissionDeadline) { Pump(); FPlatformProcess::Sleep(0.001f); }
		if (!TestEqual(TEXT("Both real sockets reach subscription admission"), NextReader, 2)) { return; }
		Tool->CompleteDeferredByOrder(0);
		Tool->CompleteDeferredByOrder(1);
		const uint64 StoredBytes = FServerAccessor::GetTaskStoredResultBytes(*Server);
		if (!TestTrue(TEXT("The transport uses two retained near-limit task results"), StoredBytes >= 2ull * (ResultLimit - 1024) && StoredBytes <= 2ull * ResultLimit)) { return; }
		int32 PrimeTicks = 0;
		bool bBothReadersBackedUp = false;
		for (; PrimeTicks < 128 && !bBothReadersBackedUp; ++PrimeTicks)
		{
			Pump();
			bBothReadersBackedUp = true;
			for (const auto& Reader : Readers)
			{
				const auto Queue = Reader.Queue.Pin();
				const TArray<uint8>* Queued = Queue.IsValid() ? Queue->Peek() : nullptr;
				bBothReadersBackedUp &= Reader.Liveness.IsValid() && Reader.Response && !Reader.Response->Body.IsEmpty() && Queued && !Queued->IsEmpty();
			}
			FPlatformProcess::Sleep(0.001f);
		}
		TestTrue(TEXT("Both actual readers reach current-body and queued-frame backpressure"), bBothReadersBackedUp);
		AddInfo(FString::Printf(TEXT("TaskWireMeasurement primeTicks=%d bothReadersBackedUp=%d retainedTasks=2"), PrimeTicks, bBothReadersBackedUp));
		uint64 PeakTransportBytes = 0;
		uint64 PeakTransportAllocationBytes = 0;
		for (int32 Sample = 0; Sample < 600; ++Sample)
		{
			Pump();
			uint64 CurrentTransportBytes = 0;
			uint64 CurrentTransportAllocationBytes = 0;
			for (auto& Reader : Readers)
			{
				uint8 Buffer[65536];
				int32 SampleReadBytes = 0;
				while (SampleReadBytes < 256 * 1024)
				{
					int32 ReadBytes = 0;
					Reader.Socket->Recv(Buffer, FMath::Min(static_cast<int32>(sizeof(Buffer)), 256 * 1024 - SampleReadBytes), ReadBytes);
					if (ReadBytes <= 0) { break; }
					SampleReadBytes += ReadBytes;
				if (!Reader.bSawFirstTask || !Reader.bSawSecondTask)
				{
					Reader.Tail.Append(Buffer, ReadBytes);
					const FUtf8StringView Received(reinterpret_cast<const UTF8CHAR*>(Reader.Tail.GetData()), Reader.Tail.Num());
					Reader.bSawFirstTask |= Received.Contains(FirstMarker);
					Reader.bSawSecondTask |= Received.Contains(SecondMarker);
					if (Reader.Tail.Num() > TaskMarkerOverlap) { Reader.Tail.RemoveAt(0, Reader.Tail.Num() - TaskMarkerOverlap, EAllowShrinking::No); }
				}
				}
				if (SampleReadBytes > 0) { Reader.ReceivedBytes += SampleReadBytes; ++Reader.PositiveReads; }
				if (!Reader.Liveness.IsValid() || !Reader.Response) { continue; }
				const auto Queue = Reader.Queue.Pin();
				const TArray<uint8>* Queued = Queue.IsValid() ? Queue->Peek() : nullptr;
				const uint64 BodyBytes = Reader.Response->Body.Num();
				const uint64 QueuedBytes = Queued ? Queued->Num() : 0;
				const uint64 BodyAllocationBytes = Reader.Response->Body.GetAllocatedSize();
				const uint64 QueuedAllocationBytes = Queued ? Queued->GetAllocatedSize() : 0;
				Reader.PeakBodyBytes = FMath::Max(Reader.PeakBodyBytes, BodyBytes);
				Reader.PeakQueuedBytes = FMath::Max(Reader.PeakQueuedBytes, QueuedBytes);
				Reader.PeakBodyAllocationBytes = FMath::Max(Reader.PeakBodyAllocationBytes, BodyAllocationBytes);
				Reader.PeakQueuedAllocationBytes = FMath::Max(Reader.PeakQueuedAllocationBytes, QueuedAllocationBytes);
				if (BodyBytes > 0 && QueuedBytes > 0) { ++Reader.TwoFrameSamples; }
				TestTrue(TEXT("Actual task transport holds one bounded body chunk and one queued chunk"), BodyBytes <= ChunkLimit + 4096 && QueuedBytes <= ChunkLimit);
				CurrentTransportBytes += BodyBytes + QueuedBytes;
				CurrentTransportAllocationBytes += BodyAllocationBytes + QueuedAllocationBytes;
			}
			PeakTransportBytes = FMath::Max(PeakTransportBytes, CurrentTransportBytes);
			PeakTransportAllocationBytes = FMath::Max(PeakTransportAllocationBytes, CurrentTransportAllocationBytes);
			FPlatformProcess::Sleep(0.01f);
		}
		for (int32 ReaderIndex = 0; ReaderIndex < 2; ++ReaderIndex)
		{
			const auto& Reader = Readers[ReaderIndex];
			TestTrue(TEXT("The actual task reader makes repeated positive progress"), Reader.PositiveReads > 1);
			TestTrue(TEXT("The actual task reader receives the start of both task notifications"), Reader.bSawFirstTask && Reader.bSawSecondTask);
			TestTrue(TEXT("The actual task reader retains one body chunk and one queued chunk"), Reader.TwoFrameSamples > 0);
			AddInfo(FString::Printf(TEXT("TaskWireMeasurement reader=%d bodyBytes=%llu bodyAllocationBytes=%llu queuedBytes=%llu queuedAllocationBytes=%llu receivedBytes=%llu positiveReads=%d twoFrameSamples=%d"), ReaderIndex, Reader.PeakBodyBytes, Reader.PeakBodyAllocationBytes, Reader.PeakQueuedBytes, Reader.PeakQueuedAllocationBytes, Reader.ReceivedBytes, Reader.PositiveReads, Reader.TwoFrameSamples));
		}
		AddInfo(FString::Printf(TEXT("TaskWireMeasurement storedResultBytes=%llu observedTransportPeakBytes=%llu observedTransportPeakAllocationBytes=%llu readers=2 sampleTicks=600 requestedTickSeconds=0.01"), StoredBytes, PeakTransportBytes, PeakTransportAllocationBytes));
		TSharedPtr<FHttpConnectionLiveness> CapacityLiveness = MakeShared<FHttpConnectionLiveness>();
		TArray<TUniquePtr<FHttpServerResponse>> CapacityStreams;
		for (int32 Index = 0; Index < 30; ++Index)
		{
			auto Stream = Listen({}, TWeakPtr<const FHttpConnectionLiveness>(CapacityLiveness));
			if (!TestTrue(TEXT("Each additional capacity fixture opens a stream"), Stream.IsValid() && Stream->StreamingBodyQueue.IsValid())) { return; }
			CapacityStreams.Add(MoveTemp(Stream));
		}
		int32 CapacityActiveStreams = 0;
		int32 CapacityPendingIdentifiers = 0;
		int32 CapacityQueuedChunks = 0;
		FServerAccessor::GetSubscriptionCounts(*Server, CapacityActiveStreams, CapacityPendingIdentifiers, CapacityQueuedChunks);
		TestEqual(TEXT("Two wire readers and thirty fixtures fill all stream slots"), CapacityActiveStreams, 32);
		auto CapacityRejected = Listen({}, {}, false, EHttpServerResponseCodes::ServiceUnavail);
		if (!TestTrue(TEXT("A thirty-third stream receives capacity rejection"), CapacityRejected.IsValid() && CapacityRejected->Code == EHttpServerResponseCodes::ServiceUnavail)) { return; }
		int32 HealthyReaderProgress = 0;
		int32 TimeoutTicks = 0;
		double PreviousTimeoutTick = FPlatformTime::Seconds();
		const double TimeoutStart = PreviousTimeoutTick;
		const double TimeoutDeadline = TimeoutStart + 30.0;
		for (; Readers[0].Liveness.IsValid() && FPlatformTime::Seconds() < TimeoutDeadline; ++TimeoutTicks)
		{
			FServerAccessor::ScheduleTaskChanged(*Server, FirstId);
			FServerAccessor::ScheduleTaskChanged(*Server, SecondId);
			const double TimeoutNow = FPlatformTime::Seconds();
			const float TimeoutDeltaTime = static_cast<float>(TimeoutNow - PreviousTimeoutTick);
			PreviousTimeoutTick = TimeoutNow;
			FHttpServerModule::Get().TickListener(TestPort, TimeoutDeltaTime);
			FServerAccessor::Tick(*Server, TimeoutDeltaTime);
			uint8 Buffer[65536];
			int32 ReadBytes = 0;
			int32 TickBytes = 0;
			while (TickBytes < 256 * 1024 && Readers[1].Socket->Recv(Buffer, sizeof(Buffer), ReadBytes) && ReadBytes > 0) { TickBytes += ReadBytes; }
			if (TickBytes > 0) { ++HealthyReaderProgress; }
			FPlatformProcess::Sleep(0.01f);
		}
		TestFalse(TEXT("The full-capacity stalled connection expires through write timeout"), Readers[0].Liveness.IsValid());
		TestFalse(TEXT("The stalled connection releases its transport queue"), Readers[0].Queue.IsValid());
		TestTrue(TEXT("The other actual connection keeps making positive progress"), HealthyReaderProgress > 1 && Readers[1].Liveness.IsValid());
		FServerAccessor::GetSubscriptionCounts(*Server, CapacityActiveStreams, CapacityPendingIdentifiers, CapacityQueuedChunks);
		TestEqual(TEXT("Write timeout releases exactly one full-capacity stream slot"), CapacityActiveStreams, 31);
		TestTrue(TEXT("Only the healthy reader can retain pending task identifiers"), CapacityPendingIdentifiers <= 2);
		TestTrue(TEXT("The timed-out reader leaves no server-owned queued frame"), CapacityQueuedChunks <= 31);
		auto CapacityReplacement = Listen({}, TWeakPtr<const FHttpConnectionLiveness>(CapacityLiveness));
		TestTrue(TEXT("The timed-out slot accepts a replacement subscription"), CapacityReplacement.IsValid() && CapacityReplacement->StreamingBodyQueue.IsValid());
		FServerAccessor::GetSubscriptionCounts(*Server, CapacityActiveStreams, CapacityPendingIdentifiers, CapacityQueuedChunks);
		TestEqual(TEXT("Replacement restores all thirty-two occupied slots"), CapacityActiveStreams, 32);
		AddInfo(FString::Printf(TEXT("TaskCapacityTimeoutMeasurement actualReaders=2 fixtureStreams=30 timeoutTicks=%d elapsedSeconds=%.6f healthyPositiveReads=%d"), TimeoutTicks, FPlatformTime::Seconds() - TimeoutStart, HealthyReaderProgress));
		CapacityLiveness.Reset();
		CapacityStreams.Empty();
		CapacityReplacement.Reset();
		CapacityRejected.Reset();
		Pump();
		AddExpectedError(TEXT("errors.com.epicgames.httpserver.socket_send_failure"), EAutomationExpectedErrorFlags::Contains, 0);
		for (auto& Reader : Readers) { Reader.Socket.Reset(); }
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		int32 ActiveStreams = 2;
		int32 PendingIdentifiers = 0;
		int32 QueuedChunks = 0;
		do
		{
			Pump();
			FServerAccessor::GetSubscriptionCounts(*Server, ActiveStreams, PendingIdentifiers, QueuedChunks);
			FPlatformProcess::Sleep(0.001f);
		} while ((ActiveStreams || Readers[0].Liveness.IsValid() || Readers[1].Liveness.IsValid()) && FPlatformTime::Seconds() < Deadline);
		TestEqual(TEXT("Actual socket closure releases both observer slots"), ActiveStreams, 0);
		TestEqual(TEXT("Actual socket closure releases pending identifiers"), PendingIdentifiers, 0);
		TestEqual(TEXT("Actual socket closure releases queued task frames"), QueuedChunks, 0);
		for (const auto& Reader : Readers)
		{
			TestFalse(TEXT("Actual socket closure expires connection liveness"), Reader.Liveness.IsValid());
			TestFalse(TEXT("Actual socket closure releases response and producer queue ownership"), Reader.Queue.IsValid());
		}
		TestEqual(TEXT("Actual observer closure preserves retained task results"), FServerAccessor::GetTaskStoredResultBytes(*Server), StoredBytes);
		for (const bool bDestroyServer : { false, true })
		{
			NextReader = 0;
			for (auto& Reader : Readers) { Reader = FReaderMeasurement{}; }
			AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, 1);
			Server->Start(TestPort, TEXT("/mcp-task-wire"));
			if (!TestTrue(TEXT("The lifecycle phase restarts the server"), Server->IsRunning())) { return; }
			Tool->bDeferCompletion = false;
			FirstId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
			SecondId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
			FServerAccessor::Tick(*Server, 0.01f);
			if (!ConnectReaders()) { return; }
			const double LifecycleAdmissionDeadline = FPlatformTime::Seconds() + 5.0;
			while (NextReader < 2 && FPlatformTime::Seconds() < LifecycleAdmissionDeadline) { Pump(); FPlatformProcess::Sleep(0.001f); }
			if (!TestEqual(TEXT("Both lifecycle readers reach admission"), NextReader, 2)) { return; }
			bool bLifecycleBackedUp = false;
			for (int32 Attempt = 0; Attempt < 128 && !bLifecycleBackedUp; ++Attempt)
			{
				FServerAccessor::ScheduleTaskChanged(*Server, FirstId);
				FServerAccessor::ScheduleTaskChanged(*Server, SecondId);
				Pump();
				bLifecycleBackedUp = true;
				for (const auto& Reader : Readers)
				{
					const auto Queue = Reader.Queue.Pin();
					const TArray<uint8>* Queued = Queue.IsValid() ? Queue->Peek() : nullptr;
					bLifecycleBackedUp &= Reader.Liveness.IsValid() && Reader.Response && !Reader.Response->Body.IsEmpty() && Queued && !Queued->IsEmpty();
				}
				FPlatformProcess::Sleep(0.001f);
			}
			if (!TestTrue(TEXT("Both lifecycle readers hold a current body chunk and queued chunk"), bLifecycleBackedUp)) { return; }
			if (bDestroyServer) { Server.Reset(); }
			else { Server->Stop(); }
			for (const auto& Reader : Readers)
			{
				const auto Complete = Reader.Complete.Pin();
				TestTrue(TEXT("The backed-up producer completes before its wire drains"), Complete.IsValid() && Complete->Load(EMemoryOrder::Relaxed));
			}
			const double DrainDeadline = FPlatformTime::Seconds() + 30.0;
			bool bBothTerminated = false;
			static constexpr uint8 Terminator[] = { '0', '\r', '\n', '\r', '\n' };
			static constexpr int32 TerminatorLength = UE_ARRAY_COUNT(Terminator);
			do
			{
				Pump();
				bBothTerminated = true;
				for (auto& Reader : Readers)
				{
					uint8 Buffer[65536];
					int32 ReadBytes = 0;
					int32 TickBytes = 0;
					while (!Reader.bTerminated && TickBytes < 1024 * 1024 && Reader.Socket->Recv(Buffer, sizeof(Buffer), ReadBytes) && ReadBytes > 0)
					{
						TickBytes += ReadBytes;
						Reader.DrainedBytes += ReadBytes;
						Reader.Tail.Append(Buffer, ReadBytes);
						if (Reader.Tail.Num() > TerminatorLength) { Reader.Tail.RemoveAt(0, Reader.Tail.Num() - TerminatorLength, EAllowShrinking::No); }
						Reader.bTerminated = Reader.Tail.Num() == TerminatorLength && FMemory::Memcmp(Reader.Tail.GetData(), Terminator, sizeof(Terminator)) == 0;
					}
					bBothTerminated &= Reader.bTerminated;
				}
				FPlatformProcess::Sleep(0.001f);
			} while (!bBothTerminated && FPlatformTime::Seconds() < DrainDeadline);
			TestTrue(TEXT("Both backed-up HTTP messages drain through the chunked terminator"), bBothTerminated);
			for (int32 ReaderIndex = 0; ReaderIndex < 2; ++ReaderIndex)
			{
				auto& Reader = Readers[ReaderIndex];
				TestTrue(TEXT("The lifecycle reader drains pending bytes before HTTP termination"), Reader.DrainedBytes > 0);
				TestFalse(TEXT("Wire termination releases the producer queue"), Reader.Queue.IsValid());
				TestFalse(TEXT("Wire termination releases the completion flag"), Reader.Complete.IsValid());
				AddInfo(FString::Printf(TEXT("TaskStopWireMeasurement destroyed=%d reader=%d drainedBytes=%llu chunkedTerminator=%d"), bDestroyServer, ReaderIndex, Reader.DrainedBytes, Reader.bTerminated));
				Reader.Socket.Reset();
			}
			const double LifecycleCloseDeadline = FPlatformTime::Seconds() + 5.0;
			while ((Readers[0].Liveness.IsValid() || Readers[1].Liveness.IsValid()) && FPlatformTime::Seconds() < LifecycleCloseDeadline) { Pump(); FPlatformProcess::Sleep(0.001f); }
			for (const auto& Reader : Readers) { TestFalse(TEXT("Lifecycle socket closure expires liveness"), Reader.Liveness.IsValid()); }
		}
	});

	It("shares near-limit task payloads across all thirty-two observers with bounded wire chunks", [this]()
	{
		constexpr int32 ResultLimit = 16 * 1024 * 1024;
		constexpr int32 ChunkLimit = 64 * 1024;
		const FString PayloadText = FString::ChrN(ResultLimit / 3 - 1024, static_cast<TCHAR>(0x20ac));
		const auto Result = MakeTextResult(PayloadText);
		Tool->RunFunction = [this, Result](const auto&) { ++Executions; return Result; };
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		TSharedPtr<FHttpConnectionLiveness> Liveness = MakeShared<FHttpConnectionLiveness>();
		TArray<TUniquePtr<FHttpServerResponse>> Streams;
		for (int32 Observer = 0; Observer < 32; ++Observer)
		{
			auto Stream = Listen({ TaskId }, TWeakPtr<const FHttpConnectionLiveness>(Liveness), true);
			if (!TestTrue(TEXT("Every observer opens a stream"), Stream.IsValid()) || !Dequeue(*Stream).IsValid()) { return; }
			Streams.Add(MoveTemp(Stream));
		}
		FServerAccessor::Tick(*Server, 0.016f);
		FServerAccessor::Tick(*Server, 0.016f);
		const uint64 StoredBytes = FServerAccessor::GetTaskStoredResultBytes(*Server);
		TestTrue(TEXT("All observers use one retained near-limit UTF8 result"), StoredBytes <= ResultLimit && StoredBytes >= ResultLimit - 4096);
		TestEqual(TEXT("Every observer references the task store's original payload allocation"), FServerAccessor::GetTaskPayloadObserverCount(*Server, TaskId), 32);
		uint64 QueuedBytes = 0;
		for (const auto& Stream : Streams)
		{
			const TArray<uint8>* Chunk = Stream->StreamingBodyQueue->Peek();
			if (!TestNotNull(TEXT("Each observer queues a task chunk"), Chunk)) { return; }
			TestTrue(TEXT("Each queued task chunk fits 64 KiB"), !Chunk->IsEmpty() && Chunk->Num() <= ChunkLimit);
			QueuedBytes += Chunk->Num();
		}
		TestTrue(TEXT("Thirty-two task queues retain at most 2 MiB of wire chunks"), QueuedBytes <= 32ull * ChunkLimit);
		Server->ScheduleToolsListChangedBroadcast();
		const auto Notification = Dequeue(*Streams[0]);
		if (!TestTrue(TEXT("The complete task notification parses across chunk boundaries"), Notification.IsValid())) { return; }
		TestEqual(TEXT("A catalog change does not interrupt the task event"), Notification->GetStringField(TEXT("method")), FString(TEXT("notifications/tasks")));
		const auto ReceivedResult = GetReplyObject(GetReplyObject(Notification, TEXT("params")), TEXT("result"));
		TestEqual(TEXT("The reconstructed task result has one content item"), ReceivedResult->GetArrayField(TEXT("content")).Num(), 1);
		TestEqual(TEXT("Chunked delivery preserves the complete near-limit payload"), GetReplyContent(ReceivedResult)->GetStringField(TEXT("text")), PayloadText);
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Catalog = Dequeue(*Streams[0]);
		if (Catalog.IsValid()) { TestEqual(TEXT("The catalog event follows the complete task event"), Catalog->GetStringField(TEXT("method")), FString(TEXT("notifications/tools/list_changed"))); }
		AddInfo(FString::Printf(TEXT("TaskFrameMeasurement storedResultBytes=%llu queuedChunkBytes=%llu observers=32 maximumChunkBytes=%d"), StoredBytes, QueuedBytes, ChunkLimit));
		Liveness.Reset();
		FServerAccessor::Tick(*Server, 0.016f);
		int32 ActiveStreams = 0;
		int32 PendingIdentifiers = 0;
		int32 QueuedChunks = 0;
		FServerAccessor::GetSubscriptionCounts(*Server, ActiveStreams, PendingIdentifiers, QueuedChunks);
		TestEqual(TEXT("Closed readers release all thirty-two stream slots"), ActiveStreams, 0);
		TestEqual(TEXT("Closed readers release pending task identifiers"), PendingIdentifiers, 0);
		TestEqual(TEXT("Closed readers release server-owned queued frames"), QueuedChunks, 0);
		TestEqual(TEXT("Observer closure preserves retained results"), FServerAccessor::GetTaskStoredResultBytes(*Server), StoredBytes);
		Streams.Empty();
		Server->Stop();
		TestEqual(TEXT("Stop releases retained payload bytes"), FServerAccessor::GetTaskStoredResultBytes(*Server), uint64(0));
	});

	It("keeps expired payload reservations until a polling reader releases them", [this]()
	{
		const auto Result = MakeTextResult(FString::ChrN(16 * 1024 * 1024 - 4096, TEXT('x')));
		Tool->RunFunction = [Result](const auto&) { return Result; };
		const auto Created = Create();
		if (!Created.IsValid()) { return; }
		const FString OldTaskId = GetReplyObject(Created, TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		TSharedPtr<FArchive, ESPMode::ThreadSafe> PollingReader;
		OnTransportResponse = [this, &PollingReader](const FHttpServerResponse& Response)
		{
			TestTrue(TEXT("Polling uses the existing HTTP archive interface"), Response.BodyStream.IsValid());
			TestTrue(TEXT("Polling does not flatten the result into the HTTP body"), Response.Body.IsEmpty());
			PollingReader = Response.BodyStream;
		};
		if (!Get(OldTaskId).IsValid() || !PollingReader.IsValid()) { return; }
		Now += FTimespan::FromHours(1);
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("The oldest record expires while its reader remains"), FServerAccessor::GetTaskRecordCount(*Server), 0);
		Server = MakeUnique<FModelContextProtocolServer>();
		for (int32 Index = 0; Index < 7; ++Index)
		{
			const auto Accepted = Create();
			if (!Accepted.IsValid() || !TestTrue(TEXT("The retained result fits the budget"), GetReplyObject(Accepted, TEXT("result"))->HasField(TEXT("taskId")))) { return; }
			FServerAccessor::Tick(*Server, 0.016f);
		}
		const auto Fallback = Create();
		if (!Fallback.IsValid()) { return; }
		TestFalse(TEXT("An expired but pinned result prevents over-admission after server replacement"), GetReplyObject(Fallback, TEXT("result"))->HasField(TEXT("taskId")));
		PollingReader.Reset();
		const auto Accepted = Create();
		TestTrue(TEXT("Reader release returns payload capacity"), Accepted.IsValid() && GetReplyObject(Accepted, TEXT("result"))->HasField(TEXT("taskId")));
	});

	It("charges repeated strings, number text, and keys against one retention budget", [this]()
	{
		using namespace UE::ModelContextProtocol::Private;
		const auto Text = MakeShared<FJsonValueString>(TEXT("abc"));
		const auto Root = MakeShared<FJsonObject>();
		Root->SetArrayField(TEXT("key"), {Text, Text, MakeShared<FJsonValueNumberString>(TEXT("1234"))});
		FJsonStringBudget ExactBudget{1024, 13};
		TestTrue(TEXT("The exact character budget succeeds"), IsJsonObjectSerializable(Root, MaximumJsonContainerDepth, &ExactBudget));
		TestEqual(TEXT("All occurrences count toward the total"), ExactBudget.RemainingCharacters, uint64{0});
		FJsonStringBudget ShortBudget{1024, 12};
		TestFalse(TEXT("An aggregate overrun fails validation before serialization"), IsJsonObjectSerializable(Root, MaximumJsonContainerDepth, &ShortBudget));
		TestTrue(TEXT("The failure records the retention overrun"), ShortBudget.bExceeded);
		FJsonStringBudget SmallAllocation{1, 13};
		TestFalse(TEXT("An excessive allocation fails validation before serialization"), IsJsonObjectSerializable(Root, MaximumJsonContainerDepth, &SmallAllocation));
		TestTrue(TEXT("The allocation failure records a capacity refusal"), SmallAllocation.bExceeded);
		TestTrue(TEXT("Ordinary results have no character budget"), IsJsonObjectSerializable(Root));
	});

	It("fails oversized image retention without changing ordinary delivery", [this]()
	{
		const auto Image = MakeImageResult(TEXT("image/png"), FString::ChrN(16 * 1024 * 1024, TEXT('A')));
		Tool->RunFunction = [this, Image](const auto&) { ++Executions; return Image; };
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		auto Stream = Listen({ TaskId });
		if (!Stream.IsValid()) { return; }
		FServerAccessor::Tick(*Server, 0.016f);
		if (!Dequeue(*Stream).IsValid()) { return; }
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Notification = Dequeue(*Stream);
		if (!Notification.IsValid()) { return; }
		const auto Task = GetReplyObject(Get(TaskId), TEXT("result"));
		TestEqual(TEXT("Observers receive the oversized-result failure"), GetReplyObject(Notification, TEXT("params"))->GetStringField(TEXT("status")), FString(TEXT("failed")));
		TestEqual(TEXT("Observer and poll errors agree"), GetReplyObject(GetReplyObject(Notification, TEXT("params")), TEXT("error"))->GetStringField(TEXT("message")), GetReplyObject(Task, TEXT("error"))->GetStringField(TEXT("message")));
		TestEqual(TEXT("An oversized retained image fails the task"), Task->GetStringField(TEXT("status")), FString(TEXT("failed")));
		const auto Error = GetReplyObject(Task, TEXT("error"));
		TestEqual(TEXT("Retention failure uses internal error"), Error->GetNumberField(TEXT("code")), -32603.0);
		TestTrue(TEXT("The error states the retention limit"), Error->GetStringField(TEXT("message")).Contains(TEXT("16 MiB")));
		TestEqual(TEXT("The failure message states the retention limit"), Task->GetStringField(TEXT("statusMessage")), Error->GetStringField(TEXT("message")));
		TestEqual(TEXT("Observers receive the same retention failure message"), GetReplyObject(Notification, TEXT("params"))->GetStringField(TEXT("statusMessage")), Task->GetStringField(TEXT("statusMessage")));
		TestTrue(TEXT("Only the bounded error remains"), FServerAccessor::GetTaskReservedResultBytes(*Server) < 1024);
		const auto Ordinary = GetReplyObject(Create(false), TEXT("result"));
		TestEqual(TEXT("Ordinary delivery keeps the complete image"), GetReplyContent(Ordinary)->GetStringField(TEXT("data")).Len(), 16 * 1024 * 1024);
		TestEqual(TEXT("Retention faults do not repeat tool execution"), Executions, 2);
	});

	It("falls back independently when retained payloads consume reservation capacity", [this]()
	{
		const auto Image = MakeImageResult(TEXT("image/png"), FString::ChrN(12 * 1024 * 1024, TEXT('A')));
		Tool->RunFunction = [this, Image](const auto&) { ++Executions; return Image; };
		TArray<FString> CompletedIds;
		for (int32 Index = 0; Index < 8; ++Index)
		{
			CompletedIds.Add(GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId")));
			FServerAccessor::Tick(*Server, 0.016f);
		}
		Tool->bDeferCompletion = true;
		Create();
		TestEqual(TEXT("One reserved execution fits after eight retained images"), FServerAccessor::GetUnfinishedTaskCount(*Server), 1);
		Tool->bDeferCompletion = false;
		const auto Fallback = GetReplyObject(Create(), TEXT("result"));
		TestEqual(TEXT("Payload capacity uses the ordinary path"), Fallback->GetStringField(TEXT("resultType")), FString(TEXT("complete")));
		TestEqual(TEXT("Payload fallback preserves the complete image"), GetReplyContent(Fallback)->GetStringField(TEXT("data")).Len(), 12 * 1024 * 1024);
		TestTrue(TEXT("Payload fallback occurs below the execution limit"), FServerAccessor::GetUnfinishedTaskCount(*Server) < 8);
		uint64 ExecutionFallbacks = 0;
		uint64 RecordFallbacks = 0;
		uint64 PayloadFallbacks = 0;
		FServerAccessor::GetTaskFallbackCounts(*Server, ExecutionFallbacks, RecordFallbacks, PayloadFallbacks);
		TestEqual(TEXT("The ExecutionFallbacks counter records its own admission reason"), ExecutionFallbacks, uint64(0));
		TestEqual(TEXT("The RecordFallbacks counter records its own admission reason"), RecordFallbacks, uint64(0));
		TestEqual(TEXT("The PayloadFallbacks counter records its own admission reason"), PayloadFallbacks, uint64(1));

		TestTrue(TEXT("Payload fallback occurs below the record limit"), FServerAccessor::GetTaskRecordCount(*Server) < 4096);
		for (const auto& TaskId : CompletedIds) { TestTrue(TEXT("Payload fallback preserves live handles"), HasReplyField(Get(TaskId), TEXT("result"))); }
		TestTrue(TEXT("Reservations stay within 128 MiB"), FServerAccessor::GetTaskReservedResultBytes(*Server) <= 128ull * 1024 * 1024);
	});

	It("acknowledges known tasks first and publishes full retained results", [this]()
	{
		auto Nested = MakeShared<FJsonObject>();
		const FString NestedContent = FString::ChrN(2047, TEXT('a')) + TEXT("\U0001F600");
		Nested->SetStringField(TEXT("value"), NestedContent);
		auto Result = MakeTextResult(TEXT("retained result"));
		Result.JsonObject->SetObjectField(TEXT("structuredContent"), Nested);
		Tool->RunFunction = [this, Result](const auto&) { ++Executions; return Result; };
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		auto Stream = Listen({ TaskId, TEXT("unknown-task") });
		if (!Stream.IsValid()) { return; }
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Acknowledgment = Dequeue(*Stream);
		if (!Acknowledgment.IsValid()) { return; }
		TestEqual(TEXT("Acknowledgment precedes inline completion"), Acknowledgment->GetStringField(TEXT("method")), FString(TEXT("notifications/subscriptions/acknowledged")));
		const auto Accepted = GetReplyObject(GetReplyObject(Acknowledgment, TEXT("params")), TEXT("notifications"))->GetArrayField(TEXT("taskIds"));
		if (!TestEqual(TEXT("Only known tasks are accepted"), Accepted.Num(), 1)) { return; }
		TestEqual(TEXT("The accepted ID matches the task"), Accepted[0]->AsString(), TaskId);
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Notification = Dequeue(*Stream);
		if (!Notification.IsValid()) { return; }
		TestEqual(TEXT("Task notifications use their extension method"), Notification->GetStringField(TEXT("method")), FString(TEXT("notifications/tasks")));
		const auto Detailed = GetReplyObject(Notification, TEXT("params"));
		TestEqual(TEXT("Task fields are flat"), Detailed->GetStringField(TEXT("taskId")), TaskId);
		TestEqual(TEXT("Full terminal state is published"), Detailed->GetStringField(TEXT("status")), FString(TEXT("completed")));
		TestEqual(TEXT("The original subscription ID is preserved"), GetReplyObject(Detailed, TEXT("_meta"))->GetStringField(TEXT("io.modelcontextprotocol/subscriptionId")), FString(TEXT("task-observer")));
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const auto Polled = GetReplyObject(Get(TaskId), TEXT("result"));
			TestEqual(TEXT("Retained polling preserves nested structured content across JSON write boundaries"), GetReplyObject(GetReplyObject(Polled, TEXT("result")), TEXT("structuredContent"))->GetStringField(TEXT("value")), NestedContent);
			FString NotificationResult;
			FString PolledResult;
			FJsonSerializer::Serialize(GetReplyObject(Detailed, TEXT("result")).ToSharedRef(), TJsonWriterFactory<>::Create(&NotificationResult));
			FJsonSerializer::Serialize(GetReplyObject(Polled, TEXT("result")).ToSharedRef(), TJsonWriterFactory<>::Create(&PolledResult));
			TestEqual(TEXT("Polling and notification result values agree"), NotificationResult, PolledResult);
		}
	});

	It("acknowledges an already complete task and publishes its result", [this]()
	{
		auto Result = MakeTextResult(TEXT("terminal result"));
		const auto StructuredContent = MakeShared<FJsonObject>();
		StructuredContent->SetField(TEXT("number"), MakeShared<FJsonValueNumberString>(TEXT("1\r\n")));
		Result.JsonObject->SetObjectField(TEXT("structuredContent"), StructuredContent);
		Tool->RunFunction = [Result](const auto&) { return Result; };
		const auto Created = Create();
		if (!Created) { return; }
		const FString TaskId = GetReplyObject(Created, TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		const FString UppercaseTaskId = TaskId.ToUpper();
		auto Stream = Listen({ UppercaseTaskId.Equals(TaskId, ESearchCase::CaseSensitive) ? FString(TEXT("unknown-task")) : UppercaseTaskId, TaskId });
		if (!Stream) { return; }
		const auto Acknowledgment = Dequeue(*Stream);
		if (!Acknowledgment) { return; }
		TestEqual(TEXT("Acknowledgment is first"), Acknowledgment->GetStringField(TEXT("method")), FString(TEXT("notifications/subscriptions/acknowledged")));
		const auto& Accepted = GetReplyObject(GetReplyObject(Acknowledgment, TEXT("params")), TEXT("notifications"))->GetArrayField(TEXT("taskIds"));
		if (!TestEqual(TEXT("Only the exact task ID is accepted"), Accepted.Num(), 1)) { return; }
		TestTrue(TEXT("The acknowledgment preserves ID case"), Accepted[0]->AsString().Equals(TaskId, ESearchCase::CaseSensitive));
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Notification = Dequeue(*Stream);
		if (!Notification) { return; }
		const auto Detailed = GetReplyObject(Notification, TEXT("params"));
		TestTrue(TEXT("The notification IDs have the same case"), Detailed->GetStringField(TEXT("taskId")).Equals(TaskId, ESearchCase::CaseSensitive));
		TestEqual(TEXT("The late subscription receives the terminal state"), Detailed->GetStringField(TEXT("status")), FString(TEXT("completed")));
		TestTrue(TEXT("The terminal notification includes the result"), Detailed->HasTypedField<EJson::Object>(TEXT("result")));
		TestEqual(TEXT("The terminal result preserves the number"), GetReplyObject(GetReplyObject(Detailed, TEXT("result")), TEXT("structuredContent"))->GetNumberField(TEXT("number")), 1.0);
	});

	It("continues a partial task event during a reentrant resource callback", [this]()
	{
		struct FReentrantProvider final : FMockModelContextProtocolResourceProvider
		{
			TFunction<void()> OnCanRead;

			bool CanReadResource(const FString& Uri) const override
			{
				if (OnCanRead) { OnCanRead(); }
				return FMockModelContextProtocolResourceProvider::CanReadResource(Uri);
			}
		};
		const FString Uri = TEXT("unreal://test/task-fairness");
		auto Provider = MakeShared<FReentrantProvider>();
		Provider->AddTextResource(Uri, TEXT("resource"));
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(Provider);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
		const auto Result = MakeTextResult(FString::ChrN(96 * 1024, TEXT('x')));
		Tool->RunFunction = [Result](const auto&) { return Result; };
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		auto TaskStream = Listen({ TaskId });
		auto ResourceStream = Listen({}, {}, true);
		if (!TaskStream || !ResourceStream || !Dequeue(*TaskStream) || !Dequeue(*ResourceStream)) { return; }
		FServerAccessor::Tick(*Server, 0.016f);
		FServerAccessor::Tick(*Server, 0.016f);
		bool bReentered = false;
		Provider->OnCanRead = [this, &TaskStream, &bReentered]()
		{
			bReentered = true;
			TArray<uint8> Chunk;
			if (!TestTrue(TEXT("The callback drains the first task chunk"), TaskStream->StreamingBodyQueue->Dequeue(Chunk))) { return; }
			TestEqual(TEXT("The task event starts with a full chunk"), Chunk.Num(), 64 * 1024);
			FServerAccessor::Tick(*Server, 0.016f);
			if (!TestTrue(TEXT("The nested tick queues the next task chunk"), TaskStream->StreamingBodyQueue->Dequeue(Chunk))) { return; }
			const FString Tail(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Chunk.GetData()), Chunk.Num()));
			TestTrue(TEXT("The nested chunk ends the task event"), Tail.EndsWith(TEXT("\r\n\r\n")) && Tail.StartsWith(TEXT("x")));
		};
		FServerAccessor::ScheduleResourceChanged(*Server, Uri);
		FServerAccessor::Tick(*Server, 0.016f);
		TestTrue(TEXT("The resource callback reenters the tick"), bReentered);
	});

	It("ends a partial task event without appending a completion frame", [this]()
	{
		const auto Result = MakeTextResult(FString::ChrN(128 * 1024, TEXT('x')));
		Tool->RunFunction = [Result](const auto&) { return Result; };
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		auto Stream = Listen({ TaskId });
		if (!Stream || !Dequeue(*Stream)) { return; }
		FServerAccessor::Tick(*Server, 0.016f);
		FServerAccessor::Tick(*Server, 0.016f);
		if (!TestFalse(TEXT("The observer holds a task chunk"), Stream->StreamingBodyQueue->IsEmpty())) { return; }
		Server->Stop();
		TestTrue(TEXT("Stop completes the HTTP producer"), Stream->StreamingBodyComplete->Load());
		TArray<uint8> Chunk;
		if (!TestTrue(TEXT("The queued task chunk remains available"), Stream->StreamingBodyQueue->Dequeue(Chunk))) { return; }
		const FString Text(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Chunk.GetData()), Chunk.Num()));
		TestTrue(TEXT("The chunk starts a task event"), Text.StartsWith(TEXT("event: message\r\ndata: ")) && Text.Contains(TEXT("notifications/tasks")));
		TestFalse(TEXT("The incomplete event has no terminator"), Text.EndsWith(TEXT("\r\n\r\n")));
		TestTrue(TEXT("Stop queues no completion inside the partial event"), Stream->StreamingBodyQueue->IsEmpty());
	});

	It("keeps task execution and recovery after its observer disconnects", [this]()
	{
		Tool->bDeferCompletion = true;
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		TSharedPtr<FHttpConnectionLiveness> Liveness = MakeShared<FHttpConnectionLiveness>();
		auto Stream = Listen({ TaskId }, TWeakPtr<const FHttpConnectionLiveness>(Liveness));
		if (!Stream.IsValid() || !Stream->StreamingBodyComplete.IsValid()) { return; }
		if (!Dequeue(*Stream).IsValid()) { return; }
		FServerAccessor::Tick(*Server, 0.016f);
		Liveness.Reset();
		FServerAccessor::Tick(*Server, 0.016f);
		TestTrue(TEXT("Observer disconnect completes only the producer"), Stream->StreamingBodyComplete->Load(EMemoryOrder::Relaxed));
		TestEqual(TEXT("Observer disconnect does not cancel work"), Cancellations, 0);
		TestEqual(TEXT("Observer disconnect keeps its execution slot"), FServerAccessor::GetUnfinishedTaskCount(*Server), 1);
		Tool->CompleteDeferredByOrder(0);
		TestEqual(TEXT("A new polling connection recovers the result"), GetReplyObject(Get(TaskId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("completed")));
	});
	It("rejects mismatched task routing headers before state changes", [this]()
	{
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		auto Params = MakeShared<FJsonObject>();
		Params->SetStringField(TEXT("taskId"), TaskId);
		Params->SetObjectField(TEXT("inputResponses"), MakeShared<FJsonObject>());
		for (const TCHAR* Method : { TEXT("tasks/get"), TEXT("tasks/update"), TEXT("tasks/cancel") })
		{
			for (const TCHAR* Header : { TEXT("Mcp-Name"), TEXT("Mcp-Method") })
			{
				TMap<FString, TArray<FString>> Overrides;
				Overrides.Add(Header, { TEXT("mismatch") });
				const auto Rejected = Call(Method, Params, true, nullptr, Overrides);
				TestEqual(TEXT("A mismatched routing header uses HeaderMismatch"), GetReplyObject(Rejected, TEXT("error"))->GetNumberField(TEXT("code")), -32020.0);
				Overrides[Header].Reset();
				TestEqual(TEXT("An empty routing header is rejected"), GetReplyObject(Call(Method, Params, true, nullptr, Overrides), TEXT("error"))->GetNumberField(TEXT("code")), -32020.0);
			}
		}
		TestEqual(TEXT("Rejected requests cannot cancel queued work"), GetReplyObject(Get(TaskId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("working")));
		TestEqual(TEXT("Routing validation executes no tool"), Executions, 0);
		TestEqual(TEXT("Routing validation calls no cancellation"), Cancellations, 0);
	});

	It("validates mirrored tool parameters before allocating task state", [this]()
	{
		Tool->InputSchema = FMockModelContextProtocolTool::MakeTestInputSchema({ { TEXT("target"), TEXT("string") } });
		Tool->InputSchema->GetObjectField(TEXT("properties"))->GetObjectField(TEXT("target"))->SetStringField(TEXT("x-mcp-header"), TEXT("Target"));
		auto Arguments = MakeShared<FJsonObject>();
		Arguments->SetStringField(TEXT("target"), TEXT("expected"));
		auto Params = MakeShared<FJsonObject>();
		Params->SetStringField(TEXT("name"), Tool->Name);
		Params->SetObjectField(TEXT("arguments"), Arguments);
		TestEqual(TEXT("A missing parameter header is rejected"), GetReplyObject(Call(TEXT("tools/call"), Params), TEXT("error"))->GetNumberField(TEXT("code")), -32020.0);
		TestEqual(TEXT("Header rejection allocates no task"), FServerAccessor::GetTaskRecordCount(*Server), 0);
		TestEqual(TEXT("Header rejection executes no tool"), Executions, 0);
		TMap<FString, TArray<FString>> Headers;
		Headers.Add(TEXT("Mcp-Param-Target"), { TEXT("expected") });
		TestEqual(TEXT("A matching parameter header admits one task"), GetReplyObject(Call(TEXT("tools/call"), Params, true, nullptr, Headers), TEXT("result"))->GetStringField(TEXT("resultType")), FString(TEXT("task")));
		TestEqual(TEXT("A valid task waits for its ordinary tick"), Executions, 0);
		TestEqual(TEXT("A valid call allocates exactly one record"), FServerAccessor::GetTaskRecordCount(*Server), 1);
	});

	It("ends old recovery and observers on an in-place server restart", [this]()
	{
		AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, 2);
		AddExpectedError(TEXT("stopping first"), EAutomationExpectedErrorFlags::Contains, 1);
		const uint32 FirstPort = Tests::StartOnAvailablePort(*Server, TEXT("/mcp-tasks-first"));
		if (!TestTrue(TEXT("The first server run starts"), FirstPort != 0)) { return; }
		ON_SCOPE_EXIT { FHttpServerModule::Get().StopListener(FirstPort); };
		Tool->bDeferCompletion = true;
		const FString StartedId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		const FString QueuedId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		auto OldStream = Listen({ StartedId, QueuedId });
		if (!OldStream.IsValid()) { return; }
		Dequeue(*OldStream);
		const uint32 SecondPort = Tests::StartOnAvailablePort(*Server, TEXT("/mcp-tasks-second"));
		if (!TestTrue(TEXT("The replacement run starts"), SecondPort != 0)) { return; }
		ON_SCOPE_EXIT { FHttpServerModule::Get().StopListener(SecondPort); };
		TestNotEqual(TEXT("Restart uses a different port"), SecondPort, FirstPort);
		TestEqual(TEXT("Restart cancels only started work once"), Cancellations, 1);
		TestTrue(TEXT("Restart ends the old observer"), OldStream->StreamingBodyComplete->Load(EMemoryOrder::Relaxed));
		TestTrue(TEXT("The old started task is unavailable"), HasReplyField(Get(StartedId), TEXT("error")));
		TestTrue(TEXT("The old queued task is unavailable"), HasReplyField(Get(QueuedId), TEXT("error")));
		const FString NewId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("Only old started work and new work reach the tool"), Tool->DeferredCompletions.Num(), 2);
		Tool->CompleteDeferredByOrder(0);
		TestEqual(TEXT("The old callback cannot change new work"), GetReplyObject(Get(NewId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("working")));
		TestEqual(TEXT("Only new callback ownership remains"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations + 1);
		Tool->CompleteDeferredByOrder(1);
		TestEqual(TEXT("New work completes independently"), GetReplyObject(Get(NewId), TEXT("result"))->GetStringField(TEXT("status")), FString(TEXT("completed")));
		Create();
		FServerAccessor::Tick(*Server, 0.016f);
		Server->Stop();
		Server->Stop();
		Server.Reset();
		TestEqual(TEXT("Repeated Stop and destruction cancel restarted work once"), Cancellations, 2);
		Tool->CompleteDeferredByOrder(2);
		TestEqual(TEXT("Restarted callback ownership drains after destruction"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations);
	});

	It("preserves recovery when listener acquisition refuses a restart", [this]()
	{
		AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("Invalid HTTP listener port"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("MCP server listener could not start on port"), EAutomationExpectedErrorFlags::Contains, 1);
		const uint32 TestPort = Tests::StartOnAvailablePort(*Server, TEXT("/mcp-tasks-refused"));
		if (!TestTrue(TEXT("The original listener starts"), TestPort != 0)) { return; }
		ON_SCOPE_EXIT { Server->Stop(); FHttpServerModule::Get().StopListener(TestPort); };
		if (!TestTrue(TEXT("The original server run starts"), Server->IsRunning())) { return; }
		Tool->bDeferCompletion = true;
		const FString StartedId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		const FString QueuedId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		Server->Start(65536, TEXT("/mcp-tasks-invalid-port"));
		TestTrue(TEXT("A refused acquisition preserves the old listener"), Server->IsRunning());
		TestEqual(TEXT("The original port remains active"), Server->GetPort(), TestPort);
		TestEqual(TEXT("A refused restart cancels no tool"), Cancellations, 0);
		TestTrue(TEXT("The started handle survives the refusal"), HasReplyField(Get(StartedId), TEXT("result")));
		TestTrue(TEXT("The queued handle survives the refusal"), HasReplyField(Get(QueuedId), TEXT("result")));
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("Both accepted calls start exactly once"), Tool->DeferredCompletions.Num(), 2);
	});

	It("ends task ownership when replacement route binding fails", [this]()
	{
		AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, 2);
		AddExpectedError(TEXT("stopping first"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("MCP server could not bind all routes"), EAutomationExpectedErrorFlags::Contains, 1);
		FModelContextProtocolServer RouteOwner;
		const uint32 OccupiedPort = Tests::StartOnAvailablePort(RouteOwner, TEXT("/mcp-tasks-occupied"));
		if (!TestTrue(TEXT("The route owner listener starts"), OccupiedPort != 0)) { return; }
		ON_SCOPE_EXIT { RouteOwner.Stop(); FHttpServerModule::Get().StopListener(OccupiedPort); };
		const uint32 OldPort = Tests::StartOnAvailablePort(*Server, TEXT("/mcp-tasks-old"));
		if (!TestTrue(TEXT("The first listener starts"), OldPort != 0)) { return; }
		ON_SCOPE_EXIT { Server->Stop(); FHttpServerModule::Get().StopListener(OldPort); };
		Tool->bDeferCompletion = true;
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		Server->Start(OccupiedPort, TEXT("/mcp-tasks-occupied"));
		TestFalse(TEXT("A route conflict leaves no replacement server"), Server->IsRunning());
		TestTrue(TEXT("The previous route owner remains running"), RouteOwner.IsRunning());
		TestTrue(TEXT("Route failure ends old recovery"), HasReplyField(Get(TaskId), TEXT("error")));
		TestEqual(TEXT("Route failure cancels started work once"), Cancellations, 1);
		TestEqual(TEXT("The old callback keeps its invocation owner"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations + 1);
		Tool->CompleteDeferredByOrder(0);
		TestEqual(TEXT("Late completion releases the old invocation"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations);
	});

	It("drains deferred cancellation during Stop inside a slow task", [this]()
	{
		if (!GIsEditor || IsRunningCommandlet()) { AddInfo(TEXT("Interactive slow-task admission requires an editor process")); return; }
		Tool->bDeferCompletion = true;
		const FString StartedId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		const FString QueuedId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		{
			FScopedSlowTask SlowTask(1.0f);
			Cancel(StartedId);
			FServerAccessor::Tick(*Server, 0.016f);
			TestEqual(TEXT("The ordinary blocked tick defers cancellation"), Cancellations, 0);
			Server->Stop();
			Server->Stop();
			TestEqual(TEXT("Stop drains the deferred cancellation once"), Cancellations, 1);
			TestEqual(TEXT("Stop never starts the queued task"), Tool->DeferredCompletions.Num(), 1);
		}
		TestTrue(TEXT("Stop removes queued recovery"), HasReplyField(Get(QueuedId), TEXT("error")));
		Tool->CompleteDeferredByOrder(0);
		TestEqual(TEXT("Late completion drains invocation ownership"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations);
	});

	It("does not repeat a cancellation already issued before Stop", [this]()
	{
		Tool->bDeferCompletion = true;
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		FServerAccessor::Tick(*Server, 0.016f);
		Cancel(TaskId);
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("The ordinary tick issues cancellation once"), Cancellations, 1);
		Server->Stop();
		Server->Stop();
		TestEqual(TEXT("Stop preserves the cancellation state"), Cancellations, 1);
		Tool->CompleteDeferredByOrder(0);
		TestEqual(TEXT("Completion releases the detached invocation"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations);
	});

	It("retains removal failure and releases capacity without executing the removed tool", [this]()
	{
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		auto Stream = Listen({ TaskId });
		if (!Stream.IsValid()) { return; }
		Dequeue(*Stream);
		IModelContextProtocolModule::GetChecked().RemoveTool(Tool.ToSharedRef());
		FServerAccessor::Tick(*Server, 0.016f);
		TestEqual(TEXT("Removal prevents tool execution"), Executions, 0);
		TestEqual(TEXT("Removal releases the execution slot"), FServerAccessor::GetUnfinishedTaskCount(*Server), 0);
		TestEqual(TEXT("Removal releases invocation ownership"), FServerAccessor::GetUnfinishedToolInvocationCount(), InitialInvocations);
		const auto Task = GetReplyObject(Get(TaskId), TEXT("result"));
		TestEqual(TEXT("Removal retains failed state"), Task->GetStringField(TEXT("status")), FString(TEXT("failed")));
		TestEqual(TEXT("Removal retains ordinary unknown-tool code"), GetReplyObject(Task, TEXT("error"))->GetNumberField(TEXT("code")), -32602.0);
		TestEqual(TEXT("The failure message identifies the removed tool"), Task->GetStringField(TEXT("statusMessage")), GetReplyObject(Task, TEXT("error"))->GetStringField(TEXT("message")));
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Notification = Dequeue(*Stream);
		if (Notification.IsValid())
		{
			TestEqual(TEXT("Observers see the retained removal failure"), GetReplyObject(Notification, TEXT("params"))->GetStringField(TEXT("status")), FString(TEXT("failed")));
			TestEqual(TEXT("Observers receive the same removal failure message"), GetReplyObject(Notification, TEXT("params"))->GetStringField(TEXT("statusMessage")), Task->GetStringField(TEXT("statusMessage")));
		}
		Now += FTimespan::FromHours(1) - FTimespan::FromMilliseconds(1);
		TestTrue(TEXT("Removal failure remains recoverable until expiry"), HasReplyField(Get(TaskId), TEXT("result")));
		Now += FTimespan::FromMilliseconds(1);
		TestTrue(TEXT("Removal failure expires at its advertised boundary"), HasReplyField(Get(TaskId), TEXT("error")));
		IModelContextProtocolModule::GetChecked().AddTool(Tool.ToSharedRef());
	});

	It("retains invalid tool output as a protocol failure", [this]()
	{
		Tool->RunFunction = [this](const auto&)
		{
			++Executions;
			FModelContextProtocolToolResult Result;
			Result.JsonObject = MakeShared<FJsonObject>();
			Result.JsonObject->SetStringField(TEXT("content"), TEXT("invalid content array"));
			return Result;
		};
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		auto Stream = Listen({ TaskId });
		if (!Stream.IsValid()) { return; }
		Dequeue(*Stream);
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Task = GetReplyObject(Get(TaskId), TEXT("result"));
		TestEqual(TEXT("Invalid output fails the task"), Task->GetStringField(TEXT("status")), FString(TEXT("failed")));
		TestEqual(TEXT("Invalid output retains InternalError"), GetReplyObject(Task, TEXT("error"))->GetNumberField(TEXT("code")), -32603.0);
		TestEqual(TEXT("The failure message describes the invalid output"), Task->GetStringField(TEXT("statusMessage")), FString(TEXT("Invalid MCP result object")));
		TestEqual(TEXT("Invalid output releases execution capacity"), FServerAccessor::GetUnfinishedTaskCount(*Server), 0);
		FServerAccessor::Tick(*Server, 0.016f);
		const auto Notification = Dequeue(*Stream);
		if (Notification.IsValid())
		{
			TestEqual(TEXT("Observers receive the protocol failure"), GetReplyObject(GetReplyObject(Notification, TEXT("params")), TEXT("error"))->GetNumberField(TEXT("code")), -32603.0);
			TestEqual(TEXT("Observers receive the same invalid-output failure message"), GetReplyObject(Notification, TEXT("params"))->GetStringField(TEXT("statusMessage")), Task->GetStringField(TEXT("statusMessage")));
		}
		Get(TaskId);
		TestEqual(TEXT("Polling invalid output cannot repeat execution"), Executions, 1);
	});
	It("delivers terminal task state under continuous catalog and resource changes", [this]()
	{
		auto Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
		const FString Uri = TEXT("unreal://test/task-fairness");
		Provider->AddTextResource(Uri, TEXT("fair delivery"));
		auto& Module = IModelContextProtocolModule::GetChecked();
		Module.AddResourceProvider(Provider);
		ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
		const FString TaskId = GetReplyObject(Create(), TEXT("result"))->GetStringField(TEXT("taskId"));
		auto Stream = Listen({ TaskId }, {}, true);
		if (!Stream.IsValid()) { return; }
		Dequeue(*Stream);
		TSet<FString> Received;
		for (int32 Tick = 0; Tick < 3; ++Tick)
		{
			Server->ScheduleToolsListChangedBroadcast();
			FServerAccessor::ScheduleResourceChanged(*Server, Uri);
			FServerAccessor::Tick(*Server, 0.016f);
			const auto Notification = Dequeue(*Stream);
			if (!Notification.IsValid()) { return; }
			const FString Method = Notification->GetStringField(TEXT("method"));
			Received.Add(Method);
			if (Method == TEXT("notifications/tasks"))
			{
				TestEqual(TEXT("Task delivery includes the terminal state"), GetReplyObject(Notification, TEXT("params"))->GetStringField(TEXT("status")), FString(TEXT("completed")));
			}
			TestTrue(TEXT("Each publication retains at most one queue slot"), Stream->StreamingBodyQueue->IsEmpty());
		}
		TestEqual(TEXT("Three ticks serve all competing notification kinds"), Received.Num(), 3);
		TestTrue(TEXT("Continuous catalog changes do not starve tasks"), Received.Contains(TEXT("notifications/tasks")));
		TestTrue(TEXT("Task publication does not starve resource changes"), Received.Contains(TEXT("notifications/resources/updated")));
		TestTrue(TEXT("Task publication does not starve catalog changes"), Received.Contains(TEXT("notifications/tools/list_changed")));
	});
}

#endif
