// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IModelContextProtocolModule.h"
#include "ModelContextProtocol.h"
#include "ModelContextProtocolAnalytics.h"
#include "ModelContextProtocolTestUtilities.h"
#include "Mocks/MockAnalyticsProviderET.h"
#include "Mocks/MockModelContextProtocolTool.h"

#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_EDITOR
#include "Editor.h"
#include "ModelContextProtocolToolSearch.h"
#include "ModelContextProtocolSettings.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "ToolsetRegistry/ToolsetRegistrySubsystem.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "Mocks/MockToolsetDefinition.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

// Qualified tool names follow the pattern: {ModuleName}.{ClassName}.{FunctionName}
static const FString MockToolsetName = TEXT("ModelContextProtocolEditorTests.MockToolsetDefinition");
static const FString GreetToolName = MockToolsetName + TEXT(".Greet");
static const FString AddToolName = MockToolsetName + TEXT(".Add");
static const FString GreetBareName = TEXT("Greet");
static const FString ListToolsetsToolName = UE::ModelContextProtocol::ListToolsetsName;
static const FString DescribeToolsetsToolName = UE::ModelContextProtocol::DescribeToolsetsName;
static const FString CallToolToolName = UE::ModelContextProtocol::CallToolName;

// Returns "true", "false", or "absent" for a boolean MCP hint in a tools/list entry.
static FString GetToolHint(const TSharedPtr<FJsonObject>& Tool, const TCHAR* Hint)
{
	const TSharedPtr<FJsonObject>* Annotations = nullptr;
	bool bValue = false;
	if (!Tool->TryGetObjectField(TEXT("annotations"), Annotations) || !(*Annotations)->TryGetBoolField(Hint, bValue))
	{
		return TEXT("absent");
	}
	return bValue ? TEXT("true") : TEXT("false");
}

static const FString AttributedOnlyToolsetName = TEXT("ModelContextProtocolEditorTestsAttributedOnly");
static const FString AttributedOnlyToolName = AttributedOnlyToolsetName + TEXT(".Inspect");

// A toolset that answers only for the host that dispatched the call. Registered alongside the mock so the tests below can tell what this server offers its clients from what the registry merely holds.
class FAttributedOnlyToolset : public UE::ToolsetRegistry::FToolset
{
public:
	virtual FString GetToolsetName() const override { return AttributedOnlyToolsetName; }
	virtual FString GetToolsetVersion() const override { return TEXT("1.0"); }
	virtual FString GetToolsetDescription() const override { return TEXT("Answers only for the host that dispatched the call."); }
	virtual bool AnswersUnattributedCalls() const override { return false; }

protected:
	virtual TFuture<TValueOrError<FString, FString>> ExecuteToolInternal(const FString&, const FString&, UE::ToolsetRegistry::FToolCallContext) override
	{
		return MakeFulfilledPromise<TValueOrError<FString, FString>>(MakeError(FString(TEXT("This tool only runs as part of its host's tool call.")))).GetFuture();
	}

	virtual UE::ToolsetRegistry::FToolsetJsonSchema GetJsonSchemaInternal() const override
	{
		TSharedRef<FJsonObject> InputSchema = MakeShared<FJsonObject>();
		InputSchema->SetStringField(TEXT("type"), TEXT("object"));
		InputSchema->SetObjectField(TEXT("properties"), MakeShared<FJsonObject>());

		// Fully formed, not just enough for this spec. The registry is the editor's global
		// one, so registering fires OnToolsetRegistered and any open assistant rebuilds its
		// agent environment from it - and the service rejects the whole environment schema
		// if a toolset in it is missing these, which would take every toolset down for the
		// agent, not just this one.
		TSharedRef<FJsonObject> OutputSchema = MakeShared<FJsonObject>();
		OutputSchema->SetStringField(TEXT("type"), TEXT("object"));

		TSharedRef<FJsonObject> Annotations = MakeShared<FJsonObject>();
		Annotations->SetStringField(TEXT("accessMode"), TEXT("read"));

		TSharedRef<FJsonObject> Tool = MakeShared<FJsonObject>();
		Tool->SetStringField(TEXT("name"), AttributedOnlyToolName);
		Tool->SetStringField(TEXT("description"), TEXT("Reports what the dispatching host has in flight."));
		Tool->SetObjectField(TEXT("inputSchema"), InputSchema);
		Tool->SetObjectField(TEXT("outputSchema"), OutputSchema);
		Tool->SetObjectField(TEXT("annotations"), Annotations);

		TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("name"), GetToolsetName());
		Schema->SetStringField(TEXT("version"), GetToolsetVersion());
		Schema->SetStringField(TEXT("description"), GetToolsetDescription());
		Schema->SetArrayField(TEXT("tools"), {MakeShared<FJsonValueObject>(Tool)});
		return UE::ToolsetRegistry::FToolsetJsonSchema(Schema);
	}
};

