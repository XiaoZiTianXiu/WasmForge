// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolServerAccessor.h"
#include "ModelContextProtocolSettings.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HttpServerRequest.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tasks/Task.h"
#include "ToolsetRegistry/ToolCallContext.h"
#include "ToolsetRegistry/Toolset.h"
#include "ToolsetRegistry/ToolsetRegistry.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::ModelContextProtocol::Tests
{
	class FCancellationTestToolset : public UE::ToolsetRegistry::FToolset
	{
	public:
		TArray<UE::ToolsetRegistry::FToolCancellationToken> Tokens;
		TArray<TSharedRef<TPromise<TValueOrError<FString, FString>>>> Completions;

		virtual FString GetToolsetName() const override { return TEXT("McpCancellationTest"); }
		virtual FString GetToolsetVersion() const override { return TEXT("1.0"); }
		virtual FString GetToolsetDescription() const override { return TEXT("Retains cancellation tokens until test completion."); }

		void CompleteAll()
		{
			for (const TSharedRef<TPromise<TValueOrError<FString, FString>>>& Completion : Completions)
			{
				Completion->EmplaceValue(MakeValue(FString(TEXT("{}"))));
			}
			Completions.Reset();
		}

	protected:
		virtual TFuture<TValueOrError<FString, FString>> ExecuteToolInternal(const FString& ToolName, const FString& JsonInput, UE::ToolsetRegistry::FToolCallContext Context) override
		{
			Tokens.Add(Context.CancellationToken);
			const TSharedRef<TPromise<TValueOrError<FString, FString>>> Completion = MakeShared<TPromise<TValueOrError<FString, FString>>>();
			Completions.Add(Completion);
			return Completion->GetFuture();
		}

		virtual UE::ToolsetRegistry::FToolsetJsonSchema GetJsonSchemaInternal() const override
		{
			const TSharedRef<FJsonObject> Tool = MakeShared<FJsonObject>();
			Tool->SetStringField(TEXT("name"), GetToolsetName() + TEXT(".Wait"));
			const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
			Schema->SetStringField(TEXT("name"), GetToolsetName());
			Schema->SetArrayField(TEXT("tools"), {MakeShared<FJsonValueObject>(Tool)});
			return UE::ToolsetRegistry::FToolsetJsonSchema(Schema);
		}
	};
}

BEGIN_DEFINE_SPEC(FModelContextProtocolToolsetCancellationTests, "AIAssistant.ModelContextProtocol.ToolsetCancellation", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolToolsetCancellationTests)