BEGIN_DEFINE_SPEC(FModelContextProtocolToolsetRegistryTests, "AIAssistant.ModelContextProtocol.ToolsetRegistry", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	FString SessionId;
	TUniquePtr<UE::ModelContextProtocol::Tests::FModelContextProtocolServerGuard> ServerGuard;
	bool bSavedEnableToolSearch = false;
	TSharedPtr<FMockAnalyticsProviderET> MockAnalyticsProvider;
	TSharedPtr<IAnalyticsProviderET> PreviousAnalyticsProvider;
	TSharedPtr<FAttributedOnlyToolset> AttributedOnlyToolset;

	int32 CountRecordedToolCallEvents(const FString& QualifiedToolName) const
	{
		const FString ExpectedToolNameHash = UE::ModelContextProtocol::Analytics::HashToolIdentifier(QualifiedToolName);
		int32 Count = 0;
		for (const FMockAnalyticsProviderET::FRecordedEvent& Event : MockAnalyticsProvider->RecordedEvents)
		{
			if (!Event.EventName.EndsWith(TEXT(".ToolCall")) && Event.EventName != TEXT("ToolCall"))
			{
				continue;
			}
			if (const FAnalyticsEventAttribute* Hash = MockAnalyticsProvider->FindAttribute(Event, TEXT("ToolNameHash"));
				Hash && Hash->GetValue() == ExpectedToolNameHash)
			{
				++Count;
			}
		}
		return Count;
	}

	void SendJsonRpcRequest(const TSharedRef<FJsonObject>& JsonRpcBody, const TFunction<void(FHttpResponsePtr, bool)>& OnComplete, const FString& InSessionId = FString())
	{
		if (ServerGuard->GetUrl().IsEmpty())
		{
			OnComplete(nullptr, false);
			return;
		}
		FHttpModule& HttpModule = FHttpModule::Get();
		TSharedRef<IHttpRequest> HttpRequest = HttpModule.CreateRequest();
		HttpRequest->SetURL(ServerGuard->GetUrl());
		HttpRequest->SetVerb(TEXT("POST"));
		HttpRequest->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
		if (!InSessionId.IsEmpty())
		{
			HttpRequest->SetHeader(TEXT("Mcp-Session-Id"), InSessionId);
		}
		HttpRequest->SetContentAsString(UE::ModelContextProtocol::Tests::JsonObjectToString(JsonRpcBody));
		HttpRequest->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnectedSuccessfully)
		{
			OnComplete(Response, bConnectedSuccessfully);
		});
		HttpRequest->ProcessRequest();
	}


	void InitializeSession(const FDoneDelegate& Done)
	{
		using namespace UE::ModelContextProtocol::Tests;

		TSharedRef<FJsonObject> InitParams = MakeShared<FJsonObject>();
		InitParams->SetStringField(TEXT("protocolVersion"), UE::ModelContextProtocol::ProtocolVersion);
		TSharedRef<FJsonObject> ClientInfo = MakeShared<FJsonObject>();
		ClientInfo->SetStringField(TEXT("name"), TEXT("TestClient"));
		ClientInfo->SetStringField(TEXT("version"), TEXT("1.0"));
		InitParams->SetObjectField(TEXT("clientInfo"), ClientInfo);
		InitParams->SetObjectField(TEXT("capabilities"), MakeShared<FJsonObject>());

		TSharedRef<FJsonObject> InitRequest = MakeJsonRpcRequest(TEXT("initialize"), MakeShared<FJsonValueNumber>(1), InitParams);
		SendJsonRpcRequest(InitRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
		{
			if (Response.IsValid())
			{
				SessionId = Response->GetHeader(TEXT("Mcp-Session-Id"));

				TSharedRef<FJsonObject> InitializedNotification = UE::ModelContextProtocol::Tests::MakeJsonRpcNotification(TEXT("notifications/initialized"));
				SendJsonRpcRequest(InitializedNotification, [Done](FHttpResponsePtr, bool)
				{
					Done.Execute();
				}, SessionId);
			}
			else
			{
				Done.Execute();
			}
		});
	}

	void CleanupSession(const FDoneDelegate& Done)
	{
		if (SessionId.IsEmpty())
		{
			Done.Execute();
			return;
		}

		FHttpModule& HttpModule = FHttpModule::Get();
		TSharedRef<IHttpRequest> DeleteRequest = HttpModule.CreateRequest();
		DeleteRequest->SetURL(ServerGuard->GetUrl());
		DeleteRequest->SetVerb(TEXT("DELETE"));
		DeleteRequest->SetHeader(TEXT("Mcp-Session-Id"), SessionId);
		DeleteRequest->OnProcessRequestComplete().BindLambda([this, Done](FHttpRequestPtr, FHttpResponsePtr, bool)
		{
			SessionId.Reset();
			Done.Execute();
		});
		DeleteRequest->ProcessRequest();
	}

	// Builds a tools/call params object that dispatches a toolset tool through call_tool.
	TSharedRef<FJsonObject> MakeExecuteToolCallParams(const FString& ToolsetName, const FString& BareToolName, const TSharedPtr<FJsonObject>& ToolArguments)
	{
		TSharedRef<FJsonObject> ExecuteArgs = MakeShared<FJsonObject>();
		if (!ToolsetName.IsEmpty())
		{
			ExecuteArgs->SetStringField(TEXT("toolset_name"), ToolsetName);
		}
		ExecuteArgs->SetStringField(TEXT("tool_name"), BareToolName);
		if (ToolArguments.IsValid())
		{
			ExecuteArgs->SetObjectField(TEXT("arguments"), ToolArguments.ToSharedRef());
		}

		TSharedRef<FJsonObject> CallParams = MakeShared<FJsonObject>();
		CallParams->SetStringField(TEXT("name"), CallToolToolName);
		CallParams->SetObjectField(TEXT("arguments"), ExecuteArgs);
		return CallParams;
	}

	void ConfigureMode(bool bEnableToolSearch)
	{
		UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
		bSavedEnableToolSearch = Settings->bEnableToolSearch;
		Settings->bEnableToolSearch = bEnableToolSearch;
		UToolsetRegistry::RegisterToolsetClass(UMockToolsetDefinition::StaticClass());
		// Registered before the refresh below, which is what reads the registry to decide what to offer.
		if (UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get())
		{
			AttributedOnlyToolset = MakeShared<FAttributedOnlyToolset>();
			TestTrue("Attributed-only toolset should register", Registry->RegisterToolset(AttributedOnlyToolset));
		}
		IModelContextProtocolModule::GetChecked().RefreshTools();
	}

	void RestoreMode()
	{
		GetMutableDefault<UModelContextProtocolSettings>()->bEnableToolSearch = bSavedEnableToolSearch;
		UToolsetRegistry::UnregisterToolsetClass(UMockToolsetDefinition::StaticClass());
		if (AttributedOnlyToolset)
		{
			if (UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get())
			{
				Registry->UnregisterToolset(AttributedOnlyToolset);
			}
			AttributedOnlyToolset.Reset();
		}
		IModelContextProtocolModule::GetChecked().RefreshTools();
	}
END_DEFINE_SPEC(FModelContextProtocolToolsetRegistryTests)

void FModelContextProtocolToolsetRegistryTests::Define()
{
	using namespace UE::ModelContextProtocol::Tests;

	BeforeEach([this]()
	{
		ServerGuard = MakeUnique<FModelContextProtocolServerGuard>();
		TestFalse(TEXT("MCP server should be running - FModelContextProtocolServerGuard failed to resolve a live URL"), ServerGuard->GetUrl().IsEmpty());
	});

	AfterEach([this]()
	{
		ServerGuard.Reset();
	});

	// ---- Tool search disabled: every toolset tool is registered as a native MCP tool at startup. ----
	Describe("With tool search disabled", [this]()
	{
		BeforeEach([this]()
		{
			SessionId.Reset();
			ConfigureMode(/*bEnableToolSearch=*/false);
		});

		AfterEach([this]()
		{
			RestoreMode();
		});

		It("should omit describe_tools in eager mode", [this]()
		{
			TestFalse("describe_tools is absent", IModelContextProtocolModule::GetChecked().FindTool(UE::ModelContextProtocol::DescribeToolsName).IsValid());
		});

		LatentIt("should include ToolsetRegistry tools in tools/list", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> ListRequest = MakeJsonRpcRequest(TEXT("tools/list"), MakeShared<FJsonValueNumber>(2));
				SendJsonRpcRequest(ListRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = UE::ModelContextProtocol::Tests::ParseJsonRpcResponse(Response);
						if (TestTrue("Should parse response", JsonResponse.IsValid()))
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								const TArray<TSharedPtr<FJsonValue>>* ToolsArray;
								if (TestTrue("Should have tools array", (*ResultObject)->TryGetArrayField(TEXT("tools"), ToolsArray)))
								{
									bool bFoundGreet = false;
									bool bFoundAdd = false;
									for (const TSharedPtr<FJsonValue>& ToolValue : *ToolsArray)
									{
										const TSharedPtr<FJsonObject>* ToolObject;
										if (ToolValue->TryGetObject(ToolObject))
										{
											FString ToolName;
											(*ToolObject)->TryGetStringField(TEXT("name"), ToolName);
											if (ToolName == GreetToolName)
											{
												bFoundGreet = true;
												FString ToolDescription;
												(*ToolObject)->TryGetStringField(TEXT("description"), ToolDescription);
												TestFalse("Greet tool should have a description", ToolDescription.IsEmpty());
												const TSharedPtr<FJsonObject>* InputSchemaField;
												TestTrue("Greet tool should have inputSchema", (*ToolObject)->TryGetObjectField(TEXT("inputSchema"), InputSchemaField));
												TestEqual("Execute tool readOnlyHint", GetToolHint(*ToolObject, TEXT("readOnlyHint")), TEXT("false"));
												TestEqual("Execute tool destructiveHint", GetToolHint(*ToolObject, TEXT("destructiveHint")), TEXT("absent"));
											}
											else if (ToolName == AddToolName)
											{
												bFoundAdd = true;
												const TSharedPtr<FJsonObject>* InputSchemaField;
												TestTrue("Add tool should have inputSchema", (*ToolObject)->TryGetObjectField(TEXT("inputSchema"), InputSchemaField));
												TestEqual("Read tool readOnlyHint", GetToolHint(*ToolObject, TEXT("readOnlyHint")), TEXT("true"));
												FString AccessMode;
												const TSharedPtr<FJsonObject>* Annotations = nullptr;
												if ((*ToolObject)->TryGetObjectField(TEXT("annotations"), Annotations))
												{
													(*Annotations)->TryGetStringField(TEXT("accessMode"), AccessMode);
												}
												TestEqual("accessMode kept", AccessMode, TEXT("read"));
											}
										}
									}
									TestTrue("Should find Greet tool from ToolsetRegistry", bFoundGreet);
									TestTrue("Should find Add tool from ToolsetRegistry", bFoundAdd);
								}
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should omit a toolset that answers only for its own host from tools/list", [this](const FDoneDelegate& Done)
		{
			// Its own test rather than an assertion inside the listing test above, so that it
			// reports on the filter alone and not on whether the mock toolset arrived.
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> ListRequest = MakeJsonRpcRequest(TEXT("tools/list"), MakeShared<FJsonValueNumber>(20));
				SendJsonRpcRequest(ListRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = UE::ModelContextProtocol::Tests::ParseJsonRpcResponse(Response);
						if (TestTrue("Should parse response", JsonResponse.IsValid()))
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								const TArray<TSharedPtr<FJsonValue>>* ToolsArray;
								if (TestTrue("Should have tools array", (*ResultObject)->TryGetArrayField(TEXT("tools"), ToolsArray)))
								{
									bool bFoundAttributedOnly = false;
									for (const TSharedPtr<FJsonValue>& ToolValue : *ToolsArray)
									{
										const TSharedPtr<FJsonObject>* ToolObject;
										if (ToolValue->TryGetObject(ToolObject))
										{
											FString ToolName;
											(*ToolObject)->TryGetStringField(TEXT("name"), ToolName);
											if (ToolName == AttributedOnlyToolName)
											{
												bFoundAttributedOnly = true;
											}
										}
									}
									TestFalse("Should omit a toolset that answers only for its own host", bFoundAttributedOnly);
								}
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should execute ToolsetRegistry tool via tools/call", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> ToolArguments = MakeShared<FJsonObject>();
				ToolArguments->SetStringField(TEXT("Name"), TEXT("World"));

				TSharedRef<FJsonObject> CallParams = MakeShared<FJsonObject>();
				CallParams->SetStringField(TEXT("name"), GreetToolName);
				CallParams->SetObjectField(TEXT("arguments"), ToolArguments);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(3), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						if (JsonResponse.IsValid())
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								const TArray<TSharedPtr<FJsonValue>>* ContentArray;
								if (TestTrue("Should have content", (*ResultObject)->TryGetArrayField(TEXT("content"), ContentArray))
									&& TestTrue("Content should have at least 1 element", ContentArray->Num() >= 1))
								{
									const TSharedPtr<FJsonObject>* ContentObject;
									if ((*ContentArray)[0]->TryGetObject(ContentObject))
									{
										FString Text;
										if ((*ContentObject)->TryGetStringField(TEXT("text"), Text))
										{
											TestTrue("Tool result should contain greeting", Text.Contains(TEXT("Hello, World!")));
										}
									}
								}
							}
						}
						else
						{
							int32 ResponseCode = Response->GetResponseCode();
							TestTrue("Should return success status for tool call", ResponseCode >= 200 && ResponseCode < 300);
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should execute ToolsetRegistry tool with numeric result via tools/call", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> ToolArguments = MakeShared<FJsonObject>();
				ToolArguments->SetNumberField(TEXT("A"), 3);
				ToolArguments->SetNumberField(TEXT("B"), 7);

				TSharedRef<FJsonObject> CallParams = MakeShared<FJsonObject>();
				CallParams->SetStringField(TEXT("name"), AddToolName);
				CallParams->SetObjectField(TEXT("arguments"), ToolArguments);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(4), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						if (JsonResponse.IsValid())
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								const TArray<TSharedPtr<FJsonValue>>* ContentArray;
								if (TestTrue("Should have content", (*ResultObject)->TryGetArrayField(TEXT("content"), ContentArray))
									&& TestTrue("Content should have at least 1 element", ContentArray->Num() >= 1))
								{
									const TSharedPtr<FJsonObject>* ContentObject;
									if ((*ContentArray)[0]->TryGetObject(ContentObject))
									{
										FString Text;
										if ((*ContentObject)->TryGetStringField(TEXT("text"), Text))
										{
											TestTrue("Result should contain the sum", Text.Contains(TEXT("10")));
										}
									}
								}
							}
						}
						else
						{
							int32 ResponseCode = Response->GetResponseCode();
							TestTrue("Should return success status for tool call", ResponseCode >= 200 && ResponseCode < 300);
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should deduplicate when MCP and ToolsetRegistry have same tool name", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				// Register a deprecated MCP tool with the same qualified name as a ToolsetRegistry tool.
				// AddTool() rejects duplicates at registration time, so the ToolsetRegistry adapter's
				// tool (already registered via BeforeEach) takes precedence.
				TSharedPtr<FMockModelContextProtocolTool> MockMcpTool = MakeShared<FMockModelContextProtocolTool>();
				MockMcpTool->Name = GreetToolName;
				MockMcpTool->Description = TEXT("Deprecated MCP version of Greet tool");
				MockMcpTool->InputSchema = FMockModelContextProtocolTool::MakeTestInputSchema({{TEXT("Name"), TEXT("string")}}, {TEXT("Name")});

				IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
				AddExpectedError(TEXT("is already registered"), EAutomationExpectedErrorFlags::Contains);
				TestFalse("Duplicate tool should be rejected by AddTool", Module.AddTool(MockMcpTool.ToSharedRef()));

				TSharedRef<FJsonObject> ListRequest = MakeJsonRpcRequest(TEXT("tools/list"), MakeShared<FJsonValueNumber>(5));
				SendJsonRpcRequest(ListRequest, [this, Done, MockMcpTool](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = UE::ModelContextProtocol::Tests::ParseJsonRpcResponse(Response);
						if (TestTrue("Should parse response", JsonResponse.IsValid()))
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								const TArray<TSharedPtr<FJsonValue>>* ToolsArray;
								if (TestTrue("Should have tools array", (*ResultObject)->TryGetArrayField(TEXT("tools"), ToolsArray)))
								{
									int32 GreetCount = 0;
									FString GreetDescription;
									for (const TSharedPtr<FJsonValue>& ToolValue : *ToolsArray)
									{
										const TSharedPtr<FJsonObject>* ToolObject;
										if (ToolValue->TryGetObject(ToolObject))
										{
											FString ToolName;
											(*ToolObject)->TryGetStringField(TEXT("name"), ToolName);
											if (ToolName == GreetToolName)
											{
												GreetCount++;
												(*ToolObject)->TryGetStringField(TEXT("description"), GreetDescription);
											}
										}
									}
									TestEqual("Should have exactly one Greet tool (deduplicated)", GreetCount, 1);
									TestFalse("ToolsetRegistry tool should take precedence (not the deprecated MCP version)", GreetDescription == TEXT("Deprecated MCP version of Greet tool"));
								}
							}
						}
					}

					CleanupSession(Done);
				}, SessionId);
			}));
		});
	});

	// ---- Tool search enabled: only meta-tools are registered; toolset tools are dispatched via call_tool. ----
	Describe("With tool search enabled", [this]()
	{
		BeforeEach([this]()
		{
			SessionId.Reset();
			ConfigureMode(/*bEnableToolSearch=*/true);
		});

		AfterEach([this]()
		{
			RestoreMode();
		});

		It("should describe dotted toolset names and preserve toolset visibility", [this]()
		{
			const TSharedPtr<IModelContextProtocolTool> Tool = IModelContextProtocolModule::GetChecked().FindTool(UE::ModelContextProtocol::DescribeToolsName);
			if (!TestTrue("describe_tools exists", Tool.IsValid()))
			{
				return;
			}
			const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
			Arguments->SetArrayField(TEXT("tool_names"), {MakeShared<FJsonValueString>(GreetToolName), MakeShared<FJsonValueString>(AttributedOnlyToolName), MakeShared<FJsonValueString>(TEXT("UnknownToolset.Missing"))});
			const FModelContextProtocolToolResult Result = Tool->Run(Arguments);
			const TArray<TSharedPtr<FJsonValue>>* Content = nullptr;
			if (!TestTrue("response contains text", Result.JsonObject.IsValid() && Result.JsonObject->TryGetArrayField(TEXT("content"), Content) && Content && Content->Num() == 1) || !Content)
			{
				return;
			}
			TSharedPtr<FJsonObject> Answer;
			if (!TestTrue("response parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create((*Content)[0]->AsObject()->GetStringField(TEXT("text"))), Answer) && Answer.IsValid()))
			{
				return;
			}
			const TSharedPtr<FJsonObject> Tools = Answer->GetObjectField(TEXT("tools"));
			if (TestTrue("dotted toolset resolves", Tools->HasField(GreetToolName)))
			{
				TestTrue("tool schema is complete", Tools->GetObjectField(GreetToolName)->HasField(TEXT("inputSchema")));
			}
			TestFalse("host-only tool stays hidden", Tools->HasField(AttributedOnlyToolName));
			TestTrue("host-only tool produces an error", Answer->GetObjectField(TEXT("errors"))->HasField(AttributedOnlyToolName));
			TestEqual("host-only tool uses the unavailable-tool error", Answer->GetObjectField(TEXT("errors"))->GetStringField(AttributedOnlyToolName), FString::Printf(TEXT("Tool '%s' not found."), *AttributedOnlyToolName));
			TestEqual("unknown tool uses the unavailable-tool error", Answer->GetObjectField(TEXT("errors"))->GetStringField(TEXT("UnknownToolset.Missing")), FString(TEXT("Tool 'UnknownToolset.Missing' not found.")));
		});

		LatentIt("should expose only meta-tools in tools/list (no toolset tools)", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> ListRequest = MakeJsonRpcRequest(TEXT("tools/list"), MakeShared<FJsonValueNumber>(10));
				SendJsonRpcRequest(ListRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = UE::ModelContextProtocol::Tests::ParseJsonRpcResponse(Response);
						if (TestTrue("Should parse response", JsonResponse.IsValid()))
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								const TArray<TSharedPtr<FJsonValue>>* ToolsArray;
								if (TestTrue("Should have tools array", (*ResultObject)->TryGetArrayField(TEXT("tools"), ToolsArray)))
								{
									bool bFoundListToolsets = false;
									bool bFoundDescribeToolsets = false;
									bool bFoundDescribeTools = false;
									bool bFoundCallTool = false;
									bool bFoundGreet = false;
									bool bFoundAdd = false;
									for (const TSharedPtr<FJsonValue>& ToolValue : *ToolsArray)
									{
										const TSharedPtr<FJsonObject>* ToolObject;
										if (ToolValue->TryGetObject(ToolObject))
										{
											FString ToolName;
											(*ToolObject)->TryGetStringField(TEXT("name"), ToolName);
											if (ToolName == ListToolsetsToolName || ToolName == DescribeToolsetsToolName || ToolName == UE::ModelContextProtocol::DescribeToolsName)
											{
												bFoundListToolsets |= ToolName == ListToolsetsToolName;
												bFoundDescribeToolsets |= ToolName == DescribeToolsetsToolName;
												bFoundDescribeTools |= ToolName == UE::ModelContextProtocol::DescribeToolsName;
												TestEqual(ToolName + TEXT(" readOnlyHint"), GetToolHint(*ToolObject, TEXT("readOnlyHint")), TEXT("true"));
											}
											else if (ToolName == CallToolToolName)
											{
												bFoundCallTool = true;
												TestEqual("call_tool readOnlyHint", GetToolHint(*ToolObject, TEXT("readOnlyHint")), TEXT("absent"));
											}
											else if (ToolName == GreetToolName) bFoundGreet = true;
											else if (ToolName == AddToolName) bFoundAdd = true;
										}
									}
									TestTrue("Should find list_toolsets tool", bFoundListToolsets);
									TestTrue("Should find describe_toolsets tool", bFoundDescribeToolsets);
									TestTrue("Should find describe_tools tool", bFoundDescribeTools);
									TestTrue("Should find call_tool tool", bFoundCallTool);
									TestFalse("Should NOT find Greet tool (toolset tools are not registered)", bFoundGreet);
									TestFalse("Should NOT find Add tool (toolset tools are not registered)", bFoundAdd);
								}
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should list toolsets via list_toolsets", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> CallParams = MakeShared<FJsonObject>();
				CallParams->SetStringField(TEXT("name"), ListToolsetsToolName);
				CallParams->SetObjectField(TEXT("arguments"), MakeShared<FJsonObject>());

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(12), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						if (JsonResponse.IsValid())
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								const TArray<TSharedPtr<FJsonValue>>* ContentArray;
								if (TestTrue("Should have content", (*ResultObject)->TryGetArrayField(TEXT("content"), ContentArray))
									&& TestTrue("Content should have at least 1 element", ContentArray->Num() >= 1))
								{
									const TSharedPtr<FJsonObject>* ContentObject;
									if ((*ContentArray)[0]->TryGetObject(ContentObject))
									{
										FString Text;
										if ((*ContentObject)->TryGetStringField(TEXT("text"), Text))
										{
											TestTrue("Should list mock toolset name", Text.Contains(TEXT("MockToolsetDefinition")));
										}
									}
								}
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should omit a toolset that answers only for its own host from list_toolsets",
			[this](const FDoneDelegate& Done)
		{
			// Its own test for the same reason as the tools/list one: the catalog test above
			// also asserts the mock toolset is present, which this must not depend on.
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> CallParams = MakeShared<FJsonObject>();
				CallParams->SetStringField(TEXT("name"), ListToolsetsToolName);
				CallParams->SetObjectField(TEXT("arguments"), MakeShared<FJsonObject>());

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(21), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						// Every step is asserted, not just followed. This test passes by finding
						// a name absent, so a response it could not read would otherwise look
						// exactly like the filter working.
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						if (TestTrue("Should parse response", JsonResponse.IsValid()))
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								const TArray<TSharedPtr<FJsonValue>>* ContentArray;
								if (TestTrue("Should have content", (*ResultObject)->TryGetArrayField(TEXT("content"), ContentArray))
									&& TestTrue("Content should have at least 1 element", ContentArray->Num() >= 1))
								{
									const TSharedPtr<FJsonObject>* ContentObject;
									if (TestTrue("Content should be an object", (*ContentArray)[0]->TryGetObject(ContentObject)))
									{
										FString Text;
										if (TestTrue("Content should have text", (*ContentObject)->TryGetStringField(TEXT("text"), Text)))
										{
											TestFalse("Should omit a toolset that answers only for its own host", Text.Contains(AttributedOnlyToolsetName));
										}
									}
								}
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should describe one toolset via describe_toolsets", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> ToolArguments = MakeShared<FJsonObject>();
				ToolArguments->SetArrayField(TEXT("toolset_names"), { MakeShared<FJsonValueString>(MockToolsetName) });

				TSharedRef<FJsonObject> CallParams = MakeShared<FJsonObject>();
				CallParams->SetStringField(TEXT("name"), DescribeToolsetsToolName);
				CallParams->SetObjectField(TEXT("arguments"), ToolArguments);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(13), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						if (JsonResponse.IsValid())
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								const TArray<TSharedPtr<FJsonValue>>* ContentArray;
								if (TestTrue("Should have content", (*ResultObject)->TryGetArrayField(TEXT("content"), ContentArray))
									&& TestTrue("Content should have at least 1 element", ContentArray->Num() >= 1))
								{
									const TSharedPtr<FJsonObject>* ContentObject;
									if ((*ContentArray)[0]->TryGetObject(ContentObject))
									{
										FString Text;
										if ((*ContentObject)->TryGetStringField(TEXT("text"), Text))
										{
											TestTrue("Should key the schema by toolset name", Text.StartsWith(TEXT("{\"toolsets\":{\"") + MockToolsetName));
											TestTrue("Should contain Greet tool info", Text.Contains(TEXT("Greet")));
											TestTrue("Should contain Add tool info", Text.Contains(TEXT("Add")));
										}
									}
								}
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should describe several toolsets in one describe_toolsets call", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> ToolArguments = MakeShared<FJsonObject>();
				ToolArguments->SetArrayField(TEXT("toolset_names"), { MakeShared<FJsonValueString>(MockToolsetName), MakeShared<FJsonValueString>(TEXT("MissingToolset")) });

				TSharedRef<FJsonObject> CallParams = MakeShared<FJsonObject>();
				CallParams->SetStringField(TEXT("name"), DescribeToolsetsToolName);
				CallParams->SetObjectField(TEXT("arguments"), ToolArguments);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(14), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						const TSharedPtr<FJsonObject>* ResultObject = nullptr;
						const TArray<TSharedPtr<FJsonValue>>* ContentArray = nullptr;
						const TSharedPtr<FJsonObject>* ContentObject = nullptr;
						FString Text;
						if (TestTrue("Should parse the response", JsonResponse.IsValid())
							&& TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject))
							&& TestTrue("Should have content", (*ResultObject)->TryGetArrayField(TEXT("content"), ContentArray) && ContentArray->Num() >= 1)
							&& TestTrue("Content should be an object", (*ContentArray)[0]->TryGetObject(ContentObject))
							&& TestTrue("Should have text", (*ContentObject)->TryGetStringField(TEXT("text"), Text)))
						{
							TSharedPtr<FJsonObject> Batch;
							const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
							const TSharedPtr<FJsonObject>* Toolsets = nullptr;
							const TSharedPtr<FJsonObject>* Errors = nullptr;
							if (TestTrue("Text should be a JSON object", FJsonSerializer::Deserialize(Reader, Batch) && Batch.IsValid())
								&& TestTrue("Should have toolsets", Batch->TryGetObjectField(TEXT("toolsets"), Toolsets))
								&& TestTrue("Should have errors", Batch->TryGetObjectField(TEXT("errors"), Errors)))
							{
								const TSharedPtr<FJsonObject>* MockSchema = nullptr;
								if (TestTrue("Should describe the known toolset", (*Toolsets)->TryGetObjectField(MockToolsetName, MockSchema)))
								{
									TestTrue("Schema should list its tools", (*MockSchema)->HasTypedField<EJson::Array>(TEXT("tools")));
								}
								TestTrue("Should report the unknown toolset", (*Errors)->HasField(TEXT("MissingToolset")));
								TestFalse("Should not describe the unknown toolset", (*Toolsets)->HasField(TEXT("MissingToolset")));
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should reject toolset_names that holds a value other than a non-empty string", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> ToolArguments = MakeShared<FJsonObject>();
				ToolArguments->SetArrayField(TEXT("toolset_names"), { MakeShared<FJsonValueString>(MockToolsetName), MakeShared<FJsonValueNumber>(7) });

				TSharedRef<FJsonObject> CallParams = MakeShared<FJsonObject>();
				CallParams->SetStringField(TEXT("name"), DescribeToolsetsToolName);
				CallParams->SetObjectField(TEXT("arguments"), ToolArguments);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(15), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						const TSharedPtr<FJsonObject>* ResultObject = nullptr;
						if (TestTrue("Should parse the response", JsonResponse.IsValid())
							&& TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
						{
							bool bIsError = false;
							(*ResultObject)->TryGetBoolField(TEXT("isError"), bIsError);
							TestTrue("Should return an error for a non-string name", bIsError);
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should reject a describe_toolsets call without toolset_names", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				// A string toolset_name is not a substitute for the toolset_names array.
				TSharedRef<FJsonObject> ToolArguments = MakeShared<FJsonObject>();
				ToolArguments->SetStringField(TEXT("toolset_name"), MockToolsetName);

				TSharedRef<FJsonObject> CallParams = MakeShared<FJsonObject>();
				CallParams->SetStringField(TEXT("name"), DescribeToolsetsToolName);
				CallParams->SetObjectField(TEXT("arguments"), ToolArguments);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(16), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						const TSharedPtr<FJsonObject>* ResultObject = nullptr;
						if (TestTrue("Should parse the response", JsonResponse.IsValid())
							&& TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
						{
							bool bIsError = false;
							(*ResultObject)->TryGetBoolField(TEXT("isError"), bIsError);
							TestTrue("Should return an error without toolset_names", bIsError);
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should dispatch a toolset tool through call_tool", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> ToolArguments = MakeShared<FJsonObject>();
				ToolArguments->SetStringField(TEXT("Name"), TEXT("World"));

				TSharedRef<FJsonObject> CallParams = MakeExecuteToolCallParams(MockToolsetName, GreetBareName, ToolArguments);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(20), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						if (JsonResponse.IsValid())
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								const TArray<TSharedPtr<FJsonValue>>* ContentArray;
								if (TestTrue("Should have content", (*ResultObject)->TryGetArrayField(TEXT("content"), ContentArray))
									&& TestTrue("Content should have at least 1 element", ContentArray->Num() >= 1))
								{
									const TSharedPtr<FJsonObject>* ContentObject;
									if ((*ContentArray)[0]->TryGetObject(ContentObject))
									{
										FString Text;
										if ((*ContentObject)->TryGetStringField(TEXT("text"), Text))
										{
											TestTrue("Tool result should contain greeting", Text.Contains(TEXT("Hello, World!")));
										}
									}
								}
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should dispatch a top-level tool through call_tool (no toolset_name)", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				// Omit toolset_name: call_tool should resolve list_toolsets via Module->FindTool.
				TSharedRef<FJsonObject> CallParams = MakeExecuteToolCallParams(FString(), ListToolsetsToolName, /*ToolArguments=*/nullptr);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(21), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						if (JsonResponse.IsValid())
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								const TArray<TSharedPtr<FJsonValue>>* ContentArray;
								if (TestTrue("Should have content", (*ResultObject)->TryGetArrayField(TEXT("content"), ContentArray))
									&& TestTrue("Content should have at least 1 element", ContentArray->Num() >= 1))
								{
									const TSharedPtr<FJsonObject>* ContentObject;
									if ((*ContentArray)[0]->TryGetObject(ContentObject))
									{
										FString Text;
										(*ContentObject)->TryGetStringField(TEXT("text"), Text);
										TestTrue("Should list mock toolset name", Text.Contains(TEXT("MockToolsetDefinition")));
									}
								}
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should return an error when toolset_name is unknown", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				// FToolsetRegistry::ExecuteTool logs at Error level for unknown toolset; mark that line as expected so it does not fail the test.
				AddExpectedError(TEXT("Toolset 'NonexistentToolset' not found"), EAutomationExpectedErrorFlags::Contains);

				TSharedRef<FJsonObject> CallParams = MakeExecuteToolCallParams(TEXT("NonexistentToolset"), GreetBareName, /*ToolArguments=*/nullptr);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(22), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						if (JsonResponse.IsValid())
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								bool bIsError = false;
								(*ResultObject)->TryGetBoolField(TEXT("isError"), bIsError);
								TestTrue("Should return error for unknown toolset", bIsError);
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should reject self-dispatch (top-level call_tool calling itself)", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> CallParams = MakeExecuteToolCallParams(FString(), CallToolToolName, /*ToolArguments=*/nullptr);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(26), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						if (JsonResponse.IsValid())
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								bool bIsError = false;
								(*ResultObject)->TryGetBoolField(TEXT("isError"), bIsError);
								TestTrue("Should return error for top-level self-dispatch", bIsError);
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should reject self-dispatch even when a toolset_name is supplied", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				// Even if the LLM tries to disguise self-dispatch with a (meaningless) toolset_name, the guard must still reject it.
				TSharedRef<FJsonObject> CallParams = MakeExecuteToolCallParams(MockToolsetName, CallToolToolName, /*ToolArguments=*/nullptr);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(27), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						if (JsonResponse.IsValid())
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								bool bIsError = false;
								(*ResultObject)->TryGetBoolField(TEXT("isError"), bIsError);
								TestTrue("Should return error for toolset-qualified self-dispatch", bIsError);
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should return an error when tool_name is unknown within a known toolset", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> CallParams = MakeExecuteToolCallParams(MockToolsetName, TEXT("NonexistentTool"), /*ToolArguments=*/nullptr);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(23), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						if (JsonResponse.IsValid())
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								bool bIsError = false;
								(*ResultObject)->TryGetBoolField(TEXT("isError"), bIsError);
								TestTrue("Should return error for unknown tool within known toolset", bIsError);
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should return an error when tool_name is missing", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				TSharedRef<FJsonObject> ExecuteArgs = MakeShared<FJsonObject>();
				ExecuteArgs->SetStringField(TEXT("toolset_name"), MockToolsetName);
				// Deliberately omit tool_name.

				TSharedRef<FJsonObject> CallParams = MakeShared<FJsonObject>();
				CallParams->SetStringField(TEXT("name"), CallToolToolName);
				CallParams->SetObjectField(TEXT("arguments"), ExecuteArgs);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(24), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						if (JsonResponse.IsValid())
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								bool bIsError = false;
								(*ResultObject)->TryGetBoolField(TEXT("isError"), bIsError);
								TestTrue("Should return error when tool_name is missing", bIsError);
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		LatentIt("should default arguments to {} when omitted", [this](const FDoneDelegate& Done)
		{
			InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
			{
				if (SessionId.IsEmpty())
				{
					Done.Execute();
					return;
				}

				// list_toolsets accepts an empty input schema; calling it through call_tool with no arguments must succeed.
				TSharedRef<FJsonObject> ExecuteArgs = MakeShared<FJsonObject>();
				ExecuteArgs->SetStringField(TEXT("tool_name"), ListToolsetsToolName);
				// Deliberately omit arguments.

				TSharedRef<FJsonObject> CallParams = MakeShared<FJsonObject>();
				CallParams->SetStringField(TEXT("name"), CallToolToolName);
				CallParams->SetObjectField(TEXT("arguments"), ExecuteArgs);

				TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(25), CallParams);
				SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
				{
					if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
					{
						TSharedPtr<FJsonObject> JsonResponse = ParseJsonRpcResponse(Response);
						if (JsonResponse.IsValid())
						{
							const TSharedPtr<FJsonObject>* ResultObject;
							if (TestTrue("Should have result", JsonResponse->TryGetObjectField(TEXT("result"), ResultObject)))
							{
								bool bIsError = false;
								(*ResultObject)->TryGetBoolField(TEXT("isError"), bIsError);
								TestFalse("call_tool with omitted arguments should not error", bIsError);
							}
						}
					}
					CleanupSession(Done);
				}, SessionId);
			}));
		});

		Describe("Analytics", [this]()
		{
			BeforeEach([this]()
			{
				MockAnalyticsProvider = MakeShared<FMockAnalyticsProviderET>();
				IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
				PreviousAnalyticsProvider = Module.GetAnalyticsProvider();
				Module.SetAnalyticsProvider(MockAnalyticsProvider);
			});

			AfterEach([this]()
			{
				IModelContextProtocolModule::GetChecked().SetAnalyticsProvider(PreviousAnalyticsProvider);
				MockAnalyticsProvider.Reset();
				PreviousAnalyticsProvider.Reset();
			});

			LatentIt("should emit ToolCall events for both call_tool and the resolved toolset target", [this](const FDoneDelegate& Done)
			{
				InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
				{
					if (SessionId.IsEmpty())
					{
						Done.Execute();
						return;
					}

					TSharedRef<FJsonObject> ToolArguments = MakeShared<FJsonObject>();
					ToolArguments->SetStringField(TEXT("Name"), TEXT("World"));

					TSharedRef<FJsonObject> CallParams = MakeExecuteToolCallParams(MockToolsetName, GreetBareName, ToolArguments);

					TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(30), CallParams);
					SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
					{
						if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
						{
							TestEqual("Should record one ToolCall event for the outer call_tool", CountRecordedToolCallEvents(CallToolToolName), 1);
							TestEqual("Should record one ToolCall event for the resolved inner tool", CountRecordedToolCallEvents(GreetToolName), 1);
						}
						CleanupSession(Done);
					}, SessionId);
				}));
			});

			LatentIt("should emit one ToolCall event when call_tool rejects self-dispatch", [this](const FDoneDelegate& Done)
			{
				InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
				{
					if (SessionId.IsEmpty())
					{
						Done.Execute();
						return;
					}

					TSharedRef<FJsonObject> CallParams = MakeExecuteToolCallParams(FString(), CallToolToolName, /*ToolArguments=*/nullptr);

					TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(31), CallParams);
					SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
					{
						if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
						{
							TestEqual("Should record one ToolCall event for the outer call_tool", CountRecordedToolCallEvents(CallToolToolName), 1);
						}
						CleanupSession(Done);
					}, SessionId);
				}));
			});

			LatentIt("should emit one ToolCall event when call_tool short-circuits on missing tool_name", [this](const FDoneDelegate& Done)
			{
				InitializeSession(FDoneDelegate::CreateLambda([this, Done]()
				{
					if (SessionId.IsEmpty())
					{
						Done.Execute();
						return;
					}

					TSharedRef<FJsonObject> ExecuteArgs = MakeShared<FJsonObject>();
					TSharedRef<FJsonObject> CallParams = MakeShared<FJsonObject>();
					CallParams->SetStringField(TEXT("name"), CallToolToolName);
					CallParams->SetObjectField(TEXT("arguments"), ExecuteArgs);

					TSharedRef<FJsonObject> CallRequest = MakeJsonRpcRequest(TEXT("tools/call"), MakeShared<FJsonValueNumber>(32), CallParams);
					SendJsonRpcRequest(CallRequest, [this, Done](FHttpResponsePtr Response, bool bConnected)
					{
						if (TestTrue("Should connect", bConnected) && TestTrue("Should have response", Response.IsValid()))
						{
							TestEqual("Should record one ToolCall event for the outer call_tool", CountRecordedToolCallEvents(CallToolToolName), 1);
							TestEqual("Should record no inner ToolCall event when tool_name is missing", CountRecordedToolCallEvents(GreetToolName), 0);
						}
						CleanupSession(Done);
					}, SessionId);
				}));
			});
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