void FModelContextProtocolToolsetCancellationTests::Define()
{
	for (const bool bWrapped : {false, true})
	{
		It(bWrapped ? TEXT("signals only the disconnected toolset invocation through call_tool") : TEXT("signals only the disconnected toolset invocation through a native adapter"), [this, bWrapped]()
		{
			using namespace UE::ModelContextProtocol;
			UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			if (!TestNotNull("The toolset registry is available", Registry))
			{
				return;
			}
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bPreviousToolSearch = Settings->bEnableToolSearch;
			Settings->bEnableToolSearch = bWrapped;
			OnToolSearchEnabledChanged().Broadcast();
			ON_SCOPE_EXIT
			{
				Settings->bEnableToolSearch = bPreviousToolSearch;
				OnToolSearchEnabledChanged().Broadcast();
			};
			const TSharedRef<Tests::FCancellationTestToolset> Toolset = MakeShared<Tests::FCancellationTestToolset>();
			if (!TestTrue("The test toolset registered", Registry->RegisterToolset(Toolset)))
			{
				return;
			}
			ON_SCOPE_EXIT { Registry->UnregisterToolset(Toolset); };
			FModelContextProtocolServer Server;
			ON_SCOPE_EXIT { Toolset->CompleteAll(); };
			const TSharedRef<FModelContextProtocolSession> FirstSession = FServerAccessor::AddInitializedSession(Server, TEXT("toolset-first"));
			const TSharedRef<FModelContextProtocolSession> SecondSession = FServerAccessor::AddInitializedSession(Server, TEXT("toolset-second"));
			const TSharedPtr<FJsonValue> ClientId = MakeShared<FJsonValueNumber>(1);
			const TSharedPtr<FJsonObject> Arguments = MakeShared<FJsonObject>();
			if (bWrapped)
			{
				Arguments->SetStringField(TEXT("toolset_name"), Toolset->GetToolsetName());
				Arguments->SetStringField(TEXT("tool_name"), TEXT("Wait"));
			}
			const FString ToolName = bWrapped ? TEXT("call_tool") : Toolset->GetToolsetName() + TEXT(".Wait");
			TSharedPtr<FHttpConnectionLiveness> Disconnected = MakeShared<FHttpConnectionLiveness>();
			FHttpServerRequest SecondRequest;
			SecondRequest.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(Disconnected);
			FServerAccessor::RunToolCall(Server, FirstSession, ClientId, ToolName, FHttpServerRequest(), Arguments);
			FServerAccessor::RunToolCall(Server, SecondSession, ClientId, ToolName, SecondRequest, Arguments);
			if (!TestEqual("Both calls reached the toolset", Toolset->Tokens.Num(), 2) || !TestTrue("Both calls received cancellation tokens", Toolset->Tokens[0].IsValid() && Toolset->Tokens[1].IsValid()))
			{
				return;
			}
			TestFalse("The first token starts uncancelled", Toolset->Tokens[0]->IsCanceled());
			TestFalse("The second token starts uncancelled", Toolset->Tokens[1]->IsCanceled());
			Disconnected.Reset();
			FServerAccessor::Tick(Server, 0.016f);
			TestFalse("The connected session's token remains uncancelled", Toolset->Tokens[0]->IsCanceled());
			TestTrue("The disconnected session's token is cancelled", Toolset->Tokens[1]->IsCanceled());
			TestEqual("The disconnected invocation awaits completion", SecondSession->RequestState.CancelledRequestsPendingCompletion.Num(), 1);
			Toolset->CompleteAll();
			TestTrue("The first request completed normally", FirstSession->RequestState.ActiveRequests.IsEmpty());
			TestTrue("The disconnected request retired", SecondSession->RequestState.ActiveRequests.IsEmpty());
			TestTrue("Completion drained the cancellation marker", SecondSession->RequestState.CancelledRequestsPendingCompletion.IsEmpty());
		});

		It(bWrapped ? TEXT("Sessionless: signals only the disconnected toolset invocation through call_tool") : TEXT("Sessionless: signals only the disconnected toolset invocation through a native adapter"), [this, bWrapped]()
		{
			using namespace UE::ModelContextProtocol;
			UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			if (!TestNotNull("The toolset registry is available", Registry))
			{
				return;
			}
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bPreviousToolSearch = Settings->bEnableToolSearch;
			Settings->bEnableToolSearch = bWrapped;
			OnToolSearchEnabledChanged().Broadcast();
			ON_SCOPE_EXIT
			{
				Settings->bEnableToolSearch = bPreviousToolSearch;
				OnToolSearchEnabledChanged().Broadcast();
			};
			const TSharedRef<Tests::FCancellationTestToolset> Toolset = MakeShared<Tests::FCancellationTestToolset>();
			if (!TestTrue("The test toolset registered", Registry->RegisterToolset(Toolset)))
			{
				return;
			}
			ON_SCOPE_EXIT { Registry->UnregisterToolset(Toolset); };
			int32 ConnectedResponseCount = 0;
			int32 DisconnectedResponseCount = 0;
			FModelContextProtocolServer Server;
			ON_SCOPE_EXIT { Toolset->CompleteAll(); };
			const TSharedPtr<FJsonValue> ClientId = MakeShared<FJsonValueNumber>(1);
			const TSharedPtr<FJsonObject> Arguments = MakeShared<FJsonObject>();
			if (bWrapped)
			{
				Arguments->SetStringField(TEXT("toolset_name"), Toolset->GetToolsetName());
				Arguments->SetStringField(TEXT("tool_name"), TEXT("Wait"));
			}
			const FString ToolName = bWrapped ? TEXT("call_tool") : Toolset->GetToolsetName() + TEXT(".Wait");
			TSharedPtr<FHttpConnectionLiveness> Disconnected = MakeShared<FHttpConnectionLiveness>();
			FHttpServerRequest SecondRequest;
			SecondRequest.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(Disconnected);
			FServerAccessor::RunToolCall(Server, nullptr, ClientId, ToolName, FHttpServerRequest(), Arguments, [&ConnectedResponseCount](TUniquePtr<FHttpServerResponse>&&) { ++ConnectedResponseCount; });
			FServerAccessor::RunToolCall(Server, nullptr, ClientId, ToolName, SecondRequest, Arguments, [&DisconnectedResponseCount](TUniquePtr<FHttpServerResponse>&&) { ++DisconnectedResponseCount; });
			if (!TestEqual("Both calls reached the toolset", Toolset->Tokens.Num(), 2) || !TestTrue("Both calls received cancellation tokens", Toolset->Tokens[0].IsValid() && Toolset->Tokens[1].IsValid()))
			{
				return;
			}
			TestFalse("The first token starts uncancelled", Toolset->Tokens[0]->IsCanceled());
			TestFalse("The second token starts uncancelled", Toolset->Tokens[1]->IsCanceled());
			TestEqual("Both sessionless invocations are active", FServerAccessor::GetSessionlessActiveRequestCount(Server), 2);
			Disconnected.Reset();
			FServerAccessor::Tick(Server, 0.016f);
			TestFalse("The connected invocation's token remains uncancelled", Toolset->Tokens[0]->IsCanceled());
			TestTrue("The disconnected invocation's token is cancelled", Toolset->Tokens[1]->IsCanceled());
			TestEqual("Only the connected sessionless invocation remains active", FServerAccessor::GetSessionlessActiveRequestCount(Server), 1);
			TestEqual("The connected invocation waits for its result", ConnectedResponseCount, 0);
			const int32 DisconnectedResponsesBeforeCompletion = DisconnectedResponseCount;
			Toolset->CompleteAll();
			TestEqual("The connected invocation writes one result", ConnectedResponseCount, 1);
			TestEqual("The disconnected invocation writes no late result", DisconnectedResponseCount, DisconnectedResponsesBeforeCompletion);
			TestEqual("Completion retires the connected sessionless invocation", FServerAccessor::GetSessionlessActiveRequestCount(Server), 0);
		});
	}
}

#endif
