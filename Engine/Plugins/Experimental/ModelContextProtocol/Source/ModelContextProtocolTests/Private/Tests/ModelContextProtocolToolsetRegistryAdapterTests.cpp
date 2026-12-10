// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IModelContextProtocolModule.h"
#include "ModelContextProtocolToolResults.h"
#include "ModelContextProtocolToolSearch.h"
#include "Mocks/MockModelContextProtocolTool.h"
#include "Mocks/MockAnalyticsProviderET.h"
#include "ModelContextProtocolAnalytics.h"
#include "ModelContextProtocolToolsetRegistryAdapter.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolServerAccessor.h"
#include "ModelContextProtocolSettings.h"
#include "ModelContextProtocolUtils.h"

#include "Containers/Set.h"
#include "Containers/StringConv.h"
#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HttpServerRequest.h"
#include "HAL/IConsoleManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "JsonObjectConverter.h"
#include "JsonSchema/JsonSchemaGenerator.h"
#include "JsonUtils/JsonPointer.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "Misc/ScopeExit.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/StringOutputDevice.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "ModelContextProtocol.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "ToolsetRegistry/Toolset.h"
#include "ToolsetRegistry/ToolsetImage.h"
#include "ToolsetRegistry/ToolsetRegistry.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::ModelContextProtocol::Tests
{
	constexpr const TCHAR* OutputContractImageData = TEXT("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+ip1sAAAAASUVORK5CYII=");

	class FOutputContractTestToolset : public UE::ToolsetRegistry::FToolset
	{
	public:
		FString Name = TEXT("McpOutputContractTest");
		bool bBareToolName = false;
		TSharedPtr<FJsonObject> OutputSchema;
		TSharedPtr<FJsonObject> InputSchema;
		TArray<TSharedPtr<FJsonValue>> AdditionalTools;
		FString JsonResult;
		FString ReceivedToolName;
		FString ReceivedArguments;
		int32 InvocationCount = 0;
		mutable int32 SchemaReadCount = 0;

		virtual FString GetToolsetName() const override { return Name; }
		virtual FString GetToolsetVersion() const override { return TEXT("1.0"); }
		virtual FString GetToolsetDescription() const override { return TEXT("Returns the configured test result."); }

	protected:
		virtual TFuture<TValueOrError<FString, FString>> ExecuteToolInternal(const FString& ToolName, const FString& JsonInput, UE::ToolsetRegistry::FToolCallContext Context) override
		{
			++InvocationCount;
			ReceivedToolName = ToolName;
			ReceivedArguments = JsonInput;
			return MakeFulfilledPromise<TValueOrError<FString, FString>>(MakeValue(FString(JsonResult))).GetFuture();
		}

		virtual UE::ToolsetRegistry::FToolsetJsonSchema GetJsonSchemaInternal() const override
		{
			++SchemaReadCount;
			const TSharedRef<FJsonObject> Tool = MakeShared<FJsonObject>();
			Tool->SetStringField(TEXT("name"), bBareToolName ? TEXT("Result") : GetToolsetName() + TEXT(".Result"));
			Tool->SetStringField(TEXT("description"), GetToolsetDescription());
			const TSharedRef<FJsonObject> Annotations = MakeShared<FJsonObject>();
			Annotations->SetStringField(TEXT("accessMode"), TEXT("read"));
			Tool->SetObjectField(TEXT("annotations"), Annotations);
			const TSharedRef<FJsonObject> DefaultInputSchema = MakeShared<FJsonObject>();
			DefaultInputSchema->SetStringField(TEXT("type"), TEXT("object"));
			Tool->SetObjectField(TEXT("inputSchema"), InputSchema.IsValid() ? InputSchema : DefaultInputSchema);
			if (OutputSchema.IsValid())
			{
				Tool->SetObjectField(TEXT("outputSchema"), OutputSchema);
			}
			const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
			Schema->SetStringField(TEXT("name"), GetToolsetName());
			TArray<TSharedPtr<FJsonValue>> Tools = {MakeShared<FJsonValueObject>(Tool)};
			Tools.Append(AdditionalTools);
			Schema->SetArrayField(TEXT("tools"), MoveTemp(Tools));
			return UE::ToolsetRegistry::FToolsetJsonSchema(Schema);
		}
	};

	TSharedPtr<FJsonObject> ParseObject(const FString& JsonString)
	{
		TSharedPtr<FJsonObject> Object;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
		FJsonSerializer::Deserialize(Reader, Object);
		return Object;
	}

	FString SerializeValue(const TSharedPtr<FJsonValue>& Value)
	{
		FString Out;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Value.ToSharedRef(), TEXT(""), Writer);
		return Out;
	}

	TSharedRef<FJsonObject> MakeStringSchema()
	{
		TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("type"), TEXT("string"));
		return Schema;
	}

	TSharedRef<FJsonObject> MakeMediaStructSchema(const TCHAR* Title)
	{
		TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("type"), TEXT("object"));
		Schema->SetStringField(TEXT("title"), Title);
		TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
		Properties->SetObjectField(TEXT("MimeType"), MakeStringSchema());
		Properties->SetObjectField(TEXT("Data"), MakeStringSchema());
		Schema->SetObjectField(TEXT("properties"), Properties);
		return Schema;
	}

	TSharedRef<FJsonObject> MakeReturnValueOutputSchema(const TSharedRef<FJsonObject>& ReturnValueSchema)
	{
		TSharedRef<FJsonObject> OutputSchema = MakeShared<FJsonObject>();
		OutputSchema->SetStringField(TEXT("type"), TEXT("object"));
		TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
		Properties->SetObjectField(TEXT("returnValue"), ReturnValueSchema);
		OutputSchema->SetObjectField(TEXT("properties"), Properties);
		return OutputSchema;
	}

	TSharedRef<FJsonObject> MakeMediaJson(const FString& MimeType, const FString& Data)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("mimeType"), MimeType);
		Object->SetStringField(TEXT("data"), Data);
		return Object;
	}

	FString SerializeReturnValueObject(const TSharedRef<FJsonObject>& InnerValue)
	{
		TSharedRef<FJsonObject> Wrapper = MakeShared<FJsonObject>();
		Wrapper->SetObjectField(TEXT("returnValue"), InnerValue);
		FString Out;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Wrapper, Writer);
		return Out;
	}

	FString SerializeReturnValue(const TSharedRef<FJsonValue>& InnerValue)
	{
		TSharedRef<FJsonObject> Wrapper = MakeShared<FJsonObject>();
		Wrapper->SetField(TEXT("returnValue"), InnerValue);
		FString Out;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Wrapper, Writer);
		return Out;
	}

	// Resolves a JSON Pointer (RFC 6901) against the parsed envelope. UE's `FJsonPointer` uses the URI-fragment form (`#/foo/bar`) -- normalize a leading `/` to that.
	TSharedPtr<FJsonValue> ResolvePointer(const TSharedPtr<FJsonObject>& Result, FStringView Path)
	{
		FString Normalized = Path.StartsWith(TEXT('/')) ? FString(TEXT("#")) + FString(Path) : FString(Path);
		TSharedPtr<FJsonValue> Out;
		UE::Json::FJsonPointer(Normalized).TryGet(Result, Out);
		return Out;
	}

	TArray<TSharedPtr<FJsonObject>> ContentBlocksOfType(const TSharedPtr<FJsonObject>& Result, FStringView BlockType)
	{
		TArray<TSharedPtr<FJsonObject>> Out;
		const TArray<TSharedPtr<FJsonValue>>* Content = nullptr;
		if (!Result.IsValid() || !Result->TryGetArrayField(TEXT("content"), Content) || !Content)
		{
			return Out;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Content)
		{
			const TSharedPtr<FJsonObject>* Block = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Block) || !Block || !Block->IsValid())
			{
				continue;
			}
			FString Type;
			(*Block)->TryGetStringField(TEXT("type"), Type);
			if (Type == BlockType)
			{
				Out.Add(*Block);
			}
		}
		return Out;
	}

	FString GetImageSlotUri(const TSharedPtr<FJsonValue>& Slot)
	{
		const TSharedPtr<FJsonObject>* Image = nullptr;
		FString Uri;
		if (Slot.IsValid() && Slot->TryGetObject(Image) && Image && Image->IsValid() && !(*Image)->HasField(TEXT("data")))
		{
			(*Image)->TryGetStringField(TEXT("uri"), Uri);
		}
		return Uri;
	}

	/** Returns ToolsetName's schema from a describe_toolsets answer, or null when the answer does not describe it. */
	TSharedPtr<FJsonObject> DescribedToolsetOf(const TSharedPtr<FJsonObject>& Answer, const FString& ToolsetName)
	{
		const TSharedPtr<FJsonObject>* Toolsets = nullptr;
		const TSharedPtr<FJsonObject>* Schema = nullptr;
		return Answer.IsValid() && Answer->TryGetObjectField(TEXT("toolsets"), Toolsets) && (*Toolsets)->TryGetObjectField(ToolsetName, Schema) ? *Schema : TSharedPtr<FJsonObject>();
	}
}

BEGIN_DEFINE_SPEC(FModelContextProtocolToolsetRegistryAdapterTests, "AIAssistant.ModelContextProtocol.ToolsetRegistryAdapter", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)

	TSharedPtr<FJsonObject> SendRequest(FModelContextProtocolServer& Server, const FString& SessionId, const FString& Method, const TSharedRef<FJsonObject>& Parameters, UE::ModelContextProtocol::EProtocolVersion Version = UE::ModelContextProtocol::EProtocolVersion::Version2025_11_25);

	FModelContextProtocolToolResult Transform(const FString& JsonString, const TSharedPtr<FJsonObject>& OutputSchema, const FString& ToolName = TEXT("T"), TOptional<UE::ModelContextProtocol::EProtocolVersion> Version = UE::ModelContextProtocol::EProtocolVersion::Version2025_11_25)
	{
		return UE::ModelContextProtocol::Private::MakeMcpResultFromToolsetJson(JsonString, ToolName, OutputSchema, Version);
	}

END_DEFINE_SPEC(FModelContextProtocolToolsetRegistryAdapterTests)

TSharedPtr<FJsonObject> FModelContextProtocolToolsetRegistryAdapterTests::SendRequest(FModelContextProtocolServer& Server, const FString& SessionId, const FString& Method, const TSharedRef<FJsonObject>& Parameters, UE::ModelContextProtocol::EProtocolVersion Version)
{
	const TSharedRef<FJsonObject> Envelope = MakeShared<FJsonObject>();
	Envelope->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
	Envelope->SetStringField(TEXT("id"), TEXT("output-contract"));
	Envelope->SetStringField(TEXT("method"), Method);
	const bool bRequestMetadata = Version == UE::ModelContextProtocol::EProtocolVersion::Version2026_07_28;
	if (bRequestMetadata)
	{
		const TSharedRef<FJsonObject> RequestParameters = MakeShared<FJsonObject>();
		RequestParameters->Values = Parameters->Values;
		const TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
		Metadata->SetStringField(TEXT("io.modelcontextprotocol/protocolVersion"), UE::ModelContextProtocol::ToString(Version));
		Metadata->SetObjectField(TEXT("io.modelcontextprotocol/clientCapabilities"), MakeShared<FJsonObject>());
		RequestParameters->SetObjectField(TEXT("_meta"), Metadata);
		Envelope->SetObjectField(TEXT("params"), RequestParameters);
	}
	else
	{
		Envelope->SetObjectField(TEXT("params"), Parameters);
	}
	const FString Body = UE::ModelContextProtocol::Tests::SerializeValue(MakeShared<FJsonValueObject>(Envelope));
	const FTCHARToUTF8 EncodedBody(*Body);
	FHttpServerRequest Request;
	Request.Verb = EHttpServerRequestVerbs::VERB_POST;
	Request.Body.Append(reinterpret_cast<const uint8*>(EncodedBody.Get()), EncodedBody.Length());
	if (bRequestMetadata)
	{
		Request.Headers.Add(TEXT("Mcp-Method"), {Method});
		FString Name;
		if (Parameters->TryGetStringField(TEXT("name"), Name)) { Request.Headers.Add(TEXT("Mcp-Name"), {Name}); }
	}
	else
	{
		Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
	}
	Request.Headers.Add(TEXT("Mcp-Protocol-Version"), {UE::ModelContextProtocol::ToString(Version)});
	struct FResponseCapture
	{
		TUniquePtr<FHttpServerResponse> Response;
		int32 Count = 0;
	};
	const TSharedRef<FResponseCapture> Capture = MakeShared<FResponseCapture>();
	const FHttpResultCallback OnComplete = [Capture](TUniquePtr<FHttpServerResponse>&& Result)
	{
		++Capture->Count;
		Capture->Response = MoveTemp(Result);
	};
	TestTrue(TEXT("POST request is handled"), UE::ModelContextProtocol::FServerAccessor::ProcessPostRequest(Server, Request, OnComplete));
	TestEqual(TEXT("synchronous request produces one response"), Capture->Count, 1);
	TUniquePtr<FHttpServerResponse>& Response = Capture->Response;
	if (!TestTrue(TEXT("POST response exists"), Response.IsValid()))
	{
		return nullptr;
	}
	TestEqual(TEXT("POST request succeeds"), Response->Code, EHttpServerResponseCodes::Ok);
	if (!TestFalse(TEXT("POST response has a JSON body"), Response->Body.IsEmpty()))
	{
		return nullptr;
	}
	const FString ResponseBody(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response->Body.GetData()), Response->Body.Num()));
	const TSharedPtr<FJsonObject> ResponseEnvelope = UE::ModelContextProtocol::Tests::ParseObject(ResponseBody);
	if (!TestTrue(TEXT("POST response is JSON"), ResponseEnvelope.IsValid()))
	{
		return nullptr;
	}
	TestEqual(TEXT("POST response preserves the request identifier"), ResponseEnvelope->GetStringField(TEXT("id")), TEXT("output-contract"));
	const TSharedPtr<FJsonObject>* Result = nullptr;
	if (!TestTrue(TEXT("POST response has a result"), ResponseEnvelope->TryGetObjectField(TEXT("result"), Result)))
	{
		return nullptr;
	}
	if (!Result || !Result->IsValid()) { AddError(TEXT("POST result exists")); return nullptr; }
	TestFalse(TEXT("POST response has no protocol error"), ResponseEnvelope->HasField(TEXT("error")));
	return *Result;
}

void FModelContextProtocolToolsetRegistryAdapterTests::Define()
{
	using namespace UE::ModelContextProtocol::Tests;

	Describe(TEXT("CallToolNames"), [this]
	{
		for (const FString& ToolsetName : {FString(TEXT("McpCallToolNameTest")), FString(TEXT("McpCallToolNameTest.Nested")), FString(TEXT("McpCallToolNameTest.McpCallToolNameTest"))})
		{
			for (const FString& SuppliedToolName : {FString(TEXT("Result")), ToolsetName + TEXT(".Result"), ToolsetName.ToLower() + TEXT(".Result"), ToolsetName.ToLower() + TEXT(".result")})
			{
				const TCHAR* NameForm = SuppliedToolName.Equals(TEXT("Result"), ESearchCase::CaseSensitive) ? TEXT("bare") : SuppliedToolName.Equals(ToolsetName + TEXT(".Result"), ESearchCase::CaseSensitive) ? TEXT("prefixed") : SuppliedToolName.EndsWith(TEXT(".Result"), ESearchCase::CaseSensitive) ? TEXT("mixed-case prefixed") : TEXT("case-variant prefixed");
				for (const UE::ModelContextProtocol::EProtocolVersion Version : {UE::ModelContextProtocol::EProtocolVersion::Version2025_11_25, UE::ModelContextProtocol::EProtocolVersion::Version2026_07_28})
				{
					It(FString::Printf(TEXT("dispatches %s with %s names through protocol %s"), *ToolsetName, NameForm, UE::ModelContextProtocol::ToString(Version)), [this, ToolsetName, SuppliedToolName, Version]
					{
						using namespace UE::ModelContextProtocol;
						UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
						const bool bPreviousToolSearch = Settings->bEnableToolSearch;
						const EProtocolVersion PreviousMaximumProtocolVersion = Settings->MaximumProtocolVersion;
						Settings->MaximumProtocolVersion = Version;
						Settings->bEnableToolSearch = true;
						OnToolSearchEnabledChanged().Broadcast();
						ON_SCOPE_EXIT { Settings->MaximumProtocolVersion = PreviousMaximumProtocolVersion; Settings->bEnableToolSearch = bPreviousToolSearch; OnToolSearchEnabledChanged().Broadcast(); };
						UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
						if (!Registry) { AddError(TEXT("registry exists")); return; }
						const TSharedRef<FOutputContractTestToolset> Toolset = MakeShared<FOutputContractTestToolset>();
						Toolset->Name = ToolsetName;
						Toolset->OutputSchema = MakeReturnValueOutputSchema(MakeStringSchema());
						Toolset->JsonResult = TEXT("{\"returnValue\":\"ok\"}");
						if (!TestTrue(TEXT("toolset registers"), Registry->RegisterToolset(Toolset))) { return; }
						ON_SCOPE_EXIT { Registry->UnregisterToolset(Toolset); };
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						const TSharedPtr<IAnalyticsProviderET> PreviousProvider = Module.GetAnalyticsProvider();
						const TSharedRef<FMockAnalyticsProviderET> Provider = MakeShared<FMockAnalyticsProviderET>();
						Module.SetAnalyticsProvider(Provider);
						ON_SCOPE_EXIT { Module.SetAnalyticsProvider(PreviousProvider); };
						IConsoleVariable* AnalyticsEnabled = IConsoleManager::Get().FindConsoleVariable(TEXT("ModelContextProtocol.EnableAnalytics"));
						if (!AnalyticsEnabled) { AddError(TEXT("analytics setting exists")); return; }
						const bool bPreviousAnalytics = AnalyticsEnabled->GetBool();
						if (!bPreviousAnalytics) { AnalyticsEnabled->ReplaceCurrentPriorityAndTag(true); }
						ON_SCOPE_EXIT { if (!bPreviousAnalytics) { AnalyticsEnabled->ReplaceCurrentPriorityAndTag(bPreviousAnalytics); } };
						FModelContextProtocolServer Server;
						const FString SessionId = TEXT("call-tool-name-session");
						FServerAccessor::AddInitializedSession(Server, SessionId);
						const FString QualifiedName = ToolsetName + TEXT(".Result");
						const TSharedRef<FJsonObject> InnerArguments = MakeShared<FJsonObject>();
						InnerArguments->SetStringField(TEXT("marker"), TEXT("preserved"));
						const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
						Arguments->SetStringField(TEXT("toolset_name"), SuppliedToolName.EndsWith(TEXT(".result"), ESearchCase::CaseSensitive) ? ToolsetName.ToLower() : ToolsetName);
						Arguments->SetStringField(TEXT("tool_name"), SuppliedToolName);
						Arguments->SetObjectField(TEXT("arguments"), InnerArguments);
						const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
						Parameters->SetStringField(TEXT("name"), CallToolName);
						Parameters->SetObjectField(TEXT("arguments"), Arguments);
						const TSharedPtr<FJsonObject> Result = SendRequest(Server, SessionId, TEXT("tools/call"), Parameters, Version);
						TestEqual(TEXT("the registry executes the tool once"), Toolset->InvocationCount, 1);
						TestEqualSensitive(TEXT("the registry receives the bare tool name"), Toolset->ReceivedToolName, TEXT("Result"));
						const TSharedPtr<FJsonObject> ReceivedArguments = ParseObject(Toolset->ReceivedArguments);
						if (TestTrue(TEXT("the tool receives object arguments"), ReceivedArguments.IsValid())) { TestEqual(TEXT("the arguments reach the tool"), ReceivedArguments->GetStringField(TEXT("marker")), TEXT("preserved")); }
						if (!Result.IsValid()) { return; }
						TestFalse(TEXT("dispatch succeeds"), Result->HasField(TEXT("isError")) && Result->GetBoolField(TEXT("isError")));
						const TSharedPtr<FJsonValue> ReturnValue = ResolvePointer(Result, TEXT("/structuredContent/returnValue"));
						if (TestTrue(TEXT("the result follows the cached output schema"), ReturnValue.IsValid())) { TestEqual(TEXT("the result value is preserved"), ReturnValue->AsString(), TEXT("ok")); }
						int32 ToolCallCount = 0;
						TSet<FString> RecordedNames;
						for (const FMockAnalyticsProviderET::FRecordedEvent& Event : Provider->RecordedEvents)
						{
							if (!Event.EventName.EndsWith(TEXT("ToolCall"))) { continue; }
							++ToolCallCount;
							const FAnalyticsEventAttribute* NameHash = Provider->FindAttribute(Event, TEXT("ToolNameHash"));
							const FAnalyticsEventAttribute* ToolsetHash = Provider->FindAttribute(Event, TEXT("ToolsetNameHash"));
							const FAnalyticsEventAttribute* Status = Provider->FindAttribute(Event, TEXT("ResultStatus"));
							TestNotNull(TEXT("tool name hash exists"), NameHash);
							TestNotNull(TEXT("toolset hash exists"), ToolsetHash);
							TestNotNull(TEXT("result status exists"), Status);
							if (!NameHash || !ToolsetHash || !Status) { continue; }
							RecordedNames.Add(NameHash->GetValue());
							const bool bInnerTool = NameHash->GetValue() == Analytics::HashToolIdentifier(QualifiedName);
							TestEqual(TEXT("the toolset hash uses the canonical name"), ToolsetHash->GetValue(), Analytics::HashToolIdentifier(bInnerTool ? ToolsetName : FString()));
							TestEqual(TEXT("analytics records success"), Status->GetValue(), TEXT("Success"));
						}
						TestEqual(TEXT("dispatch records the outer and inner calls"), ToolCallCount, 2);
						TestTrue(TEXT("analytics records the outer tool hash"), RecordedNames.Contains(Analytics::HashToolIdentifier(CallToolName)));
						TestTrue(TEXT("analytics records the canonical inner tool hash"), RecordedNames.Contains(Analytics::HashToolIdentifier(QualifiedName)));
					});
				}
			}
		}

		for (const FString& SuppliedToolName : {FString(TEXT("Result")), FString(TEXT("result")), FString(TEXT("ReSuLt"))})
		{
			const TCHAR* NameVariant = SuppliedToolName.Equals(TEXT("Result"), ESearchCase::CaseSensitive) ? TEXT("uppercase") : SuppliedToolName.Equals(TEXT("result"), ESearchCase::CaseSensitive) ? TEXT("lowercase") : TEXT("ambiguous");
			for (const UE::ModelContextProtocol::EProtocolVersion Version : {UE::ModelContextProtocol::EProtocolVersion::Version2025_11_25, UE::ModelContextProtocol::EProtocolVersion::Version2026_07_28})
			{
				It(FString::Printf(TEXT("resolves distinct advertised name %s %s through protocol %s"), NameVariant, *SuppliedToolName, UE::ModelContextProtocol::ToString(Version)), [this, SuppliedToolName, Version]
				{
					using namespace UE::ModelContextProtocol;
					UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
					const bool bPreviousToolSearch = Settings->bEnableToolSearch;
					const EProtocolVersion PreviousMaximumProtocolVersion = Settings->MaximumProtocolVersion;
					Settings->MaximumProtocolVersion = Version;
					Settings->bEnableToolSearch = true;
					OnToolSearchEnabledChanged().Broadcast();
					ON_SCOPE_EXIT { Settings->MaximumProtocolVersion = PreviousMaximumProtocolVersion; Settings->bEnableToolSearch = bPreviousToolSearch; OnToolSearchEnabledChanged().Broadcast(); };
					UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
					if (!Registry) { AddError(TEXT("registry exists")); return; }
					const TSharedRef<FOutputContractTestToolset> Toolset = MakeShared<FOutputContractTestToolset>();
					Toolset->Name = TEXT("McpDistinctToolNameTest");
					Toolset->OutputSchema = MakeReturnValueOutputSchema(MakeStringSchema());
					const TSharedRef<FJsonObject> AdditionalTool = MakeShared<FJsonObject>();
					AdditionalTool->SetStringField(TEXT("name"), Toolset->Name.ToLower() + TEXT(".result"));
					AdditionalTool->SetObjectField(TEXT("inputSchema"), MakeShared<FJsonObject>());
					Toolset->AdditionalTools.Add(MakeShared<FJsonValueObject>(AdditionalTool));
					const bool bLowercaseTool = SuppliedToolName.Equals(TEXT("result"), ESearchCase::CaseSensitive);
					const bool bAmbiguousTool = SuppliedToolName.Equals(TEXT("ReSuLt"), ESearchCase::CaseSensitive);
					Toolset->JsonResult = TEXT("{\"returnValue\":\"ok\"}");
					if (!TestTrue(TEXT("toolset registers"), Registry->RegisterToolset(Toolset))) { return; }
					ON_SCOPE_EXIT { Registry->UnregisterToolset(Toolset); };
					FModelContextProtocolServer Server;
					const FString SessionId = TEXT("call-tool-distinct-name-session");
					FServerAccessor::AddInitializedSession(Server, SessionId);
					const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
					Arguments->SetStringField(TEXT("toolset_name"), Toolset->Name.ToLower());
					Arguments->SetStringField(TEXT("tool_name"), Toolset->Name + TEXT(".") + SuppliedToolName);
					const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
					Parameters->SetStringField(TEXT("name"), CallToolName);
					Parameters->SetObjectField(TEXT("arguments"), Arguments);
					const TSharedPtr<FJsonObject> Result = SendRequest(Server, SessionId, TEXT("tools/call"), Parameters, Version);
					TestEqual(TEXT("dispatch selects one exact tool or rejects ambiguity"), Toolset->InvocationCount, bAmbiguousTool ? 0 : 1);
					if (!Result.IsValid()) { return; }
					TestEqual(TEXT("ambiguous names return an error"), Result->HasField(TEXT("isError")) && Result->GetBoolField(TEXT("isError")), bAmbiguousTool);
					if (bAmbiguousTool) { return; }
					TestTrue(TEXT("dispatch preserves the exact advertised name"), Toolset->ReceivedToolName.Equals(SuppliedToolName, ESearchCase::CaseSensitive));
					TestEqual(TEXT("the selected schema controls structured content"), Result->HasField(TEXT("structuredContent")), !bLowercaseTool);
					if (bLowercaseTool)
					{
						const TArray<TSharedPtr<FJsonObject>> TextBlocks = ContentBlocksOfType(Result, TEXT("text"));
						if (TestEqual(TEXT("the no-schema result has one text block"), TextBlocks.Num(), 1)) { TestEqual(TEXT("the no-schema result keeps its JSON text"), TextBlocks[0]->GetStringField(TEXT("text")), Toolset->JsonResult); }
					}
					else
					{
						const TSharedPtr<FJsonValue> ReturnValue = ResolvePointer(Result, TEXT("/structuredContent/returnValue"));
						if (TestTrue(TEXT("the declared schema supplies structured content"), ReturnValue.IsValid())) { TestEqual(TEXT("the structured result keeps its value"), ReturnValue->AsString(), TEXT("ok")); }
					}
				});
			}
		}


		for (const UE::ModelContextProtocol::EProtocolVersion Version : {UE::ModelContextProtocol::EProtocolVersion::Version2025_11_25, UE::ModelContextProtocol::EProtocolVersion::Version2026_07_28})
		{
			It(FString::Printf(TEXT("keeps overlapping toolset schemas separate through protocol %s"), UE::ModelContextProtocol::ToString(Version)), [this, Version]
			{
				using namespace UE::ModelContextProtocol;
				UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
				const bool bPreviousToolSearch = Settings->bEnableToolSearch;
				const EProtocolVersion PreviousMaximumProtocolVersion = Settings->MaximumProtocolVersion;
				Settings->MaximumProtocolVersion = Version;
				Settings->bEnableToolSearch = true;
				OnToolSearchEnabledChanged().Broadcast();
				ON_SCOPE_EXIT { Settings->MaximumProtocolVersion = PreviousMaximumProtocolVersion; Settings->bEnableToolSearch = bPreviousToolSearch; OnToolSearchEnabledChanged().Broadcast(); };
				UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
				if (!Registry) { AddError(TEXT("registry exists")); return; }
				const TSharedRef<FOutputContractTestToolset> Parent = MakeShared<FOutputContractTestToolset>();
				Parent->Name = TEXT("McpCacheOwnerTest");
				const TSharedRef<FJsonObject> ForeignTool = MakeShared<FJsonObject>();
				ForeignTool->SetStringField(TEXT("name"), Parent->Name + TEXT(".Nested.Result"));
				ForeignTool->SetObjectField(TEXT("inputSchema"), MakeShared<FJsonObject>());
				Parent->AdditionalTools.Add(MakeShared<FJsonValueObject>(ForeignTool));
				const TSharedRef<FOutputContractTestToolset> Nested = MakeShared<FOutputContractTestToolset>();
				Nested->Name = Parent->Name + TEXT(".Nested");
				Nested->OutputSchema = MakeReturnValueOutputSchema(MakeStringSchema());
				Nested->JsonResult = TEXT("{\"returnValue\":\"ok\"}");
				if (!TestTrue(TEXT("parent toolset registers"), Registry->RegisterToolset(Parent))) { return; }
				ON_SCOPE_EXIT { Registry->UnregisterToolset(Parent); };
				if (!TestTrue(TEXT("nested toolset registers"), Registry->RegisterToolset(Nested))) { return; }
				ON_SCOPE_EXIT { Registry->UnregisterToolset(Nested); };
				FModelContextProtocolServer Server;
				const FString SessionId = TEXT("call-tool-cache-owner-session");
				FServerAccessor::AddInitializedSession(Server, SessionId);
				const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
				Arguments->SetStringField(TEXT("toolset_name"), Nested->Name.ToLower());
				Arguments->SetStringField(TEXT("tool_name"), TEXT("rEsUlT"));
				const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
				Parameters->SetStringField(TEXT("name"), CallToolName);
				Parameters->SetObjectField(TEXT("arguments"), Arguments);
				const TSharedPtr<FJsonObject> Result = SendRequest(Server, SessionId, TEXT("tools/call"), Parameters, Version);
				TestEqual(TEXT("the parent toolset is not called"), Parent->InvocationCount, 0);
				TestEqual(TEXT("the nested toolset is called once"), Nested->InvocationCount, 1);
				TestEqualSensitive(TEXT("the nested name keeps its spelling"), Nested->ReceivedToolName, TEXT("Result"));
				if (!TestTrue(TEXT("the result exists"), Result.IsValid())) { return; }
				TestFalse(TEXT("the overlapping name succeeds"), Result->HasField(TEXT("isError")) && Result->GetBoolField(TEXT("isError")));
				const TSharedPtr<FJsonValue> ReturnValue = ResolvePointer(Result, TEXT("/structuredContent/returnValue"));
				if (TestTrue(TEXT("the nested output schema is used"), ReturnValue.IsValid())) { TestEqual(TEXT("the nested result is preserved"), ReturnValue->AsString(), TEXT("ok")); }
			});
		}

		for (const FString& SuppliedToolName : {FString(TEXT("Nested.Result")), FString(TEXT("McpCallToolNameTest.Nested.Result")), FString(TEXT("McpCallToolNameTest.McpCallToolNameTest.Nested.Result")), FString(TEXT("McpCallToolNameTest."))})
		{
			for (const UE::ModelContextProtocol::EProtocolVersion Version : {UE::ModelContextProtocol::EProtocolVersion::Version2025_11_25, UE::ModelContextProtocol::EProtocolVersion::Version2026_07_28})
			{
				It(FString::Printf(TEXT("rejects invalid tool name %s through protocol %s"), *SuppliedToolName, UE::ModelContextProtocol::ToString(Version)), [this, SuppliedToolName, Version]
				{
					using namespace UE::ModelContextProtocol;
					UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
					const bool bPreviousToolSearch = Settings->bEnableToolSearch;
					const EProtocolVersion PreviousMaximumProtocolVersion = Settings->MaximumProtocolVersion;
					Settings->MaximumProtocolVersion = Version;
					Settings->bEnableToolSearch = true;
					OnToolSearchEnabledChanged().Broadcast();
					ON_SCOPE_EXIT { Settings->MaximumProtocolVersion = PreviousMaximumProtocolVersion; Settings->bEnableToolSearch = bPreviousToolSearch; OnToolSearchEnabledChanged().Broadcast(); };
					UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
					if (!Registry) { AddError(TEXT("registry exists")); return; }
					TArray<TSharedRef<FOutputContractTestToolset>> Toolsets;
					ON_SCOPE_EXIT { for (const TSharedRef<FOutputContractTestToolset>& Toolset : Toolsets) { Registry->UnregisterToolset(Toolset); } };
					for (const FString& ToolsetName : {FString(TEXT("McpCallToolNameTest")), FString(TEXT("McpCallToolNameTest.Nested")), FString(TEXT("McpCallToolNameTest.McpCallToolNameTest.Nested"))})
					{
						const TSharedRef<FOutputContractTestToolset> Toolset = MakeShared<FOutputContractTestToolset>();
						Toolset->Name = ToolsetName;
						Toolset->OutputSchema = MakeReturnValueOutputSchema(MakeStringSchema());
						Toolset->JsonResult = TEXT("{\"returnValue\":\"ok\"}");
						if (!TestTrue(TEXT("toolset registers"), Registry->RegisterToolset(Toolset))) { return; }
						Toolsets.Add(Toolset);
					}
					FModelContextProtocolServer Server;
					const FString SessionId = TEXT("call-tool-invalid-name-session");
					FServerAccessor::AddInitializedSession(Server, SessionId);
					const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
					Arguments->SetStringField(TEXT("toolset_name"), TEXT("McpCallToolNameTest"));
					Arguments->SetStringField(TEXT("tool_name"), SuppliedToolName);
					const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
					Parameters->SetStringField(TEXT("name"), CallToolName);
					Parameters->SetObjectField(TEXT("arguments"), Arguments);
					const TSharedPtr<FJsonObject> Result = SendRequest(Server, SessionId, TEXT("tools/call"), Parameters, Version);
					for (const TSharedRef<FOutputContractTestToolset>& Toolset : Toolsets)
					{
						TestEqual(FString::Printf(TEXT("toolset %s is not invoked"), *Toolset->Name), Toolset->InvocationCount, 0);
					}
					if (!Result.IsValid()) { return; }
					TestTrue(TEXT("invalid tool name returns an error"), Result->HasField(TEXT("isError")) && Result->GetBoolField(TEXT("isError")));
					const TArray<TSharedPtr<FJsonObject>> TextBlocks = ContentBlocksOfType(Result, TEXT("text"));
					if (TestEqual(TEXT("one error message exists"), TextBlocks.Num(), 1)) { TestTrue(TEXT("the error identifies the invalid tool name"), TextBlocks[0]->GetStringField(TEXT("text")).Contains(TEXT("Expected non-empty unqualified tool name"))); }
				});
			}
		}

		It(TEXT("reports an unknown prefixed toolset without duplicating its name"), [this]
		{
			using namespace UE::ModelContextProtocol;
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bPrevious = Settings->bEnableToolSearch;
			Settings->bEnableToolSearch = true;
			OnToolSearchEnabledChanged().Broadcast();
			ON_SCOPE_EXIT { Settings->bEnableToolSearch = bPrevious; OnToolSearchEnabledChanged().Broadcast(); };
#if !NO_LOGGING
			AddExpectedError(TEXT("Toolset 'McpCallToolNameTest.Missing' not found"), EAutomationExpectedErrorFlags::Contains);
#endif
			FModelContextProtocolServer Server;
			const FString SessionId = TEXT("call-tool-missing-session");
			FServerAccessor::AddInitializedSession(Server, SessionId);
			const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
			Arguments->SetStringField(TEXT("toolset_name"), TEXT("McpCallToolNameTest.Missing"));
			Arguments->SetStringField(TEXT("tool_name"), TEXT("McpCallToolNameTest.Missing.Result"));
			const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
			Parameters->SetStringField(TEXT("name"), CallToolName);
			Parameters->SetObjectField(TEXT("arguments"), Arguments);
			const TSharedPtr<FJsonObject> Result = SendRequest(Server, SessionId, TEXT("tools/call"), Parameters);
			if (!Result.IsValid()) { return; }
			TestTrue(TEXT("unknown toolset returns an error"), Result->GetBoolField(TEXT("isError")));
			const TArray<TSharedPtr<FJsonObject>> TextBlocks = ContentBlocksOfType(Result, TEXT("text"));
			if (TestEqual(TEXT("one error message exists"), TextBlocks.Num(), 1)) { TestTrue(TEXT("the error uses the supplied toolset name"), TextBlocks[0]->GetStringField(TEXT("text")).StartsWith(TEXT("Toolset 'McpCallToolNameTest.Missing' not found"))); }
		});
	});

	Describe(TEXT("metatool schema discovery"), [this]
	{
		It(TEXT("uses schema parameters and preserves source schemas"), [this]
		{
			using namespace UE::ModelContextProtocol;
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bPrevious = Settings->bEnableToolSearch;
			Settings->bEnableToolSearch = true;
			OnToolSearchEnabledChanged().Broadcast();
			ON_SCOPE_EXIT { Settings->bEnableToolSearch = bPrevious; OnToolSearchEnabledChanged().Broadcast(); };
			UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			if (!TestNotNull(TEXT("registry exists"), Registry))
			{
				return;
			}
			const TSharedRef<FOutputContractTestToolset> Toolset = MakeShared<FOutputContractTestToolset>();
			Toolset->OutputSchema = MakeReturnValueOutputSchema(MakeStringSchema());
			if (!TestTrue(TEXT("toolset registers"), Registry->RegisterToolset(Toolset)))
			{
				return;
			}
			ON_SCOPE_EXIT { Registry->UnregisterToolset(Toolset); };
			const TSharedPtr<IModelContextProtocolTool> Tool = IModelContextProtocolModule::GetChecked().FindTool(DescribeToolsetsName);
			if (!TestTrue(TEXT("describe_toolsets exists"), Tool.IsValid()))
			{
				return;
			}
			const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
			Arguments->SetArrayField(TEXT("toolset_names"), {MakeShared<FJsonValueString>(Toolset->GetToolsetName())});
			for (const int32 IncludeSchemasOption : {-1, 0, 1, 0, -1})
			{
				Arguments->RemoveField(TEXT("include_schemas"));
				if (IncludeSchemasOption >= 0)
				{
					Arguments->SetBoolField(TEXT("include_schemas"), IncludeSchemasOption == 1);
				}
				const TArray<TSharedPtr<FJsonObject>> Blocks = ContentBlocksOfType(Tool->Run(Arguments).JsonObject, TEXT("text"));
				if (!TestEqual(TEXT("one text response"), Blocks.Num(), 1))
				{
					return;
				}
				const TSharedPtr<FJsonObject> Answer = ParseObject(Blocks[0]->GetStringField(TEXT("text")));
				const TSharedPtr<FJsonObject> Schema = DescribedToolsetOf(Answer, Toolset->GetToolsetName());
				if (!TestTrue(TEXT("toolset remains available"), Schema.IsValid()))
				{
					return;
				}
				const TSharedPtr<FJsonObject> Descriptor = Schema->GetArrayField(TEXT("tools"))[0]->AsObject();
				const bool bExpected = IncludeSchemasOption == 1;
				TestEqual(TEXT("input schema follows the current request"), Descriptor->HasField(TEXT("inputSchema")), bExpected);
				TestEqual(TEXT("output schema follows the current request"), Descriptor->HasField(TEXT("outputSchema")), bExpected);
				TestEqual(TEXT("description is preserved"), Descriptor->GetStringField(TEXT("description")), Toolset->GetToolsetDescription());
				TestTrue(TEXT("annotations are preserved"), Descriptor->HasField(TEXT("annotations")));
			}
			const TSharedPtr<FJsonObject> Source = Toolset->GetJsonSchema().GetJsonObject()->GetArrayField(TEXT("tools"))[0]->AsObject();
			TestTrue(TEXT("shared input schema remains"), Source->HasField(TEXT("inputSchema")));
			TestTrue(TEXT("shared output schema remains"), Source->GetObjectField(TEXT("outputSchema")) == Toolset->OutputSchema);
			TestTrue(TEXT("raw output schema keeps returnValue"), Toolset->OutputSchema->GetObjectField(TEXT("properties"))->HasField(TEXT("returnValue")));
		});

		It(TEXT("rejects non-Boolean schema overrides"), [this]
		{
			using namespace UE::ModelContextProtocol;
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bPrevious = Settings->bEnableToolSearch;
			Settings->bEnableToolSearch = true;
			OnToolSearchEnabledChanged().Broadcast();
			ON_SCOPE_EXIT { Settings->bEnableToolSearch = bPrevious; OnToolSearchEnabledChanged().Broadcast(); };
			const TSharedPtr<IModelContextProtocolTool> Tool = IModelContextProtocolModule::GetChecked().FindTool(DescribeToolsetsName);
			if (!TestTrue(TEXT("describe_toolsets exists"), Tool.IsValid()))
			{
				return;
			}
			for (const TCHAR* Json : {TEXT("null"), TEXT("0"), TEXT("1"), TEXT("\"true\""), TEXT("[]"), TEXT("{}")})
			{
				const TSharedPtr<FJsonObject> Arguments = ParseObject(FString::Printf(TEXT("{\"toolset_names\":[\"unknown\"],\"include_schemas\":%s}"), Json));
				TestTrue(FString::Printf(TEXT("rejects %s"), Json), Tool->Run(Arguments).JsonObject->GetBoolField(TEXT("isError")));
			}
		});

		It(TEXT("describes toolset batches with one schema read per unique name"), [this]
		{
			using namespace UE::ModelContextProtocol;
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bPrevious = Settings->bEnableToolSearch;
			Settings->bEnableToolSearch = true;
			OnToolSearchEnabledChanged().Broadcast();
			ON_SCOPE_EXIT { Settings->bEnableToolSearch = bPrevious; OnToolSearchEnabledChanged().Broadcast(); };
			UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			if (!TestNotNull(TEXT("registry exists"), Registry))
			{
				return;
			}
			const TSharedRef<FOutputContractTestToolset> First = MakeShared<FOutputContractTestToolset>();
			const TSharedRef<FOutputContractTestToolset> Second = MakeShared<FOutputContractTestToolset>();
			Second->Name = TEXT("McpOtherBatchTest");
			if (!TestTrue(TEXT("first toolset registers"), Registry->RegisterToolset(First)))
			{
				return;
			}
			ON_SCOPE_EXIT { Registry->UnregisterToolset(First); };
			if (!TestTrue(TEXT("second toolset registers"), Registry->RegisterToolset(Second)))
			{
				return;
			}
			ON_SCOPE_EXIT { Registry->UnregisterToolset(Second); };
			const TSharedPtr<IModelContextProtocolTool> Tool = IModelContextProtocolModule::GetChecked().FindTool(DescribeToolsetsName);
			if (!TestTrue(TEXT("describe_toolsets exists"), Tool.IsValid()))
			{
				return;
			}
			const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
			Arguments->SetArrayField(TEXT("toolset_names"), {MakeShared<FJsonValueString>(First->Name), MakeShared<FJsonValueString>(Second->Name), MakeShared<FJsonValueString>(First->Name), MakeShared<FJsonValueString>(TEXT("unknown"))});
			Arguments->SetBoolField(TEXT("include_schemas"), true);
			const int32 FirstReadsBefore = First->SchemaReadCount;
			const int32 SecondReadsBefore = Second->SchemaReadCount;
			const TArray<TSharedPtr<FJsonObject>> Blocks = ContentBlocksOfType(Tool->Run(Arguments).JsonObject, TEXT("text"));
			TestEqual(TEXT("duplicate toolset reads its schema once"), First->SchemaReadCount - FirstReadsBefore, 1);
			TestEqual(TEXT("other toolset reads its schema once"), Second->SchemaReadCount - SecondReadsBefore, 1);
			if (!TestEqual(TEXT("one batch response"), Blocks.Num(), 1))
			{
				return;
			}
			const TSharedPtr<FJsonObject> Answer = ParseObject(Blocks[0]->GetStringField(TEXT("text")));
			if (!TestTrue(TEXT("batch response parses"), Answer.IsValid()))
			{
				return;
			}
			const TSharedPtr<FJsonObject> Toolsets = Answer->GetObjectField(TEXT("toolsets"));
			TestEqual(TEXT("duplicate toolset names collapse"), Toolsets->Values.Num(), 2);
			TestTrue(TEXT("first toolset has its schema"), Toolsets->HasField(First->Name));
			TestTrue(TEXT("second toolset has its schema"), Toolsets->HasField(Second->Name));
			TestEqual(TEXT("unknown toolset has one individual error"), Answer->GetObjectField(TEXT("errors"))->Values.Num(), 1);
			TestTrue(TEXT("unknown toolset error keeps its name"), Answer->GetObjectField(TEXT("errors"))->HasField(TEXT("unknown")));
		});

		It(TEXT("describes every listed toolset in one response with an object input schema on each tool"), [this]
		{
			// The standalone Epic Developer Assistant sends this request with every toolset list_toolsets lists. When the call fails,
			// it falls back to the tool search tools. It leaves out a toolset without a tools array and a tool whose inputSchema is not
			// a JSON object. Its chat service rejects the whole request when any input schema's type is not "object".
			using namespace UE::ModelContextProtocol;
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bPrevious = Settings->bEnableToolSearch;
			Settings->bEnableToolSearch = true;
			OnToolSearchEnabledChanged().Broadcast();
			ON_SCOPE_EXIT { Settings->bEnableToolSearch = bPrevious; OnToolSearchEnabledChanged().Broadcast(); };
			UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			const TSharedPtr<IModelContextProtocolTool> Tool = IModelContextProtocolModule::GetChecked().FindTool(DescribeToolsetsName);
			if (!TestNotNull(TEXT("registry exists"), Registry) || !TestTrue(TEXT("describe_toolsets exists"), Tool.IsValid()))
			{
				return;
			}
			const TSharedRef<FOutputContractTestToolset> Toolset = MakeShared<FOutputContractTestToolset>();
			if (!TestTrue(TEXT("toolset registers"), Registry->RegisterToolset(Toolset)))
			{
				return;
			}
			ON_SCOPE_EXIT { Registry->UnregisterToolset(Toolset); };
			TArray<TSharedPtr<FJsonValue>> Names;
			Registry->ForEachToolset([&Names](const FString& Name, const UE::ToolsetRegistry::FToolset& Listed)
			{
				// list_toolsets lists exactly these toolsets.
				if (Listed.AnswersUnattributedCalls())
				{
					Names.Add(MakeShared<FJsonValueString>(Name));
				}
			});
			const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
			Arguments->SetArrayField(TEXT("toolset_names"), Names);
			Arguments->SetBoolField(TEXT("include_schemas"), true);
			const TSharedPtr<FJsonObject> Result = Tool->Run(Arguments).JsonObject;
			const TArray<TSharedPtr<FJsonObject>> Blocks = ContentBlocksOfType(Result, TEXT("text"));
			bool bIsError = false;
			Result->TryGetBoolField(TEXT("isError"), bIsError);
			if (!TestFalse(TEXT("the whole catalog is described in one response"), bIsError) || !TestEqual(TEXT("one text response"), Blocks.Num(), 1))
			{
				AddInfo(Blocks.IsEmpty() ? FString() : Blocks[0]->GetStringField(TEXT("text")));
				return;
			}
			const FString Text = Blocks[0]->GetStringField(TEXT("text"));
			const TSharedPtr<FJsonObject> Answer = ParseObject(Text);
			const TSharedPtr<FJsonObject>* Described = nullptr;
			const TSharedPtr<FJsonObject>* Errors = nullptr;
			if (!TestTrue(TEXT("the response has toolsets and errors"), Answer.IsValid() && Answer->TryGetObjectField(TEXT("toolsets"), Described) && Described && Answer->TryGetObjectField(TEXT("errors"), Errors) && Errors) || !Described || !Errors)
			{
				return;
			}
			for (const auto& Error : (*Errors)->Values)
			{
				AddError(FString::Printf(TEXT("describe_toolsets could not describe the listed toolset '%s': %s"), *Error.Key, *Error.Value->AsString()));
			}
			TestEqual(TEXT("every listed toolset is described"), (*Described)->Values.Num(), Names.Num());
			TestTrue(TEXT("the test toolset is described"), (*Described)->HasField(Toolset->Name));
			int32 ToolCount = 0;
			for (const auto& DescribedToolset : (*Described)->Values)
			{
				const TSharedPtr<FJsonObject>* ToolsetObject = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
				if (!DescribedToolset.Value->TryGetObject(ToolsetObject) || !ToolsetObject || !(*ToolsetObject)->TryGetArrayField(TEXT("tools"), Tools) || !Tools)
				{
					AddError(FString::Printf(TEXT("Toolset '%s' is described without a tools array."), *DescribedToolset.Key));
					continue;
				}
				TArray<FString> ToolsWithoutInputSchema;
				for (const TSharedPtr<FJsonValue>& ToolValue : *Tools)
				{
					++ToolCount;
					const TSharedPtr<FJsonObject>* ToolObject = nullptr;
					const TSharedPtr<FJsonObject>* InputSchema = nullptr;
					if (!ToolValue->TryGetObject(ToolObject) || !ToolObject)
					{
						ToolsWithoutInputSchema.Add(TEXT("(a tool entry that is not an object)"));
					}
					else if (FString SchemaType; !(*ToolObject)->TryGetObjectField(TEXT("inputSchema"), InputSchema) || !InputSchema || !(*InputSchema)->TryGetStringField(TEXT("type"), SchemaType) || SchemaType != TEXT("object"))
					{
						FString ToolName;
						(*ToolObject)->TryGetStringField(TEXT("name"), ToolName);
						ToolsWithoutInputSchema.Add(ToolName);
					}
				}
				if (!ToolsWithoutInputSchema.IsEmpty())
				{
					constexpr int32 MaximumListedTools = 10;
					const int32 ToolsWithoutInputSchemaCount = ToolsWithoutInputSchema.Num();
					ToolsWithoutInputSchema.SetNum(FMath::Min(ToolsWithoutInputSchemaCount, MaximumListedTools));
					AddError(FString::Printf(TEXT("Toolset '%s' describes %d tools without an object input schema: %s%s"), *DescribedToolset.Key, ToolsWithoutInputSchemaCount, *FString::Join(ToolsWithoutInputSchema, TEXT(", ")), ToolsWithoutInputSchemaCount > MaximumListedTools ? TEXT(", ...") : TEXT("")));
				}
			}
			// IsJsonObjectSerializable charges each value in a container against this budget and rejects the response once it runs out.
			constexpr int64 JsonValueBudget = 1048576 - 1;
			int64 JsonValueCount = 0;
			TArray<TSharedPtr<FJsonValue>> Pending = {MakeShared<FJsonValueObject>(Answer)};
			while (!Pending.IsEmpty())
			{
				const TSharedPtr<FJsonValue> Value = Pending.Pop();
				const TSharedPtr<FJsonObject>* Object = nullptr;
				const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
				if (Value->TryGetObject(Object) && Object)
				{
					JsonValueCount += (*Object)->Values.Num();
					for (const auto& Field : (*Object)->Values)
					{
						Pending.Add(Field.Value);
					}
				}
				else if (Value->TryGetArray(Array) && Array)
				{
					JsonValueCount += Array->Num();
					Pending.Append(*Array);
				}
			}
			AddInfo(FString::Printf(TEXT("Described %d tools in %d toolsets with %lld of the %lld JSON values the response may contain, in %d characters."), ToolCount, (*Described)->Values.Num(), JsonValueCount, JsonValueBudget, Text.Len()));
			if (JsonValueCount > JsonValueBudget / 2)
			{
				AddWarning(TEXT("Describing every listed toolset uses over half of the JSON values describe_toolsets may return in one response."));
			}
		});

		It(TEXT("describes qualified and top-level tools without collisions"), [this]
		{
			using namespace UE::ModelContextProtocol;
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bPrevious = Settings->bEnableToolSearch;
			Settings->bEnableToolSearch = true;
			OnToolSearchEnabledChanged().Broadcast();
			ON_SCOPE_EXIT { Settings->bEnableToolSearch = bPrevious; OnToolSearchEnabledChanged().Broadcast(); };
			UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			if (!TestNotNull(TEXT("registry exists"), Registry))
			{
				return;
			}
			const TSharedRef<FOutputContractTestToolset> First = MakeShared<FOutputContractTestToolset>();
			First->OutputSchema = MakeReturnValueOutputSchema(FJsonSchemaGenerator::UStructToJsonSchemaObject(FToolsetImage::StaticStruct()).ToSharedRef());
			const FString SiblingName = First->GetToolsetName() + TEXT(".Sibling");
			const TSharedRef<FJsonObject> Sibling = MakeShared<FJsonObject>();
			Sibling->SetStringField(TEXT("name"), SiblingName);
			Sibling->SetObjectField(TEXT("inputSchema"), MakeShared<FJsonObject>());
			First->AdditionalTools.Add(MakeShared<FJsonValueObject>(Sibling));
			const TSharedRef<FOutputContractTestToolset> Second = MakeShared<FOutputContractTestToolset>();
			Second->Name = TEXT("McpOtherDiscoveryTest");
			Second->bBareToolName = true;
			if (!TestTrue(TEXT("first toolset registers"), Registry->RegisterToolset(First)))
			{
				return;
			}
			ON_SCOPE_EXIT { Registry->UnregisterToolset(First); };
			if (!TestTrue(TEXT("second toolset registers"), Registry->RegisterToolset(Second)))
			{
				return;
			}
			ON_SCOPE_EXIT { if (Registry->Find(Second->GetToolsetName()).IsValid()) { Registry->UnregisterToolset(Second); } };
			const TSharedPtr<IModelContextProtocolTool> Tool = IModelContextProtocolModule::GetChecked().FindTool(DescribeToolsName);
			if (!TestTrue(TEXT("describe_tools exists"), Tool.IsValid()))
			{
				return;
			}
			const TSharedRef<FMockModelContextProtocolTool> TopLevel = MakeShared<FMockModelContextProtocolTool>();
			TopLevel->Name = TEXT("Native.Result");
			TopLevel->OutputSchema = MakeShared<FJsonObject>();
			TopLevel->OutputSchema->SetStringField(TEXT("type"), TEXT("object"));
			if (!TestTrue(TEXT("top-level tool registers"), IModelContextProtocolModule::GetChecked().AddTool(TopLevel)))
			{
				return;
			}
			ON_SCOPE_EXIT { IModelContextProtocolModule::GetChecked().RemoveTool(TopLevel); };
			const FString FirstName = First->GetToolsetName() + TEXT(".Result");
			const FString SecondName = Second->GetToolsetName() + TEXT(".Result");
			const TSharedRef<FMockModelContextProtocolTool> CollidingNative = MakeShared<FMockModelContextProtocolTool>();
			CollidingNative->Name = FirstName;
			CollidingNative->InputSchema = MakeShared<FJsonObject>();
			CollidingNative->InputSchema->SetStringField(TEXT("type"), TEXT("string"));
			if (!TestTrue(TEXT("colliding native tool registers"), IModelContextProtocolModule::GetChecked().AddTool(CollidingNative)))
			{
				return;
			}
			ON_SCOPE_EXIT { IModelContextProtocolModule::GetChecked().RemoveTool(CollidingNative); };
			const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
			Arguments->SetArrayField(TEXT("tool_names"), {MakeShared<FJsonValueString>(FirstName), MakeShared<FJsonValueString>(SiblingName), MakeShared<FJsonValueString>(SecondName), MakeShared<FJsonValueString>(DescribeToolsName), MakeShared<FJsonValueString>(TopLevel->Name), MakeShared<FJsonValueString>(FirstName), MakeShared<FJsonValueString>(TEXT("unknown")), MakeShared<FJsonValueString>(First->GetToolsetName() + TEXT(".Missing"))});
			FModelContextProtocolServer Server;
			const FString SessionId = TEXT("describe-tools-session");
			FServerAccessor::AddInitializedSession(Server, SessionId);
			const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
			Parameters->SetStringField(TEXT("name"), DescribeToolsName);
			Parameters->SetObjectField(TEXT("arguments"), Arguments);
			const int32 FirstReadsBefore = First->SchemaReadCount;
			const int32 SecondReadsBefore = Second->SchemaReadCount;
			const TArray<TSharedPtr<FJsonObject>> Blocks = ContentBlocksOfType(SendRequest(Server, SessionId, TEXT("tools/call"), Parameters), TEXT("text"));
			TestEqual(TEXT("multiple tools and duplicates read their toolset schema once"), First->SchemaReadCount - FirstReadsBefore, 1);
			TestEqual(TEXT("other toolset schema is read once"), Second->SchemaReadCount - SecondReadsBefore, 1);
			if (!TestEqual(TEXT("one text response"), Blocks.Num(), 1))
			{
				return;
			}
			const TSharedPtr<FJsonObject> Answer = ParseObject(Blocks[0]->GetStringField(TEXT("text")));
			if (!TestTrue(TEXT("response parses"), Answer.IsValid()))
			{
				return;
			}
			const TSharedPtr<FJsonObject> Tools = Answer->GetObjectField(TEXT("tools"));
			TestEqual(TEXT("duplicate names collapse"), Tools->Values.Num(), 5);
			TestTrue(TEXT("another tool from the same toolset resolves"), Tools->HasField(SiblingName));
			TestEqual(TEXT("unknown names have individual errors"), Answer->GetObjectField(TEXT("errors"))->Values.Num(), 2);
			if (!TestTrue(TEXT("both qualified names resolve"), Tools->HasField(FirstName) && Tools->HasField(SecondName)))
			{
				return;
			}
			TestEqual(TEXT("bare schema name becomes qualified"), Tools->GetObjectField(SecondName)->GetStringField(TEXT("name")), SecondName);
			const TSharedPtr<FJsonObject> Descriptor = Tools->GetObjectField(FirstName);
			TestTrue(TEXT("input schema exists"), Descriptor->HasField(TEXT("inputSchema")));
			TestEqual(TEXT("qualified toolset schema takes precedence over a native name collision"), Descriptor->GetObjectField(TEXT("inputSchema"))->GetStringField(TEXT("type")), TEXT("object"));
			const TSharedPtr<FJsonObject> ProjectedImage = Descriptor->GetObjectField(TEXT("outputSchema"))->GetObjectField(TEXT("properties"))->GetObjectField(TEXT("returnValue"));
			const TArray<TSharedPtr<FJsonValue>>* ProjectedTypes = nullptr;
			if (TestTrue(TEXT("image output uses MCP schema projection"), ProjectedImage->TryGetArrayField(TEXT("type"), ProjectedTypes) && ProjectedTypes->Num() == 2))
			{
				TestEqual(TEXT("image output is an object"), (*ProjectedTypes)[0]->AsString(), TEXT("object"));
				TestEqual(TEXT("image output accepts null"), (*ProjectedTypes)[1]->AsString(), TEXT("null"));
			}
			const TSharedPtr<FJsonObject>* ImageProperties = nullptr;
			const TSharedPtr<FJsonObject>* UriSchema = nullptr;
			TestTrue(TEXT("image output has a URI"), ProjectedImage->TryGetObjectField(TEXT("properties"), ImageProperties) && (*ImageProperties)->TryGetObjectField(TEXT("uri"), UriSchema) && (*UriSchema)->GetStringField(TEXT("type")) == TEXT("string"));
			TestTrue(TEXT("read annotation becomes readOnlyHint"), Descriptor->GetObjectField(TEXT("annotations"))->GetBoolField(TEXT("readOnlyHint")));
			const FString MixedCaseName = FirstName.ToLower();
			const TSharedRef<FJsonObject> MixedCaseArguments = MakeShared<FJsonObject>();
			MixedCaseArguments->SetArrayField(TEXT("tool_names"), {MakeShared<FJsonValueString>(MixedCaseName)});
			const TArray<TSharedPtr<FJsonObject>> MixedCaseBlocks = ContentBlocksOfType(Tool->Run(MixedCaseArguments).JsonObject, TEXT("text"));
			if (TestEqual(TEXT("mixed-case request returns one text response"), MixedCaseBlocks.Num(), 1))
			{
				const TSharedPtr<FJsonObject> MixedCaseAnswer = ParseObject(MixedCaseBlocks[0]->GetStringField(TEXT("text")));
				if (TestTrue(TEXT("mixed-case response parses"), MixedCaseAnswer.IsValid()))
				{
					const TSharedPtr<FJsonObject> MixedCaseTools = MixedCaseAnswer->GetObjectField(TEXT("tools"));
					if (TestEqual(TEXT("mixed-case request resolves one tool"), MixedCaseTools->Values.Num(), 1))
					{
						TestTrue(TEXT("response key preserves request casing"), MixedCaseTools->Values.CreateConstIterator().Key().ToView().Equals(FStringView(MixedCaseName), ESearchCase::CaseSensitive));
						TestTrue(TEXT("descriptor name preserves canonical casing"), MixedCaseTools->GetObjectField(MixedCaseName)->GetStringField(TEXT("name")).Equals(FirstName, ESearchCase::CaseSensitive));
					}
				}
			}
			TestTrue(TEXT("top-level schema exists"), Tools->GetObjectField(DescribeToolsName)->HasField(TEXT("inputSchema")));
			TestTrue(TEXT("top-level annotations exist"), Tools->GetObjectField(DescribeToolsName)->GetObjectField(TEXT("annotations"))->GetBoolField(TEXT("readOnlyHint")));
			TestTrue(TEXT("top-level input schema is preserved"), Tools->GetObjectField(TopLevel->Name)->GetObjectField(TEXT("inputSchema"))->GetStringField(TEXT("type")) == TEXT("object"));
			TestTrue(TEXT("top-level output schema is preserved"), Tools->GetObjectField(TopLevel->Name)->GetObjectField(TEXT("outputSchema"))->GetStringField(TEXT("type")) == TEXT("object"));
			TopLevel->InputSchema->SetObjectField(TEXT("cycle"), TopLevel->InputSchema);
			ON_SCOPE_EXIT { TopLevel->InputSchema->RemoveField(TEXT("cycle")); };
			const TArray<TSharedPtr<FJsonObject>> UnsafeBlocks = ContentBlocksOfType(Tool->Run(Arguments).JsonObject, TEXT("text"));
			if (!TestEqual(TEXT("unsafe descriptor returns one text response"), UnsafeBlocks.Num(), 1))
			{
				return;
			}
			const TSharedPtr<FJsonObject> UnsafeAnswer = ParseObject(UnsafeBlocks[0]->GetStringField(TEXT("text")));
			if (!TestTrue(TEXT("unsafe descriptor response parses"), UnsafeAnswer.IsValid()))
			{
				return;
			}
			TestTrue(TEXT("unsafe top-level schema has an individual error"), UnsafeAnswer->GetObjectField(TEXT("errors"))->HasField(TopLevel->Name));
			TestTrue(TEXT("valid batch entries survive an unsafe schema"), UnsafeAnswer->GetObjectField(TEXT("tools"))->HasField(FirstName));
			TopLevel->InputSchema->RemoveField(TEXT("cycle"));
			const TSharedRef<FJsonObject> InvalidSibling = MakeShared<FJsonObject>();
			InvalidSibling->SetStringField(TEXT("name"), First->GetToolsetName() + TEXT(".Invalid"));
			InvalidSibling->SetObjectField(TEXT("inputSchema"), InvalidSibling);
			ON_SCOPE_EXIT { InvalidSibling->RemoveField(TEXT("inputSchema")); };
			First->AdditionalTools.Add(MakeShared<FJsonValueObject>(InvalidSibling));
			const TArray<TSharedPtr<FJsonObject>> SiblingBlocks = ContentBlocksOfType(Tool->Run(Arguments).JsonObject, TEXT("text"));
			if (!TestEqual(TEXT("invalid sibling returns one text response"), SiblingBlocks.Num(), 1))
			{
				return;
			}
			const TSharedPtr<FJsonObject> SiblingAnswer = ParseObject(SiblingBlocks[0]->GetStringField(TEXT("text")));
			if (!TestTrue(TEXT("invalid sibling response parses"), SiblingAnswer.IsValid()))
			{
				return;
			}
			TestTrue(TEXT("valid tool survives an invalid sibling schema"), SiblingAnswer->GetObjectField(TEXT("tools"))->HasField(FirstName));
			First->SetNameFilters({FirstName}, {});
			const TArray<TSharedPtr<FJsonObject>> DisabledBlocks = ContentBlocksOfType(Tool->Run(Arguments).JsonObject, TEXT("text"));
			if (!TestEqual(TEXT("disabled tool returns one text response"), DisabledBlocks.Num(), 1))
			{
				return;
			}
			const TSharedPtr<FJsonObject> DisabledAnswer = ParseObject(DisabledBlocks[0]->GetStringField(TEXT("text")));
			if (!TestTrue(TEXT("disabled tool response parses"), DisabledAnswer.IsValid()))
			{
				return;
			}
			TestTrue(TEXT("disabled tool cannot resolve to a colliding native tool"), DisabledAnswer->GetObjectField(TEXT("errors"))->HasField(FirstName));
			TestFalse(TEXT("disabled tool has no descriptor"), DisabledAnswer->GetObjectField(TEXT("tools"))->HasField(FirstName));
			First->SetNameFilters({}, {});
			First->AdditionalTools.Reset();
			InvalidSibling->RemoveField(TEXT("inputSchema"));
			Registry->UnregisterToolset(Second);
			const TSharedPtr<IModelContextProtocolTool> RefreshedTool = IModelContextProtocolModule::GetChecked().FindTool(DescribeToolsName);
			if (!TestTrue(TEXT("refresh keeps describe_tools"), RefreshedTool.IsValid()))
			{
				return;
			}
			const TArray<TSharedPtr<FJsonObject>> RefreshedBlocks = ContentBlocksOfType(RefreshedTool->Run(Arguments).JsonObject, TEXT("text"));
			if (!TestEqual(TEXT("refresh returns one text response"), RefreshedBlocks.Num(), 1))
			{
				return;
			}
			TestTrue(TEXT("removed toolset becomes unavailable"), ParseObject(RefreshedBlocks[0]->GetStringField(TEXT("text")))->GetObjectField(TEXT("errors"))->HasField(SecondName));
			TestFalse(TEXT("source annotations remain unchanged"), First->GetJsonSchema().GetJsonObject()->GetArrayField(TEXT("tools"))[0]->AsObject()->GetObjectField(TEXT("annotations"))->HasField(TEXT("readOnlyHint")));
		});

		It(TEXT("rejects malformed tool name batches without coercion"), [this]
		{
			using namespace UE::ModelContextProtocol;
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bPrevious = Settings->bEnableToolSearch;
			Settings->bEnableToolSearch = true;
			OnToolSearchEnabledChanged().Broadcast();
			ON_SCOPE_EXIT { Settings->bEnableToolSearch = bPrevious; OnToolSearchEnabledChanged().Broadcast(); };
			const TSharedPtr<IModelContextProtocolTool> Tool = IModelContextProtocolModule::GetChecked().FindTool(DescribeToolsName);
			if (!TestTrue(TEXT("describe_tools exists"), Tool.IsValid()))
			{
				return;
			}
			TestTrue(TEXT("null parameters fail"), Tool->Run(nullptr).JsonObject->GetBoolField(TEXT("isError")));
			for (const TCHAR* Json : {TEXT("{}"), TEXT("{\"tool_names\":null}"), TEXT("{\"tool_names\":[]}"), TEXT("{\"tool_names\":\"describe_tools\"}"), TEXT("{\"tool_names\":[\"\"]}"), TEXT("{\"tool_names\":[0]}"), TEXT("{\"tool_names\":[true]}"), TEXT("{\"tool_names\":[null]}"), TEXT("{\"tool_names\":[{}]}"), TEXT("{\"tool_names\":[[]]}"), TEXT("{\"tool_names\":[\"describe_tools\",false]}")})
			{
				TestTrue(FString::Printf(TEXT("rejects %s"), Json), Tool->Run(ParseObject(Json)).JsonObject->GetBoolField(TEXT("isError")));
			}
		});
	});

#if !NO_LOGGING
	It(TEXT("escapes producer controls in media diagnostics"), [this]
	{
		AddExpectedError(TEXT("emitted null at media slot"), EAutomationExpectedErrorFlags::Contains, 1);
		const TSharedPtr<FJsonObject> ImageSchema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FToolsetImage::StaticStruct());
		const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
		Properties->SetObjectField(TEXT("image\nslot"), ImageSchema);
		const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetObjectField(TEXT("properties"), Properties);
		FStringOutputDevice LogOutput;
		{
			FLogScopedVerbosityOverride VerbosityOverride(&LogModelContextProtocol, ELogVerbosity::VeryVerbose);
			GLog->AddOutputDevice(&LogOutput);
			ON_SCOPE_EXIT { GLog->RemoveOutputDevice(&LogOutput); };
			Transform(TEXT("{\"image\\nslot\":null}"), Schema, TEXT("tool\rname"));
			GLog->FlushThreadedLogs();
		}
		TestTrue(TEXT("tool name controls are escaped"), LogOutput.Contains(TEXT("tool\\u000Dname")));
		TestTrue(TEXT("media pointer controls are escaped"), LogOutput.Contains(TEXT("/image\\u000Aslot")));
		TestFalse(TEXT("raw tool name controls are absent"), LogOutput.Contains(TEXT("tool\rname")));
		TestFalse(TEXT("raw media pointer controls are absent"), LogOutput.Contains(TEXT("/image\nslot")));
	});

#endif

	Describe(TEXT("JsonContainerDepth"), [this]()
	{
		for (const UE::ModelContextProtocol::EProtocolVersion Version : {UE::ModelContextProtocol::EProtocolVersion::Version2025_11_25, UE::ModelContextProtocol::EProtocolVersion::Version2026_07_28})
		{
			for (const FString Shape : {TEXT("array"), TEXT("object"), TEXT("mixed"), TEXT("duplicate")})
			{
				for (const int32 Depth : {UE::ModelContextProtocol::MaximumJsonContainerDepth - 1, UE::ModelContextProtocol::MaximumJsonContainerDepth, UE::ModelContextProtocol::MaximumJsonContainerDepth + 1})
				{
					It(FString::Printf(TEXT("handles %s result containers at depth %d for %s"), *Shape, Depth, UE::ModelContextProtocol::ToString(Version)), [this, Shape, Depth, Version]()
					{
						FString Json = Shape == TEXT("duplicate") ? TEXT("{\"child\":") : TEXT("");
						FString Closings;
						for (int32 Index = Shape == TEXT("duplicate") ? 1 : 0; Index < Depth; ++Index)
						{
							const bool bObject = Shape == TEXT("object") || (Shape == TEXT("mixed") && Index % 2 == 0);
							Json += bObject ? TEXT("{\"child\":") : TEXT("[");
							Closings.InsertAt(0, bObject ? TEXT('}') : TEXT(']'));
						}
						Json += TEXT("0") + Closings;
						if (Shape == TEXT("duplicate")) { Json += TEXT(",\"child\":0}"); }
						const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
						Schema->SetStringField(TEXT("type"), Shape == TEXT("array") ? TEXT("array") : TEXT("object"));
						const FModelContextProtocolToolResult Result = Transform(Json, Schema, TEXT("T"), Version);
						const bool bExceedsLimit = Depth > UE::ModelContextProtocol::MaximumJsonContainerDepth;
						bool bIsError = false;
						Result.JsonObject->TryGetBoolField(TEXT("isError"), bIsError);
						TestEqual(TEXT("the result respects the container boundary"), bIsError, bExceedsLimit);
						const TArray<TSharedPtr<FJsonObject>> TextBlocks = ContentBlocksOfType(Result.JsonObject, TEXT("text"));
						if (!TestEqual(TEXT("the result contains one text block"), TextBlocks.Num(), 1)) { return; }
						TestEqual(TEXT("text is preserved or gives a distinct depth error"), TextBlocks[0]->GetStringField(TEXT("text")), bExceedsLimit ? FString::Printf(TEXT("Tool 'T' result exceeds the maximum JSON container depth of %d."), UE::ModelContextProtocol::MaximumJsonContainerDepth) : Json);
						const bool bStructured = !bExceedsLimit && (Shape != TEXT("array") || Version == UE::ModelContextProtocol::EProtocolVersion::Version2026_07_28);
						TestEqual(TEXT("depth errors publish no structured content"), Result.JsonObject->HasField(TEXT("structuredContent")), bStructured);
						TestEqual(TEXT("depth errors publish no image blocks"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 0);
						const TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
						Response->SetObjectField(TEXT("result"), Result.JsonObject);
						TestFalse(TEXT("accepted response envelopes serialize"), SerializeValue(MakeShared<FJsonValueObject>(Response)).IsEmpty());
					});
				}
			}
		}

		It(TEXT("leaves no-schema result strings unrestricted"), [this]()
		{
			FString Json;
			for (int32 Depth = 0; Depth <= UE::ModelContextProtocol::MaximumJsonContainerDepth; ++Depth) { Json += TEXT("["); }
			Json += TEXT("0");
			for (int32 Depth = 0; Depth <= UE::ModelContextProtocol::MaximumJsonContainerDepth; ++Depth) { Json += TEXT("]"); }
			const FModelContextProtocolToolResult Result = Transform(Json, nullptr);
			const TArray<TSharedPtr<FJsonObject>> TextBlocks = ContentBlocksOfType(Result.JsonObject, TEXT("text"));
			if (TestEqual(TEXT("unparsed output remains one text block"), TextBlocks.Num(), 1)) { TestEqual(TEXT("unparsed output stays unchanged"), TextBlocks[0]->GetStringField(TEXT("text")), Json); }
		});

		It(TEXT("checks media fields that extraction discards"), [this]()
		{
			const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FToolsetImage::StaticStruct());
			FString Json = TEXT("{\"mimeType\":\"image/png\",\"data\":\"AA==\",\"extra\":");
			for (int32 Depth = 0; Depth < UE::ModelContextProtocol::MaximumJsonContainerDepth; ++Depth) { Json += TEXT("["); }
			Json += TEXT("0");
			for (int32 Depth = 0; Depth < UE::ModelContextProtocol::MaximumJsonContainerDepth; ++Depth) { Json += TEXT("]"); }
			Json += TEXT("}");
			const FModelContextProtocolToolResult Result = Transform(Json, Schema);
			if (!TestTrue(TEXT("adapter result exists"), Result.JsonObject.IsValid())) { return; }
			bool bIsError = false;
			TestTrue(TEXT("discarded deep fields produce an error field"), Result.JsonObject->TryGetBoolField(TEXT("isError"), bIsError));
			TestTrue(TEXT("discarded deep fields still cause a tool error"), bIsError);
			TestEqual(TEXT("rejection occurs before media publication"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 0);
		});
	});

	Describe(TEXT("RawOutputContract"), [this]
	{
		struct FJsonCase
		{
			const TCHAR* SchemaType;
			const TCHAR* Json;
			EJson ValueType;
		};
		for (const FJsonCase& Case : {FJsonCase{TEXT("object"), TEXT("{\"status\":\"ok\"}"), EJson::Object}, FJsonCase{TEXT("array"), TEXT("[1,\"two\",null]"), EJson::Array}, FJsonCase{TEXT("string"), TEXT("\"hello\""), EJson::String}, FJsonCase{TEXT("number"), TEXT("9007199254740993"), EJson::Number}, FJsonCase{TEXT("boolean"), TEXT("true"), EJson::Boolean}, FJsonCase{TEXT("null"), TEXT("null"), EJson::Null}})
		{
			It(FString::Printf(TEXT("preserves the declared %s result type"), Case.SchemaType), [this, Case]
			{
				const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
				Schema->SetStringField(TEXT("type"), Case.SchemaType);
				const FModelContextProtocolToolResult Result = Transform(Case.Json, Schema, TEXT("T"), UE::ModelContextProtocol::EProtocolVersion::Version2026_07_28);
				const TSharedPtr<FJsonValue> StructuredContent = Result.JsonObject->TryGetField(TEXT("structuredContent"));
				if (TestTrue(TEXT("declared output has structured content"), StructuredContent.IsValid()))
				{
					TestEqual(TEXT("structured output keeps its declared JSON type"), StructuredContent->Type, Case.ValueType);
					if (Case.ValueType == EJson::Number)
					{
						TestEqual(TEXT("structured numeric output keeps its exact value"), StructuredContent->AsString(), Case.Json);
					}
				}
				const TArray<TSharedPtr<FJsonObject>> TextBlocks = ContentBlocksOfType(Result.JsonObject, TEXT("text"));
				if (TestEqual(TEXT("one compatibility text block remains"), TextBlocks.Num(), 1))
				{
					TestEqual(TEXT("compatibility text is unchanged"), TextBlocks[0]->GetStringField(TEXT("text")), Case.Json);
				}
			});
		}

		It(TEXT("rejects malformed or multiple JSON values for declared output"), [this]
		{
			const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
			const TArray<FString> InvalidValues = {TEXT(""), TEXT(" \t\r\n"), TEXT("not JSON"), TEXT("0,1"), TEXT("0 1"), TEXT("0,\"extra\":true"), TEXT("{\"a\":1},{}"), TEXT("0]"), TEXT("{\"a\":1,}"), TEXT("[1,]"), TEXT("{\"a\":1]"), TEXT("[1,2}"), TEXT("{\"extra\":[}}"), TEXT("True"), TEXT("NULL"), TEXT("NaN"), TEXT("Inf"), TEXT("-Inf"), FString::Printf(TEXT("\"%c\""), TCHAR(0x0001))};
			for (const FString& InvalidJson : InvalidValues)
			{
				const FModelContextProtocolToolResult Result = Transform(InvalidJson, Schema);
				bool bIsError = false;
				Result.JsonObject->TryGetBoolField(TEXT("isError"), bIsError);
				TestTrue(FString::Printf(TEXT("declared output rejects %s"), *InvalidJson.ReplaceCharWithEscapedChar()), bIsError);
			}
		});

		It(TEXT("retains deep non-media output without an extraction error"), [this]
		{
			const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
			TSharedRef<FJsonObject> SchemaNode = Schema;
			FString Json;
			for (int32 Depth = 0; Depth < 66; ++Depth)
			{
				SchemaNode->SetStringField(TEXT("type"), TEXT("object"));
				const TSharedRef<FJsonObject> ChildSchema = MakeShared<FJsonObject>();
				const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
				Properties->SetObjectField(TEXT("value"), ChildSchema);
				SchemaNode->SetObjectField(TEXT("properties"), Properties);
				SchemaNode = ChildSchema;
				Json += TEXT("{\"value\":");
			}
			SchemaNode->SetStringField(TEXT("type"), TEXT("string"));
			Json += TEXT("\"leaf\"");
			for (int32 Depth = 0; Depth < 66; ++Depth)
			{
				Json += TEXT("}");
			}
			const FModelContextProtocolToolResult Result = Transform(Json, Schema);
			bool bIsError = false;
			Result.JsonObject->TryGetBoolField(TEXT("isError"), bIsError);
			TestFalse(TEXT("deep non-media output succeeds"), bIsError);
			TestTrue(TEXT("deep non-media output remains structured"), Result.JsonObject->HasField(TEXT("structuredContent")));
		});

		for (const bool bMalformed : {false, true})
		{
			It(bMalformed ? TEXT("rejects malformed media below the former depth limit") : TEXT("extracts media below the former depth limit"), [this, bMalformed]()
			{
				const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
				TSharedRef<FJsonObject> SchemaNode = Schema;
				FString Json;
				FString Pointer = TEXT("/structuredContent");
				for (int32 Depth = 0; Depth < 66; ++Depth)
				{
					SchemaNode->SetStringField(TEXT("type"), TEXT("object"));
					const TSharedRef<FJsonObject> ChildSchema = MakeShared<FJsonObject>();
					const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
					Properties->SetObjectField(TEXT("value"), ChildSchema);
					SchemaNode->SetObjectField(TEXT("properties"), Properties);
					SchemaNode = ChildSchema;
					Json += TEXT("{\"value\":");
					Pointer += TEXT("/value");
				}
				SchemaNode->Values = FJsonSchemaGenerator::UStructToJsonSchemaObject(FToolsetImage::StaticStruct())->Values;
				Json += bMalformed ? TEXT("{\"mimeType\":\"image/png\",\"data\":\"\"}") : TEXT("{\"mimeType\":\"image/png\",\"data\":\"AA==\"}");
				for (int32 Depth = 0; Depth < 66; ++Depth) { Json += TEXT("}"); }
				if (bMalformed) { AddExpectedError(TEXT("Extraction error"), EAutomationExpectedErrorFlags::Contains, 1); }
				const FModelContextProtocolToolResult Result = Transform(Json, Schema);
				bool bIsError = false;
				Result.JsonObject->TryGetBoolField(TEXT("isError"), bIsError);
				TestEqual(TEXT("deep media validity determines success"), bIsError, bMalformed);
				TestEqual(TEXT("deep media produces no partial image on failure"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), bMalformed ? 0 : 1);
				if (!bMalformed)
				{
					const TSharedPtr<FJsonValue> Slot = ResolvePointer(Result.JsonObject, Pointer);
					if (TestTrue(TEXT("deep media slot exists"), Slot.IsValid())) { TestTrue(TEXT("deep media slot contains a URI"), GetImageSlotUri(Slot).StartsWith(TEXT("urn:toolresult:"))); }
				}
			});
		}

		It(TEXT("walks a recursive schema against a finite result"), [this]()
		{
			const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
			Schema->SetStringField(TEXT("type"), TEXT("object"));
			const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
			Properties->SetObjectField(TEXT("next"), Schema);
			Properties->SetObjectField(TEXT("image"), FJsonSchemaGenerator::UStructToJsonSchemaObject(FToolsetImage::StaticStruct()));
			Schema->SetObjectField(TEXT("properties"), Properties);
			ON_SCOPE_EXIT { Properties->RemoveField(TEXT("next")); };
			const FModelContextProtocolToolResult Result = Transform(TEXT("{\"next\":{\"next\":{\"image\":{\"mimeType\":\"image/png\",\"data\":\"AA==\"}}}}"), Schema);
			TestEqual(TEXT("recursive schema extracts one finite image"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 1);
			TestFalse(TEXT("recursive schema result succeeds"), Result.JsonObject->HasField(TEXT("isError")) && Result.JsonObject->GetBoolField(TEXT("isError")));
		});

		for (const int32 ElementCount : {21844, 21845, 21846})
		{
			It(FString::Printf(TEXT("bounds media extraction work for %d array elements"), ElementCount), [this, ElementCount]()
			{
				const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
				Schema->SetStringField(TEXT("type"), TEXT("array"));
				const TSharedRef<FJsonObject> Items = MakeShared<FJsonObject>();
				Items->SetStringField(TEXT("type"), TEXT("object"));
				const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
				Properties->SetObjectField(TEXT("image"), FJsonSchemaGenerator::UStructToJsonSchemaObject(FToolsetImage::StaticStruct()));
				Items->SetObjectField(TEXT("properties"), Properties);
				Schema->SetObjectField(TEXT("items"), Items);
				FString Json = TEXT("[");
				for (int32 Index = 0; Index < ElementCount; ++Index) { if (Index) { Json += TEXT(","); } Json += TEXT("{}"); }
				Json += TEXT("]");
				const bool bExceedsLimit = ElementCount == 21846;
				if (bExceedsLimit) { AddExpectedError(TEXT("media extraction exceeds the work limit"), EAutomationExpectedErrorFlags::Contains, 1); }
				const FModelContextProtocolToolResult Result = Transform(Json, Schema, TEXT("T"), UE::ModelContextProtocol::EProtocolVersion::Version2026_07_28);
				bool bIsError = false;
				Result.JsonObject->TryGetBoolField(TEXT("isError"), bIsError);
				TestEqual(TEXT("the complete traversal respects the work limit"), bIsError, bExceedsLimit);
				TestEqual(TEXT("work-limit errors publish no partial structured content"), Result.JsonObject->HasField(TEXT("structuredContent")), !bExceedsLimit);
			});
		}

		It(TEXT("preserves a large array without media"), [this]()
		{
			const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
			Schema->SetStringField(TEXT("type"), TEXT("array"));
			const TSharedRef<FJsonObject> Items = MakeShared<FJsonObject>();
			Items->SetStringField(TEXT("type"), TEXT("number"));
			Schema->SetObjectField(TEXT("items"), Items);
			FString Json = TEXT("[");
			for (int32 Index = 0; Index < 65536; ++Index) { if (Index) { Json += TEXT(","); } Json += TEXT("0"); }
			Json += TEXT("]");
			const FModelContextProtocolToolResult Result = Transform(Json, Schema, TEXT("T"), UE::ModelContextProtocol::EProtocolVersion::Version2026_07_28);
			TestFalse(TEXT("non-media array does not exhaust extraction work"), Result.JsonObject->HasField(TEXT("isError")) && Result.JsonObject->GetBoolField(TEXT("isError")));
			if (TestTrue(TEXT("large array retains structured content"), Result.JsonObject->HasField(TEXT("structuredContent")))) { TestEqual(TEXT("all values remain available"), Result.JsonObject->GetArrayField(TEXT("structuredContent")).Num(), 65536); }
		});

		It(TEXT("omits non-object structured content for legacy protocols"), [this]
		{
			const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
			Schema->SetStringField(TEXT("type"), TEXT("string"));
			const FModelContextProtocolToolResult Result = Transform(TEXT("\"legacy\""), Schema);
			TestFalse(TEXT("legacy output omits primitive structured content"), Result.JsonObject->HasField(TEXT("structuredContent")));
			const TArray<TSharedPtr<FJsonObject>> TextBlocks = ContentBlocksOfType(Result.JsonObject, TEXT("text"));
			if (TestEqual(TEXT("legacy output retains one text block"), TextBlocks.Num(), 1))
			{
				TestEqual(TEXT("legacy output retains the primitive text"), TextBlocks[0]->GetStringField(TEXT("text")), FString(TEXT("\"legacy\"")));
			}
		});

		It(TEXT("omits non-object structured content without a negotiated protocol version"), [this]
		{
			const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
			Schema->SetStringField(TEXT("type"), TEXT("string"));
			const FModelContextProtocolToolResult Result = Transform(TEXT("\"version-neutral\""), Schema, TEXT("T"), {});
			TestFalse(TEXT("version-neutral output omits primitive structured content"), Result.JsonObject->HasField(TEXT("structuredContent")));
		});

		It(TEXT("preserves exact numeric values inside structured output"), [this]
		{
			const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
			Schema->SetStringField(TEXT("type"), TEXT("object"));
			const FString Json = TEXT("{\"integer\":9007199254740993,\"fraction\":1.234567890123456789}");
			const FModelContextProtocolToolResult Result = Transform(Json, Schema, TEXT("T"), UE::ModelContextProtocol::EProtocolVersion::Version2026_07_28);
			const TSharedPtr<FJsonValue> Integer = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/integer"));
			const TSharedPtr<FJsonValue> Fraction = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/fraction"));
			if (TestTrue(TEXT("structured integer exists"), Integer.IsValid()))
			{
				TestEqual(TEXT("integer remains a JSON number"), Integer->Type, EJson::Number);
				TestEqual(TEXT("integer precision is preserved"), Integer->AsString(), TEXT("9007199254740993"));
			}
			if (TestTrue(TEXT("structured fraction exists"), Fraction.IsValid()))
			{
				TestEqual(TEXT("fraction remains a JSON number"), Fraction->Type, EJson::Number);
				TestEqual(TEXT("fraction precision is preserved"), Fraction->AsString(), TEXT("1.234567890123456789"));
			}
		});
	});


	for (const bool bWrapped : {false, true})
	{
		for (const FString SchemaKind : {TEXT("deep"), TEXT("cyclic"), TEXT("null field"), TEXT("null element"), TEXT("shared subtree")})
		{
			It(FString::Printf(TEXT("bounds %s schema copies for %s discovery"), *SchemaKind, bWrapped ? TEXT("wrapped") : TEXT("direct")), [this, bWrapped, SchemaKind]()
			{
				using namespace UE::ModelContextProtocol;
				UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
				if (!TestNotNull(TEXT("toolset registry exists"), Registry)) { return; }
				UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
				const bool bPreviousToolSearch = Settings->bEnableToolSearch;
				Settings->bEnableToolSearch = bWrapped;
				TGuardValue<int32> PageSize(PaginationPageSize, 0);
				OnToolSearchEnabledChanged().Broadcast();
				ON_SCOPE_EXIT { Settings->bEnableToolSearch = bPreviousToolSearch; OnToolSearchEnabledChanged().Broadcast(); };
				const TSharedRef<FOutputContractTestToolset> Toolset = MakeShared<FOutputContractTestToolset>();
				Toolset->OutputSchema = MakeShared<FJsonObject>();
				Toolset->OutputSchema->SetStringField(TEXT("type"), TEXT("object"));
				if (SchemaKind == TEXT("cyclic"))
				{
					Toolset->OutputSchema->SetObjectField(TEXT("items"), Toolset->OutputSchema);
				}
				else if (SchemaKind == TEXT("shared subtree"))
				{
					TSharedPtr<FJsonObject> Node = Toolset->OutputSchema;
					for (int32 Depth = 0; Depth < 20; ++Depth)
					{
						const TSharedRef<FJsonObject> Child = MakeShared<FJsonObject>();
						const TSharedRef<FJsonValueObject> Value = MakeShared<FJsonValueObject>(Child);
						Node->SetArrayField(TEXT("items"), {Value, Value});
						Node = Child;
					}
				}
				else if (SchemaKind == TEXT("null field"))
				{
					Toolset->OutputSchema->SetField(TEXT("items"), nullptr);
				}
				else if (SchemaKind == TEXT("null element"))
				{
					Toolset->OutputSchema->SetArrayField(TEXT("items"), {TSharedPtr<FJsonValue>()});
				}
				else
				{
					TSharedPtr<FJsonObject> Node = Toolset->OutputSchema;
					for (int32 Depth = 0; Depth < 70; ++Depth)
					{
						const TSharedRef<FJsonObject> Child = MakeShared<FJsonObject>();
						Child->SetStringField(TEXT("type"), TEXT("object"));
						Node->SetObjectField(TEXT("items"), Child);
						Node = Child;
					}
				}
				ON_SCOPE_EXIT { Toolset->OutputSchema->RemoveField(TEXT("items")); };
				if (!TestTrue(TEXT("the unsafe-schema toolset registers without a recursive copy"), Registry->RegisterToolset(Toolset))) { return; }
				ON_SCOPE_EXIT { Registry->UnregisterToolset(Toolset); };
				FModelContextProtocolServer Server;
				const FString SessionId = TEXT("schema-copy-session");
				FServerAccessor::AddInitializedSession(Server, SessionId);
				if (bWrapped)
				{
					const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
					Arguments->SetArrayField(TEXT("toolset_names"), { MakeShared<FJsonValueString>(Toolset->GetToolsetName()) });
					Arguments->SetBoolField(TEXT("include_schemas"), true);
					const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
					Parameters->SetStringField(TEXT("name"), TEXT("describe_toolsets"));
					Parameters->SetObjectField(TEXT("arguments"), Arguments);
					AddExpectedError(TEXT("omitting the output schema"), EAutomationExpectedErrorFlags::Contains, 1);
					const TSharedPtr<FJsonObject> Result = SendRequest(Server, SessionId, TEXT("tools/call"), Parameters);
					if (!TestTrue(TEXT("wrapped discovery returns a result"), Result.IsValid())) { return; }
					bool bIsError = false;
					Result->TryGetBoolField(TEXT("isError"), bIsError);
					TestFalse(TEXT("wrapped discovery preserves the usable toolset"), bIsError);
					const TArray<TSharedPtr<FJsonObject>> TextBlocks = ContentBlocksOfType(Result, TEXT("text"));
					if (!TestEqual(TEXT("wrapped discovery returns schema text"), TextBlocks.Num(), 1)) { return; }
					TSharedPtr<FJsonObject> DescribedSchema;
					if (!TestTrue(TEXT("wrapped discovery schema parses"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TextBlocks[0]->GetStringField(TEXT("text"))), DescribedSchema))) { return; }
					DescribedSchema = DescribedToolsetOf(DescribedSchema, Toolset->GetToolsetName());
					if (!TestTrue(TEXT("wrapped discovery describes the toolset"), DescribedSchema.IsValid())) { return; }
					const TArray<TSharedPtr<FJsonValue>>* DescribedTools = nullptr;
					if (!TestTrue(TEXT("wrapped discovery contains tools"), DescribedSchema->TryGetArrayField(TEXT("tools"), DescribedTools)) || !TestEqual(TEXT("wrapped discovery contains one tool"), DescribedTools->Num(), 1)) { return; }
					TestFalse(TEXT("wrapped discovery omits only the unsafe output schema"), (*DescribedTools)[0]->AsObject()->HasField(TEXT("outputSchema")));
				}
				else
				{
					const TSharedPtr<FJsonObject> Result = SendRequest(Server, SessionId, TEXT("tools/list"), MakeShared<FJsonObject>());
					if (!TestTrue(TEXT("direct discovery returns a result"), Result.IsValid())) { return; }
					const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
					if (!TestTrue(TEXT("direct discovery contains tools"), Result->TryGetArrayField(TEXT("tools"), Tools))) { return; }
					const FString Name = Toolset->GetToolsetName() + TEXT(".Result");
					const TSharedPtr<FJsonValue>* Tool = Tools->FindByPredicate([&Name](const TSharedPtr<FJsonValue>& Value) { return Value.IsValid() && Value->Type == EJson::Object && Value->AsObject()->GetStringField(TEXT("name")) == Name; });
					if (!TestNotNull(TEXT("direct discovery contains the tool"), Tool)) { return; }
					TestFalse(TEXT("direct discovery omits the unsafe output schema"), (*Tool)->AsObject()->HasField(TEXT("outputSchema")));
				}
				TestTrue(TEXT("schema checking preserves the producer graph"), Toolset->OutputSchema->Values.Contains(TEXT("items")));
			});
		}
	}

	for (const FString Shape : {TEXT("deep"), TEXT("wide"), TEXT("cyclic"), TEXT("null value"), TEXT("shared expansion"), TEXT("depth 127"), TEXT("depth 128"), TEXT("depth 129")})
	{
		It(FString::Printf(TEXT("wrapped discovery preserves a %s input schema without copying it"), *Shape), [this, Shape]()
		{
			using namespace UE::ModelContextProtocol;
			UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			if (!TestNotNull(TEXT("toolset registry exists"), Registry)) { return; }
			UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
			const bool bPreviousToolSearch = Settings->bEnableToolSearch;
			Settings->bEnableToolSearch = true;
			OnToolSearchEnabledChanged().Broadcast();
			ON_SCOPE_EXIT { Settings->bEnableToolSearch = bPreviousToolSearch; OnToolSearchEnabledChanged().Broadcast(); };
			const TSharedRef<FOutputContractTestToolset> Toolset = MakeShared<FOutputContractTestToolset>();
			Toolset->InputSchema = MakeShared<FJsonObject>();
			Toolset->InputSchema->SetStringField(TEXT("type"), TEXT("object"));
			TSharedPtr<FJsonObject> Node = Toolset->InputSchema;
			TArray<TSharedPtr<FJsonObject>> DepthParents;
			if (Shape == TEXT("deep") || Shape.StartsWith(TEXT("depth ")))
			{
				const int32 ContainerDepth = Shape == TEXT("deep") ? 74 : FCString::Atoi(*Shape.Right(3));
				for (int32 Depth = 0; Depth < ContainerDepth - 4; ++Depth)
				{
					const TSharedRef<FJsonObject> Child = MakeShared<FJsonObject>();
					Child->SetStringField(TEXT("type"), TEXT("object"));
					DepthParents.Add(Node);
					Node->SetObjectField(TEXT("items"), Child);
					Node = Child;
				}
			}
			else if (Shape == TEXT("wide"))
			{
				TArray<TSharedPtr<FJsonValue>> Values;
				for (int32 Index = 0; Index < 65536; ++Index) { Values.Add(MakeShared<FJsonValueNumber>(Index)); }
				Node->SetArrayField(TEXT("enum"), MoveTemp(Values));
			}
			else if (Shape == TEXT("cyclic")) { Node->SetObjectField(TEXT("items"), Node); }
			else if (Shape == TEXT("shared expansion"))
			{
				for (int32 Depth = 0; Depth < 20; ++Depth)
				{
					const TSharedRef<FJsonObject> Child = MakeShared<FJsonObject>();
					Node->SetObjectField(TEXT("left"), Child);
					Node->SetObjectField(TEXT("right"), Child);
					Node = Child;
				}
			}
			else { Node->SetField(TEXT("items"), nullptr); }
			ON_SCOPE_EXIT { for (const TSharedPtr<FJsonObject>& Parent : DepthParents) { Parent->RemoveField(TEXT("items")); } if (Shape == TEXT("cyclic") || Shape == TEXT("null value")) { Node->RemoveField(TEXT("items")); } };
			Toolset->OutputSchema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FToolsetImage::StaticStruct());
			if (!TestTrue(TEXT("the input-schema toolset registers"), Registry->RegisterToolset(Toolset))) { return; }
			ON_SCOPE_EXIT { Registry->UnregisterToolset(Toolset); };
			FModelContextProtocolServer Server;
			const FString SessionId = TEXT("input-copy-session");
			FServerAccessor::AddInitializedSession(Server, SessionId);
			const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
			Arguments->SetArrayField(TEXT("toolset_names"), { MakeShared<FJsonValueString>(Toolset->GetToolsetName()) });
			Arguments->SetBoolField(TEXT("include_schemas"), true);
			const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
			Parameters->SetStringField(TEXT("name"), TEXT("describe_toolsets"));
			Parameters->SetObjectField(TEXT("arguments"), Arguments);
			const TSharedPtr<FJsonObject> Result = SendRequest(Server, SessionId, TEXT("tools/call"), Parameters);
			if (!TestTrue(TEXT("the toolset description exists"), Result.IsValid())) { return; }
			bool bIsError = false;
			Result->TryGetBoolField(TEXT("isError"), bIsError);
			if (Shape == TEXT("cyclic") || Shape == TEXT("null value") || Shape == TEXT("shared expansion") || Shape == TEXT("depth 129"))
			{
				const TArray<TSharedPtr<FJsonObject>> AnswerBlocks = ContentBlocksOfType(Result, TEXT("text"));
				const TSharedPtr<FJsonObject> Answer = AnswerBlocks.Num() == 1 ? ParseObject(AnswerBlocks[0]->GetStringField(TEXT("text"))) : TSharedPtr<FJsonObject>();
				const TSharedPtr<FJsonObject>* Errors = nullptr;
				TestTrue(TEXT("unserializable input schema rejects discovery"), !bIsError && Answer.IsValid() && Answer->TryGetObjectField(TEXT("errors"), Errors) && (*Errors)->HasField(Toolset->GetToolsetName()));
				TestTrue(TEXT("serialization checking preserves the producer graph"), Shape == TEXT("shared expansion") ? Toolset->InputSchema->Values.Contains(TEXT("left")) : Shape == TEXT("depth 129") ? Toolset->InputSchema->Values.Contains(TEXT("items")) : Node->Values.Contains(TEXT("items")));
				return;
			}
			if (!TestFalse(TEXT("input schema size does not reject discovery"), bIsError)) { return; }
			const TArray<TSharedPtr<FJsonObject>> TextBlocks = ContentBlocksOfType(Result, TEXT("text"));
			if (!TestEqual(TEXT("discovery returns schema text"), TextBlocks.Num(), 1)) { return; }
			TSharedPtr<FJsonObject> Described;
			if (!TestTrue(TEXT("the toolset description parses"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TextBlocks[0]->GetStringField(TEXT("text"))), Described))) { return; }
			Described = DescribedToolsetOf(Described, Toolset->GetToolsetName());
			if (!TestTrue(TEXT("the toolset is described"), Described.IsValid())) { return; }
			const TArray<TSharedPtr<FJsonValue>>* DescribedTools = nullptr;
			if (!TestTrue(TEXT("discovery contains a tool array"), Described->TryGetArrayField(TEXT("tools"), DescribedTools)) || !TestEqual(TEXT("discovery contains one tool"), DescribedTools->Num(), 1)) { return; }
			const TSharedPtr<FJsonObject> Tool = (*DescribedTools)[0]->AsObject();
			if (!TestTrue(TEXT("the described tool exists"), Tool.IsValid())) { return; }
			const TSharedPtr<FJsonObject>* InputSchema = nullptr;
			const TSharedPtr<FJsonObject>* OutputSchema = nullptr;
			if (!TestTrue(TEXT("the input schema exists"), Tool->TryGetObjectField(TEXT("inputSchema"), InputSchema))) { return; }
			if (!TestTrue(TEXT("the output schema exists"), Tool->TryGetObjectField(TEXT("outputSchema"), OutputSchema))) { return; }
			const TArray<TSharedPtr<FJsonValue>>* OutputTypes = nullptr;
			if (!TestTrue(TEXT("the output schema type array exists"), (*OutputSchema)->TryGetArrayField(TEXT("type"), OutputTypes))) { return; }
			TestTrue(TEXT("the input schema remains unchanged"), FJsonValue::CompareEqual(FJsonValueObject(Toolset->InputSchema), FJsonValueObject(*InputSchema)));
			TestEqual(TEXT("the output schema alone is projected"), OutputTypes->Num(), 2);
			TestEqual(TEXT("the producer output schema remains an image"), Toolset->OutputSchema->GetStringField(TEXT("type")), FString(TEXT("object")));
		});
	}

	Describe(TEXT("MediaBase64"), [this]
	{
		using namespace UE::ModelContextProtocol;
		struct FBase64Case
		{
			const TCHAR* Name;
			const TCHAR* Data;
			bool bValid;
		};
		const FBase64Case Cases[] = {
			{TEXT("two padding characters"), TEXT("AA=="), true},
			{TEXT("one padding character"), TEXT("AAA="), true},
			{TEXT("no padding characters"), TEXT("AAAA"), true},
			{TEXT("standard alphabet"), TEXT("+/8="), true},
			{TEXT("PNG fixture"), OutputContractImageData, true},
			{TEXT("missing padding"), TEXT("AA"), false},
			{TEXT("line break"), TEXT("AAAA\nAAAA"), false},
			{TEXT("URL alphabet"), TEXT("-w=="), false},
			{TEXT("excess padding"), TEXT("A==="), false},
			{TEXT("internal padding"), TEXT("AA=A"), false},
			{TEXT("two padding nonzero bits"), TEXT("AB=="), false},
			{TEXT("one padding nonzero bits"), TEXT("AAB="), false},
		};
		for (const FProtocolVersionInfo& VersionInfo : GetProtocolVersions())
		{
			const EProtocolVersion Version = VersionInfo.Version;
			for (const FBase64Case Case : Cases)
			{
				It(FString::Printf(TEXT("%s %s"), ToString(Version), Case.Name), [this, Version, Case]
				{
					const TSharedRef<FJsonObject> Schema = MakeReturnValueOutputSchema(MakeMediaStructSchema(TEXT("ToolsetImage")));
					if (!Case.bValid) { AddExpectedError(TEXT("media slot 'data' is not canonical Base64"), EAutomationExpectedErrorFlags::Contains, 1); }
					const FModelContextProtocolToolResult Result = Transform(SerializeReturnValueObject(MakeMediaJson(TEXT("image/png"), Case.Data)), Schema, TEXT("Base64Tool"), Version);
					if (!TestTrue(TEXT("adapter result exists"), Result.JsonObject.IsValid())) { return; }
					bool bIsError = false;
					Result.JsonObject->TryGetBoolField(TEXT("isError"), bIsError);
					TestEqual(TEXT("error state matches Base64 validity"), bIsError, !Case.bValid);
					const TArray<TSharedPtr<FJsonObject>> Images = ContentBlocksOfType(Result.JsonObject, TEXT("image"));
					TestEqual(TEXT("only valid media produces an image"), Images.Num(), Case.bValid ? 1 : 0);
					if (Case.bValid && Images.Num() == 1) { TestEqual(TEXT("canonical data stays unchanged"), Images[0]->GetStringField(TEXT("data")), FString(Case.Data)); }
					if (!Case.bValid)
					{
						TestFalse(TEXT("invalid media has no structured output"), Result.JsonObject->HasField(TEXT("structuredContent")));
						const TArray<TSharedPtr<FJsonObject>> Blocks = ContentBlocksOfType(Result.JsonObject, TEXT("text"));
						if (TestEqual(TEXT("one diagnostic replaces producer output"), Blocks.Num(), 1))
						{
							FString Diagnostic;
							TestTrue(TEXT("diagnostic text exists"), Blocks[0]->TryGetStringField(TEXT("text"), Diagnostic));
							TestTrue(TEXT("diagnostic identifies tool and slot"), Diagnostic.Contains(TEXT("tool 'Base64Tool' result at pointer '/returnValue'")));
						}
					}
					const TUniquePtr<FHttpServerResponse> Response = FServerAccessor::CreateResultResponse(MakeShared<FJsonValueString>(TEXT("base64")), MakeShared<FJsonValueObject>(Result.JsonObject), Version, TEXT("tools/call"));
					if (!TestTrue(TEXT("production response exists"), Response.IsValid())) { return; }
					TestEqual(TEXT("media validation remains a tool response"), Response->Code, EHttpServerResponseCodes::Ok);
					const FString Body(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response->Body.GetData()), Response->Body.Num()));
					const TSharedPtr<FJsonObject> Envelope = ParseObject(Body);
					if (!TestTrue(TEXT("production response is JSON"), Envelope.IsValid())) { return; }
					TestFalse(TEXT("media validation is not a protocol error"), Envelope->HasField(TEXT("error")));
					const TSharedPtr<FJsonObject>* PublishedResult = nullptr;
					if (!TestTrue(TEXT("production response contains a result"), Envelope->TryGetObjectField(TEXT("result"), PublishedResult) && PublishedResult && PublishedResult->IsValid())) { return; }
					if (!PublishedResult) { return; }
					bool bPublishedError = false;
					(*PublishedResult)->TryGetBoolField(TEXT("isError"), bPublishedError);
					TestEqual(TEXT("production preserves tool error state"), bPublishedError, !Case.bValid);
				});
			}
			It(FString::Printf(TEXT("%s discards partial extraction"), ToString(Version)), [this, Version]
			{
				const TSharedRef<FJsonObject> ArraySchema = MakeShared<FJsonObject>();
				ArraySchema->SetStringField(TEXT("type"), TEXT("array"));
				ArraySchema->SetObjectField(TEXT("items"), MakeMediaStructSchema(TEXT("ToolsetImage")));
				const TArray<TSharedPtr<FJsonValue>> Images = {MakeShared<FJsonValueObject>(MakeMediaJson(TEXT("image/png"), TEXT("AA=="))), MakeShared<FJsonValueObject>(MakeMediaJson(TEXT("image/png"), TEXT("AB==")))};
				AddExpectedError(TEXT("media slot 'data' is not canonical Base64"), EAutomationExpectedErrorFlags::Contains, 1);
				const FModelContextProtocolToolResult Result = Transform(SerializeReturnValue(MakeShared<FJsonValueArray>(Images)), MakeReturnValueOutputSchema(ArraySchema), TEXT("Base64Tool"), Version);
				if (!TestTrue(TEXT("adapter result exists"), Result.JsonObject.IsValid())) { return; }
				bool bIsError = false;
				TestTrue(TEXT("error field exists"), Result.JsonObject->TryGetBoolField(TEXT("isError"), bIsError));
				TestTrue(TEXT("second invalid slot rejects the result"), bIsError);
				TestEqual(TEXT("first valid image is not published"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 0);
				TestFalse(TEXT("partial structured output is not published"), Result.JsonObject->HasField(TEXT("structuredContent")));
				const TArray<TSharedPtr<FJsonObject>> Blocks = ContentBlocksOfType(Result.JsonObject, TEXT("text"));
				if (TestEqual(TEXT("one diagnostic replaces the array"), Blocks.Num(), 1))
				{
					FString Diagnostic;
					TestTrue(TEXT("diagnostic text exists"), Blocks[0]->TryGetStringField(TEXT("text"), Diagnostic));
					TestTrue(TEXT("diagnostic identifies second slot"), Diagnostic.Contains(TEXT("'/returnValue/1'")));
				}
			});
			for (const bool bWrapped : {false, true})
			{
				It(FString::Printf(TEXT("%s %s POST rejects malformed media"), ToString(Version), bWrapped ? TEXT("wrapped") : TEXT("direct")), [this, Version, bWrapped]
				{
					UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
					if (!TestNotNull(TEXT("toolset registry exists"), Registry)) { return; }
					UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
					const bool bPreviousToolSearch = Settings->bEnableToolSearch;
					const EProtocolVersion PreviousMaximumProtocolVersion = Settings->MaximumProtocolVersion;
					Settings->MaximumProtocolVersion = Version;
					Settings->bEnableToolSearch = bWrapped;
					OnToolSearchEnabledChanged().Broadcast();
					ON_SCOPE_EXIT { Settings->MaximumProtocolVersion = PreviousMaximumProtocolVersion; Settings->bEnableToolSearch = bPreviousToolSearch; OnToolSearchEnabledChanged().Broadcast(); };
					const TSharedRef<FOutputContractTestToolset> Toolset = MakeShared<FOutputContractTestToolset>();
					Toolset->OutputSchema = MakeReturnValueOutputSchema(MakeMediaStructSchema(TEXT("ToolsetImage")));
					Toolset->JsonResult = SerializeReturnValueObject(MakeMediaJson(TEXT("image/png"), TEXT("AB==")));
					if (!TestTrue(TEXT("test toolset registers"), Registry->RegisterToolset(Toolset))) { return; }
					ON_SCOPE_EXIT { Registry->UnregisterToolset(Toolset); };
					FModelContextProtocolServer Server;
					const FString SessionId = TEXT("base64-session");
					if (Version != EProtocolVersion::Version2026_07_28) { FServerAccessor::AddInitializedSession(Server, SessionId, Version); }
					const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
					Parameters->SetStringField(TEXT("name"), bWrapped ? TEXT("call_tool") : TEXT("McpOutputContractTest.Result"));
					const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
					if (bWrapped)
					{
						Arguments->SetStringField(TEXT("toolset_name"), Toolset->GetToolsetName());
						Arguments->SetStringField(TEXT("tool_name"), TEXT("Result"));
						Arguments->SetObjectField(TEXT("arguments"), MakeShared<FJsonObject>());
					}
					Parameters->SetObjectField(TEXT("arguments"), Arguments);
					AddExpectedError(TEXT("media slot 'data' is not canonical Base64"), EAutomationExpectedErrorFlags::Contains, 1);
					const TSharedPtr<FJsonObject> Result = SendRequest(Server, SessionId, TEXT("tools/call"), Parameters, Version);
					TestEqual(TEXT("registered producer executes once"), Toolset->InvocationCount, 1);
					if (!TestTrue(TEXT("POST tool result exists"), Result.IsValid())) { return; }
					bool bIsError = false;
					TestTrue(TEXT("POST tool error field exists"), Result->TryGetBoolField(TEXT("isError"), bIsError));
					TestTrue(TEXT("POST reports a tool error"), bIsError);
					TestEqual(TEXT("POST does not publish malformed media"), ContentBlocksOfType(Result, TEXT("image")).Num(), 0);
					TestFalse(TEXT("POST does not publish producer output"), Result->HasField(TEXT("structuredContent")));
				});
			}
		}
	});

	Describe(TEXT("RegisteredOutputContract"), [this]
	{
		for (const bool bWrapped : {false, true})
		{
			for (const FString ResultKind : {TEXT("non-media"), TEXT("image"), TEXT("no-schema")})
			{
				It(FString::Printf(TEXT("%s %s result matches discovery"), bWrapped ? TEXT("wrapped") : TEXT("direct"), *ResultKind), [this, bWrapped, ResultKind]
				{
					using namespace UE::ModelContextProtocol;
					UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
					if (!TestNotNull(TEXT("toolset registry exists"), Registry))
					{
						return;
					}
					UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
					const bool bPreviousToolSearch = Settings->bEnableToolSearch;
					const int32 PreviousPageSize = PaginationPageSize;
					Settings->bEnableToolSearch = bWrapped;
					PaginationPageSize = 0;
					OnToolSearchEnabledChanged().Broadcast();
					ON_SCOPE_EXIT
					{
						Settings->bEnableToolSearch = bPreviousToolSearch;
						PaginationPageSize = PreviousPageSize;
						OnToolSearchEnabledChanged().Broadcast();
					};
					const TSharedRef<FOutputContractTestToolset> Toolset = MakeShared<FOutputContractTestToolset>();
					const bool bImage = ResultKind == TEXT("image");
					const bool bWithSchema = ResultKind != TEXT("no-schema");
					FString ImageData;
					if (bImage)
					{
						const TSharedPtr<FJsonObject> ImageSchema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FToolsetImage::StaticStruct());
						if (!TestTrue(TEXT("image schema generated"), ImageSchema.IsValid()))
						{
							return;
						}
						// Nested image schemas, such as SceneCaptureResult.image, include an empty image as their default.
						ImageSchema->SetObjectField(TEXT("default"), MakeMediaJson(FString(), FString()));
						Toolset->OutputSchema = MakeReturnValueOutputSchema(ImageSchema.ToSharedRef());
						if (bWrapped)
						{
							Toolset->OutputSchema->SetArrayField(TEXT("type"), {MakeShared<FJsonValueString>(TEXT("object")), MakeShared<FJsonValueString>(TEXT("null"))});
						}
						FToolsetImage Image;
						Image.MimeType = TEXT("image/png");
						ImageData = OutputContractImageData;
						Image.Data = ImageData;
						Image.Label = TEXT("primary");
						const TSharedPtr<FJsonObject> ImageJson = FJsonObjectConverter::UStructToJsonObject(Image);
						if (!TestTrue(TEXT("image payload generated"), ImageJson.IsValid()))
						{
							return;
						}
						Toolset->JsonResult = SerializeReturnValueObject(ImageJson.ToSharedRef());
					}
					else
					{
						Toolset->OutputSchema = bWithSchema ? MakeReturnValueOutputSchema(MakeStringSchema()).ToSharedPtr() : nullptr;
						Toolset->JsonResult = bWithSchema ? TEXT("{\"returnValue\":\"ok\"}") : TEXT("plain output");
					}
					const FString ProducerSchemaBefore = bWithSchema ? SerializeValue(MakeShared<FJsonValueObject>(Toolset->OutputSchema)) : FString();
					if (!TestTrue(TEXT("test toolset registers"), Registry->RegisterToolset(Toolset)))
					{
						return;
					}
					ON_SCOPE_EXIT { Registry->UnregisterToolset(Toolset); };
					FModelContextProtocolServer Server;
					const FString SessionId = TEXT("output-contract-session");
					FServerAccessor::AddInitializedSession(Server, SessionId);
					TSharedPtr<FJsonObject> Catalogue;
					if (bWrapped)
					{
						const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
						Arguments->SetArrayField(TEXT("toolset_names"), { MakeShared<FJsonValueString>(Toolset->GetToolsetName()) });
						Arguments->SetBoolField(TEXT("include_schemas"), true);
						const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
						Parameters->SetStringField(TEXT("name"), TEXT("describe_toolsets"));
						Parameters->SetObjectField(TEXT("arguments"), Arguments);
						const TSharedPtr<FJsonObject> DescriptionResult = SendRequest(Server, SessionId, TEXT("tools/call"), Parameters);
						const TArray<TSharedPtr<FJsonObject>> TextBlocks = ContentBlocksOfType(DescriptionResult, TEXT("text"));
						if (!TestEqual(TEXT("toolset description contains one text block"), TextBlocks.Num(), 1))
						{
							return;
						}
						Catalogue = DescribedToolsetOf(ParseObject(TextBlocks[0]->GetStringField(TEXT("text"))), Toolset->GetToolsetName());
					}
					else
					{
						Catalogue = SendRequest(Server, SessionId, TEXT("tools/list"), MakeShared<FJsonObject>());
					}
					if (!TestTrue(TEXT("discovery result is an object"), Catalogue.IsValid()))
					{
						return;
					}
					const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
					if (!TestTrue(TEXT("discovery result contains tools"), Catalogue->TryGetArrayField(TEXT("tools"), Tools)))
					{
						return;
					}
					const FString QualifiedName = Toolset->GetToolsetName() + TEXT(".Result");
					TSharedPtr<FJsonObject> ToolDefinition;
					for (const TSharedPtr<FJsonValue>& Value : *Tools)
					{
						const TSharedPtr<FJsonObject>* Tool = nullptr;
						if (Value.IsValid() && Value->TryGetObject(Tool) && (*Tool)->GetStringField(TEXT("name")) == QualifiedName)
						{
							ToolDefinition = *Tool;
							break;
						}
					}
					if (!TestTrue(TEXT("discovery contains the registered tool"), ToolDefinition.IsValid()))
					{
						return;
					}
					TestEqual(TEXT("output schema presence matches the declaration"), ToolDefinition->HasField(TEXT("outputSchema")), bWithSchema);
					const TSharedRef<FJsonObject> InnerArguments = MakeShared<FJsonObject>();
					InnerArguments->SetStringField(TEXT("marker"), TEXT("preserved"));
					const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
					Parameters->SetStringField(TEXT("name"), bWrapped ? TEXT("call_tool") : QualifiedName);
					if (bWrapped)
					{
						const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
						Arguments->SetStringField(TEXT("toolset_name"), Toolset->GetToolsetName());
						Arguments->SetStringField(TEXT("tool_name"), TEXT("Result"));
						Arguments->SetObjectField(TEXT("arguments"), InnerArguments);
						Parameters->SetObjectField(TEXT("arguments"), Arguments);
					}
					else
					{
						Parameters->SetObjectField(TEXT("arguments"), InnerArguments);
					}
					const TSharedPtr<FJsonObject> Result = SendRequest(Server, SessionId, TEXT("tools/call"), Parameters);
					TestEqual(TEXT("the registry executes the tool once"), Toolset->InvocationCount, 1);
					TestEqual(TEXT("the registry receives the tool name"), Toolset->ReceivedToolName, TEXT("Result"));
					const TSharedPtr<FJsonObject> ReceivedArguments = ParseObject(Toolset->ReceivedArguments);
					if (TestTrue(TEXT("the registry receives object arguments"), ReceivedArguments.IsValid()))
					{
						TestEqual(TEXT("the registry receives the supplied arguments"), ReceivedArguments->GetStringField(TEXT("marker")), TEXT("preserved"));
					}
					if (!Result.IsValid())
					{
						return;
					}
					bool bIsError = false;
					Result->TryGetBoolField(TEXT("isError"), bIsError);
					TestFalse(TEXT("valid producer output succeeds"), bIsError);
					if (bWithSchema)
					{
						const FString ProducerSchemaAfter = SerializeValue(MakeShared<FJsonValueObject>(Toolset->OutputSchema));
						TestEqual(TEXT("discovery and dispatch preserve the shared producer schema"), ProducerSchemaAfter, ProducerSchemaBefore);
						const TSharedPtr<FJsonValue> DeclaredType = ResolvePointer(ToolDefinition, TEXT("/outputSchema/properties/returnValue/type"));
						const TSharedPtr<FJsonValue> ReturnValue = ResolvePointer(Result, TEXT("/structuredContent/returnValue"));
						if (TestTrue(TEXT("discovery declares the result type"), DeclaredType.IsValid()) && TestTrue(TEXT("the result contains structured output"), ReturnValue.IsValid()))
						{
							const FString ActualType = ReturnValue->Type == EJson::Object ? TEXT("object") : ReturnValue->Type == EJson::String ? TEXT("string") : TEXT("other");
							if (bImage)
							{
								TestEqual(TEXT("media output publishes a nullable type"), DeclaredType->Type, EJson::Array);
								if (DeclaredType->Type == EJson::Array)
								{
									const TArray<TSharedPtr<FJsonValue>>& Types = DeclaredType->AsArray();
									TestTrue(TEXT("media output permits objects"), Types.ContainsByPredicate([](const TSharedPtr<FJsonValue>& Value) { return Value.IsValid() && Value->Type == EJson::String && Value->AsString() == TEXT("object"); }));
									TestTrue(TEXT("media output permits null"), Types.ContainsByPredicate([](const TSharedPtr<FJsonValue>& Value) { return Value.IsValid() && Value->Type == EJson::String && Value->AsString() == TEXT("null"); }));
								}
								TestTrue(TEXT("media output declares uri"), ResolvePointer(ToolDefinition, TEXT("/outputSchema/properties/returnValue/properties/uri")).IsValid());
								TestFalse(TEXT("media output does not declare data"), ResolvePointer(ToolDefinition, TEXT("/outputSchema/properties/returnValue/properties/data")).IsValid());
								for (const TCHAR* Field : {TEXT("mimeType"), TEXT("label"), TEXT("cameraPosition"), TEXT("cameraRotation"), TEXT("fOVDegrees")})
								{
									TestTrue(FString::Printf(TEXT("media output declares %s"), Field), ResolvePointer(ToolDefinition, FString::Printf(TEXT("/outputSchema/properties/returnValue/properties/%s"), Field)).IsValid());
								}
								TestFalse(TEXT("media output omits the image default"), ResolvePointer(ToolDefinition, TEXT("/outputSchema/properties/returnValue/default")).IsValid());
								const TSharedPtr<FJsonValue> Required = ResolvePointer(ToolDefinition, TEXT("/outputSchema/properties/returnValue/required"));
								TestTrue(TEXT("media output requires only uri"), Required.IsValid() && Required->Type == EJson::Array && Required->AsArray().Num() == 1 && Required->AsArray()[0]->AsString() == TEXT("uri"));
								TestTrue(TEXT("media output contains a URI"), GetImageSlotUri(ReturnValue).StartsWith(TEXT("urn:toolresult:")));
							}
							else
							{
								TestEqual(TEXT("structured output matches the published type"), ActualType, DeclaredType->AsString());
							}
						}
					}
					else
					{
						const TArray<TSharedPtr<FJsonObject>> TextBlocks = ContentBlocksOfType(Result, TEXT("text"));
						if (TestEqual(TEXT("undeclared output remains text"), TextBlocks.Num(), 1))
						{
							TestEqual(TEXT("undeclared output text is preserved"), TextBlocks[0]->GetStringField(TEXT("text")), Toolset->JsonResult);
						}
					}
					const TArray<TSharedPtr<FJsonObject>> ImageBlocks = ContentBlocksOfType(Result, TEXT("image"));
					TestEqual(TEXT("image content follows the producer output"), ImageBlocks.Num(), bImage ? 1 : 0);
					if (bImage && ImageBlocks.Num() == 1)
					{
						TestEqual(TEXT("image bytes are preserved"), ImageBlocks[0]->GetStringField(TEXT("data")), ImageData);
					}
				});
			}
		}
	});

	Describe(TEXT("OutputContract"), [this]
	{
		It(TEXT("decodes the shared PNG fixture"), [this]
		{
			TArray<uint8> Compressed;
			if (!TestTrue(TEXT("the image fixture is Base64"), FBase64::Decode(OutputContractImageData, Compressed))) { return; }
			IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
			const TSharedPtr<IImageWrapper> Image = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
			if (!TestTrue(TEXT("the PNG decoder exists"), Image.IsValid())) { return; }
			if (!TestTrue(TEXT("the fixture has a PNG header"), Image->SetCompressed(Compressed.GetData(), Compressed.Num()))) { return; }
			TestEqual(TEXT("the fixture is one pixel wide"), Image->GetWidth(), int64(1));
			TestEqual(TEXT("the fixture is one pixel high"), Image->GetHeight(), int64(1));
			TArray64<uint8> Pixels;
			if (!TestTrue(TEXT("the PNG fixture decodes"), Image->GetRaw(Pixels))) { return; }
			TestTrue(TEXT("the decoder returns pixel data"), !Pixels.IsEmpty());
		});

		It(TEXT("returns structured content for an advertised non-media schema"), [this]
		{
			const TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(MakeStringSchema());
			const FString JsonString = TEXT("{\"returnValue\":\"ok\"}");
			const FModelContextProtocolToolResult Result = Transform(JsonString, OutputSchema);
			const TSharedPtr<FJsonValue> ReturnValue = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue"));
			if (TestTrue(TEXT("advertised output has structuredContent"), ReturnValue.IsValid()))
			{
				TestEqual(TEXT("returnValue matches the advertised string type"), ReturnValue->Type, EJson::String);
				TestEqual(TEXT("returnValue is preserved"), ReturnValue->AsString(), TEXT("ok"));
			}
			const TArray<TSharedPtr<FJsonObject>> TextBlocks = ContentBlocksOfType(Result.JsonObject, TEXT("text"));
			if (TestEqual(TEXT("one compatibility text block"), TextBlocks.Num(), 1))
			{
				TestEqual(TEXT("compatibility text preserves the result"), TextBlocks[0]->GetStringField(TEXT("text")), JsonString);
			}
		});

		It(TEXT("keeps an image slot's metadata beside its URI"), [this]
		{
			const TSharedPtr<FJsonObject> ImageSchema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FToolsetImage::StaticStruct());
			if (!TestTrue(TEXT("image schema generated"), ImageSchema.IsValid()))
			{
				return;
			}
			const TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(ImageSchema.ToSharedRef());
			FToolsetImage Image;
			Image.MimeType = TEXT("image/png");
			Image.Data = OutputContractImageData;
			Image.Label = TEXT("primary");
			Image.CameraPosition = FVector(1.0, 2.0, 3.0);
			Image.FOVDegrees = 90.0f;
			const TSharedPtr<FJsonObject> ImageJson = FJsonObjectConverter::UStructToJsonObject(Image);
			if (!TestTrue(TEXT("image payload generated"), ImageJson.IsValid()))
			{
				return;
			}
			const FModelContextProtocolToolResult Result = Transform(SerializeReturnValueObject(ImageJson.ToSharedRef()), OutputSchema);
			TestEqual(TEXT("one image content block"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 1);
			const TSharedPtr<FJsonValue> ReturnValue = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue"));
			if (TestTrue(TEXT("image slot exists"), ReturnValue.IsValid()))
			{
				TestTrue(TEXT("the image slot contains a generated URI"), GetImageSlotUri(ReturnValue).StartsWith(TEXT("urn:toolresult:")));
				const TSharedPtr<FJsonValue> MimeType = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/mimeType"));
				TestEqual(TEXT("the image slot keeps the MIME type"), MimeType.IsValid() ? MimeType->AsString() : FString(), FString(TEXT("image/png")));
				const TSharedPtr<FJsonValue> Label = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/label"));
				TestEqual(TEXT("the image slot keeps the label"), Label.IsValid() ? Label->AsString() : FString(), FString(TEXT("primary")));
				TestTrue(TEXT("the image slot keeps the camera position"), ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/cameraPosition")).IsValid());
				const TSharedPtr<FJsonValue> FieldOfView = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/fOVDegrees"));
				TestEqual(TEXT("the image slot keeps the field of view"), FieldOfView.IsValid() ? FieldOfView->AsNumber() : 0.0, 90.0);
			}
		});

		It(TEXT("gives a root image a URI"), [this]
		{
			const TSharedRef<FJsonObject> OutputSchema = MakeMediaStructSchema(TEXT("ToolsetImage"));
			FString JsonString;
			const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonString);
			FJsonSerializer::Serialize(MakeMediaJson(TEXT("image/png"), OutputContractImageData), Writer);
			const FModelContextProtocolToolResult Result = Transform(JsonString, OutputSchema, TEXT("RootImage"), UE::ModelContextProtocol::EProtocolVersion::Version2026_07_28);
			TestEqual(TEXT("one root image content block"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 1);
			const TSharedPtr<FJsonValue> RootValue = Result.JsonObject->TryGetField(TEXT("structuredContent"));
			if (TestTrue(TEXT("root image structured content exists"), RootValue.IsValid()))
			{
				TestTrue(TEXT("the root image contains a generated URI"), GetImageSlotUri(RootValue).StartsWith(TEXT("urn:toolresult:RootImage:")));
			}
		});

		It(TEXT("gives an image array item a URI"), [this]
		{
			const TSharedRef<FJsonObject> ArraySchema = MakeShared<FJsonObject>();
			ArraySchema->SetStringField(TEXT("type"), TEXT("array"));
			ArraySchema->SetObjectField(TEXT("items"), MakeMediaStructSchema(TEXT("ToolsetImage")));
			const TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(ArraySchema);
			const TArray<TSharedPtr<FJsonValue>> Images = {MakeShared<FJsonValueObject>(MakeMediaJson(TEXT("image/png"), OutputContractImageData))};
			const FModelContextProtocolToolResult Result = Transform(SerializeReturnValue(MakeShared<FJsonValueArray>(Images)), OutputSchema);
			TestEqual(TEXT("one image content block"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 1);
			const TSharedPtr<FJsonValue> Image = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/0"));
			if (TestTrue(TEXT("image array item exists"), Image.IsValid()))
			{
				TestTrue(TEXT("the image item contains a generated URI"), GetImageSlotUri(Image).StartsWith(TEXT("urn:toolresult:")));
			}
		});

		It(TEXT("pairs each image block with its slot through the block's _meta uri"), [this]
		{
			const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
			Properties->SetObjectField(TEXT("first"), MakeMediaStructSchema(TEXT("ToolsetImage")));
			Properties->SetObjectField(TEXT("second"), MakeMediaStructSchema(TEXT("ToolsetImage")));
			const TSharedRef<FJsonObject> PairSchema = MakeShared<FJsonObject>();
			PairSchema->SetStringField(TEXT("type"), TEXT("object"));
			PairSchema->SetObjectField(TEXT("properties"), Properties);
			const TSharedRef<FJsonObject> Pair = MakeShared<FJsonObject>();
			Pair->SetObjectField(TEXT("second"), MakeMediaJson(TEXT("image/png"), TEXT("AA==")));
			Pair->SetObjectField(TEXT("first"), MakeMediaJson(TEXT("image/png"), OutputContractImageData));
			const FModelContextProtocolToolResult Result = Transform(SerializeReturnValueObject(Pair), MakeReturnValueOutputSchema(PairSchema));
			const TArray<TSharedPtr<FJsonObject>> ImageBlocks = ContentBlocksOfType(Result.JsonObject, TEXT("image"));
			if (!TestEqual(TEXT("two image content blocks"), ImageBlocks.Num(), 2))
			{
				return;
			}
			for (const TPair<const TCHAR*, FString>& Slot : {TPair<const TCHAR*, FString>(TEXT("first"), OutputContractImageData), TPair<const TCHAR*, FString>(TEXT("second"), FString(TEXT("AA==")))})
			{
				const FString SlotUri = GetImageSlotUri(ResolvePointer(Result.JsonObject, FString::Printf(TEXT("/structuredContent/returnValue/%s"), Slot.Key)));
				const TSharedPtr<FJsonObject>* Block = ImageBlocks.FindByPredicate([&SlotUri](const TSharedPtr<FJsonObject>& Candidate)
				{
					const TSharedPtr<FJsonObject>* Metadata = nullptr;
					FString BlockUri;
					return Candidate->TryGetObjectField(TEXT("_meta"), Metadata) && (*Metadata)->TryGetStringField(TEXT("uri"), BlockUri) && BlockUri == SlotUri;
				});
				if (TestTrue(FString::Printf(TEXT("an image block carries the %s slot URI"), Slot.Key), !SlotUri.IsEmpty() && Block != nullptr) && Block != nullptr)
				{
					TestEqual(FString::Printf(TEXT("the %s slot's block holds its bytes"), Slot.Key), (*Block)->GetStringField(TEXT("data")), Slot.Value);
				}
			}
		});

		It(TEXT("returns structured content when an optional image is absent"), [this]
		{
			const TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(MakeMediaStructSchema(TEXT("ToolsetImage")));
			const FModelContextProtocolToolResult Result = Transform(TEXT("{}"), OutputSchema);
			const TSharedPtr<FJsonObject>* StructuredContent = nullptr;
			if (TestTrue(TEXT("valid empty object has structuredContent"), Result.JsonObject->TryGetObjectField(TEXT("structuredContent"), StructuredContent)))
			{
				TestEqual(TEXT("optional field stays absent"), (*StructuredContent)->Values.Num(), 0);
			}
			TestEqual(TEXT("no image content block"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 0);
		});

		It(TEXT("does not report malformed declared output as success"), [this]
		{
			const TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(MakeStringSchema());
			const FModelContextProtocolToolResult Result = Transform(TEXT("not JSON"), OutputSchema);
			bool bIsError = false;
			Result.JsonObject->TryGetBoolField(TEXT("isError"), bIsError);
			TestTrue(TEXT("invalid declared output produces a tool error"), bIsError);
		});

		It(TEXT("uses matching field names for generated image schemas and payloads"), [this]
		{
			const TSharedPtr<FJsonObject> ImageSchema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FToolsetImage::StaticStruct());
			FToolsetImage Image;
			Image.MimeType = TEXT("image/png");
			Image.Data = TEXT("AA==");
			Image.Label = TEXT("primary");
			const TSharedPtr<FJsonObject> ImageJson = FJsonObjectConverter::UStructToJsonObject(Image);
			if (!TestTrue(TEXT("image schema generated"), ImageSchema.IsValid()) || !TestTrue(TEXT("image payload generated"), ImageJson.IsValid()))
			{
				return;
			}
			const TSharedPtr<FJsonObject>* Properties = nullptr;
			if (TestTrue(TEXT("schema properties exist"), ImageSchema->TryGetObjectField(TEXT("properties"), Properties)))
			{
				for (const TCHAR* Field : {TEXT("mimeType"), TEXT("data"), TEXT("label")})
				{
					TestTrue(FString::Printf(TEXT("schema declares %s"), Field), (*Properties)->HasField(Field));
					TestTrue(FString::Printf(TEXT("payload contains %s"), Field), ImageJson->HasField(Field));
				}
			}
		});
	});

	It(TEXT("preserves embedded nulls in media property names"), [this]
	{
		const TCHAR Characters[] = {TEXT('a'), TCHAR(0), TEXT('b')};
		const FString Key = FString::ConstructFromPtrSize(Characters, UE_ARRAY_COUNT(Characters));
		const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(TEXT("type"), TEXT("object"));
		const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
		Properties->SetObjectField(Key, MakeMediaStructSchema(TEXT("ToolsetImage")));
		Schema->SetObjectField(TEXT("properties"), Properties);

		const FString Json = TEXT("{\"returnValue\":{\"a\":\"unchanged\",\"a\\u0000b\":{\"mimeType\":\"image/png\",\"data\":\"AA==\"}}}");
		const FModelContextProtocolToolResult Result = Transform(Json, MakeReturnValueOutputSchema(Schema));
		TestEqual(TEXT("the complete key selects the media slot"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 1);
		const TSharedPtr<FJsonValue> Sibling = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/a"));
		if (TestTrue(TEXT("the sibling remains present"), Sibling.IsValid()))
		{
			TestEqual(TEXT("the sibling remains unchanged"), Sibling->AsString(), TEXT("unchanged"));
		}
	});

	Describe(TEXT("with no media in the output schema"), [this]
	{
		It(TEXT("keeps TextContent byte-identical while adding structuredContent"), [this]
		{
			TSharedRef<FJsonObject> NonMediaSchema = MakeShared<FJsonObject>();
			NonMediaSchema->SetStringField(TEXT("type"), TEXT("object"));
			NonMediaSchema->SetStringField(TEXT("title"), TEXT("PlainResult"));
			TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
			Properties->SetObjectField(TEXT("Status"), MakeStringSchema());
			NonMediaSchema->SetObjectField(TEXT("properties"), Properties);
			TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(NonMediaSchema);

			TSharedRef<FJsonObject> PayloadInner = MakeShared<FJsonObject>();
			PayloadInner->SetStringField(TEXT("Status"), TEXT("ok"));
			const FString JsonString = SerializeReturnValueObject(PayloadInner);

			FModelContextProtocolToolResult Result = Transform(JsonString, OutputSchema);
			FModelContextProtocolToolResult Expected = UE::ModelContextProtocol::MakeTextResult(JsonString);

			if (!TestTrue(TEXT("the transformed result object exists"), Result.JsonObject.IsValid())) { return; }
			const TSharedPtr<FJsonValue> Content = Result.JsonObject->TryGetField(TEXT("content"));
			const TSharedPtr<FJsonValue> ExpectedContent = Expected.JsonObject->TryGetField(TEXT("content"));
			if (!TestTrue(TEXT("the transformed content exists"), Content.IsValid()) || !TestTrue(TEXT("the expected content exists"), ExpectedContent.IsValid())) { return; }
			TestEqual(TEXT("content is byte-identical"), SerializeValue(Content), SerializeValue(ExpectedContent));
			TestTrue(TEXT("declared output includes structured content"), Result.JsonObject->HasTypedField<EJson::Object>(TEXT("structuredContent")));
		});

		It(TEXT("returns MakeTextResult fallback when the OutputSchema is null"), [this]
		{
			const FString JsonString = TEXT("{\"returnValue\": {\"Status\": \"ok\"}}");
			FModelContextProtocolToolResult Result = Transform(JsonString, nullptr);
			TestTrue(TEXT("result valid"), Result.JsonObject.IsValid());
			TestEqual(TEXT("text-only content"), ContentBlocksOfType(Result.JsonObject, TEXT("text")).Num(), 1);
			TestEqual(TEXT("no extracted media"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 0);
		});
	});

	Describe(TEXT("with a top-level FToolsetImage return type"), [this]
	{
		It(TEXT("extracts the bytes into an ImageContent block and gives returnValue a URI"), [this]
		{
			TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(MakeMediaStructSchema(TEXT("ToolsetImage")));
			const FString JsonString = SerializeReturnValueObject(MakeMediaJson(TEXT("image/png"), TEXT("YWJjMTIz")));

			FModelContextProtocolToolResult Result = Transform(JsonString, OutputSchema, TEXT("CaptureViewport"));

			const TArray<TSharedPtr<FJsonObject>> ImageBlocks = ContentBlocksOfType(Result.JsonObject, TEXT("image"));
			TestEqual(TEXT("one ImageContent block"), ImageBlocks.Num(), 1);
			if (ImageBlocks.Num() == 1)
			{
				FString Mime, Data;
				ImageBlocks[0]->TryGetStringField(TEXT("mimeType"), Mime);
				ImageBlocks[0]->TryGetStringField(TEXT("data"), Data);
				TestEqual(TEXT("mimeType preserved"), Mime, TEXT("image/png"));
				TestEqual(TEXT("base64 data preserved"), Data, TEXT("YWJjMTIz"));
			}

			TSharedPtr<FJsonValue> ReturnValue = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue"));
			if (TestTrue(TEXT("returnValue present in structuredContent"), ReturnValue.IsValid()))
			{
				const FString Uri = GetImageSlotUri(ReturnValue);
				TestTrue(TEXT("URI starts with urn:toolresult:<Tool>"), Uri.StartsWith(TEXT("urn:toolresult:CaptureViewport:")));
				TestTrue(TEXT("URI ends with the JSON Pointer slot path"), Uri.EndsWith(TEXT(":/returnValue")));
			}
		});
	});

	Describe(TEXT("with FToolsetImage nested in a struct"), [this]
	{
		It(TEXT("extracts the nested slot, leaves sibling fields intact, and stamps the JSON Pointer in the URI"), [this]
		{
			TSharedRef<FJsonObject> InnerSchema = MakeShared<FJsonObject>();
			InnerSchema->SetStringField(TEXT("type"), TEXT("object"));
			InnerSchema->SetStringField(TEXT("title"), TEXT("CaptureResult"));
			TSharedRef<FJsonObject> InnerProps = MakeShared<FJsonObject>();
			InnerProps->SetObjectField(TEXT("Caption"), MakeStringSchema());
			InnerProps->SetObjectField(TEXT("Thumbnail"), MakeMediaStructSchema(TEXT("ToolsetImage")));
			InnerSchema->SetObjectField(TEXT("properties"), InnerProps);
			TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(InnerSchema);

			TSharedRef<FJsonObject> InnerValue = MakeShared<FJsonObject>();
			InnerValue->SetStringField(TEXT("Caption"), TEXT("hello"));
			InnerValue->SetObjectField(TEXT("Thumbnail"), MakeMediaJson(TEXT("image/jpeg"), TEXT("ZmFrZQ==")));
			const FString JsonString = SerializeReturnValueObject(InnerValue);

			FModelContextProtocolToolResult Result = Transform(JsonString, OutputSchema, TEXT("CaptureAsset"));

			TestEqual(TEXT("one ImageContent block"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 1);

			TSharedPtr<FJsonValue> Caption = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/Caption"));
			if (TestTrue(TEXT("Caption preserved"), Caption.IsValid()))
			{
				FString CaptionString;
				Caption->TryGetString(CaptionString);
				TestEqual(TEXT("Caption value"), CaptionString, TEXT("hello"));
			}

			TSharedPtr<FJsonValue> Thumbnail = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/Thumbnail"));
			if (TestTrue(TEXT("Thumbnail slot present"), Thumbnail.IsValid()))
			{
				const FString Uri = GetImageSlotUri(Thumbnail);
				TestTrue(TEXT("URI ends with the JSON Pointer nested path"), Uri.EndsWith(TEXT(":/returnValue/Thumbnail")));
			}
		});
	});

	Describe(TEXT("with FToolsetImage deeply nested"), [this]
	{
		It(TEXT("walks struct-in-struct and emits the URI at the deep path"), [this]
		{
			TSharedRef<FJsonObject> ImageNode = MakeMediaStructSchema(TEXT("ToolsetImage"));

			TSharedRef<FJsonObject> InnerStruct = MakeShared<FJsonObject>();
			InnerStruct->SetStringField(TEXT("type"), TEXT("object"));
			TSharedRef<FJsonObject> InnerProps = MakeShared<FJsonObject>();
			InnerProps->SetObjectField(TEXT("Image"), ImageNode);
			InnerStruct->SetObjectField(TEXT("properties"), InnerProps);

			TSharedRef<FJsonObject> OuterStruct = MakeShared<FJsonObject>();
			OuterStruct->SetStringField(TEXT("type"), TEXT("object"));
			TSharedRef<FJsonObject> OuterProps = MakeShared<FJsonObject>();
			OuterProps->SetObjectField(TEXT("Container"), InnerStruct);
			OuterStruct->SetObjectField(TEXT("properties"), OuterProps);

			TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(OuterStruct);

			TSharedRef<FJsonObject> Container = MakeShared<FJsonObject>();
			Container->SetObjectField(TEXT("Image"), MakeMediaJson(TEXT("image/png"), TEXT("AAAA")));
			TSharedRef<FJsonObject> Outer = MakeShared<FJsonObject>();
			Outer->SetObjectField(TEXT("Container"), Container);
			const FString JsonString = SerializeReturnValueObject(Outer);

			FModelContextProtocolToolResult Result = Transform(JsonString, OutputSchema);
			TestEqual(TEXT("one ImageContent block"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 1);

			TSharedPtr<FJsonValue> Slot = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/Container/Image"));
			if (TestTrue(TEXT("deep slot present"), Slot.IsValid()))
			{
				TestTrue(TEXT("URI ends with the JSON Pointer deep path"), GetImageSlotUri(Slot).EndsWith(TEXT(":/returnValue/Container/Image")));
			}
		});
	});

	Describe(TEXT("with an array of FToolsetImage"), [this]
	{
		It(TEXT("extracts every element, indexes paths by position, and produces a block per element"), [this]
		{
			TSharedRef<FJsonObject> ArraySchema = MakeShared<FJsonObject>();
			ArraySchema->SetStringField(TEXT("type"), TEXT("array"));
			ArraySchema->SetObjectField(TEXT("items"), MakeMediaStructSchema(TEXT("ToolsetImage")));
			TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(ArraySchema);

			TArray<TSharedPtr<FJsonValue>> Array;
			Array.Add(MakeShared<FJsonValueObject>(MakeMediaJson(TEXT("image/png"), TEXT("aaaa"))));
			Array.Add(MakeShared<FJsonValueObject>(MakeMediaJson(TEXT("image/jpeg"), TEXT("bbbb"))));
			const FString JsonString = SerializeReturnValue(MakeShared<FJsonValueArray>(Array));

			FModelContextProtocolToolResult Result = Transform(JsonString, OutputSchema);

			const TArray<TSharedPtr<FJsonObject>> ImageBlocks = ContentBlocksOfType(Result.JsonObject, TEXT("image"));
			TestEqual(TEXT("two ImageContent blocks"), ImageBlocks.Num(), 2);
			if (ImageBlocks.Num() == 2)
			{
				FString FirstMime, SecondMime;
				ImageBlocks[0]->TryGetStringField(TEXT("mimeType"), FirstMime);
				ImageBlocks[1]->TryGetStringField(TEXT("mimeType"), SecondMime);
				TestEqual(TEXT("first mime"), FirstMime, TEXT("image/png"));
				TestEqual(TEXT("second mime"), SecondMime, TEXT("image/jpeg"));
			}

			TSharedPtr<FJsonValue> Slot0 = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/0"));
			TSharedPtr<FJsonValue> Slot1 = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/1"));
			TestTrue(TEXT("slot 0 URI uses JSON Pointer index"), GetImageSlotUri(Slot0).EndsWith(TEXT(":/returnValue/0")));
			TestTrue(TEXT("slot 1 URI uses JSON Pointer index"), GetImageSlotUri(Slot1).EndsWith(TEXT(":/returnValue/1")));
		});
	});

	Describe(TEXT("with multiple sibling media slots of different mimeTypes"), [this]
	{
		It(TEXT("preserves each slot's mimeType on its corresponding extracted block"), [this]
		{
			TSharedRef<FJsonObject> InnerSchema = MakeShared<FJsonObject>();
			InnerSchema->SetStringField(TEXT("type"), TEXT("object"));
			TSharedRef<FJsonObject> InnerProps = MakeShared<FJsonObject>();
			InnerProps->SetObjectField(TEXT("Png"), MakeMediaStructSchema(TEXT("ToolsetImage")));
			InnerProps->SetObjectField(TEXT("Jpeg"), MakeMediaStructSchema(TEXT("ToolsetImage")));
			InnerSchema->SetObjectField(TEXT("properties"), InnerProps);
			TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(InnerSchema);

			TSharedRef<FJsonObject> InnerValue = MakeShared<FJsonObject>();
			InnerValue->SetObjectField(TEXT("Png"), MakeMediaJson(TEXT("image/png"), TEXT("AA==")));
			InnerValue->SetObjectField(TEXT("Jpeg"), MakeMediaJson(TEXT("image/jpeg"), TEXT("BA==")));
			const FString JsonString = SerializeReturnValueObject(InnerValue);

			FModelContextProtocolToolResult Result = Transform(JsonString, OutputSchema);

			TSet<FString> SeenMimes;
			for (const TSharedPtr<FJsonObject>& Block : ContentBlocksOfType(Result.JsonObject, TEXT("image")))
			{
				FString Mime;
				Block->TryGetStringField(TEXT("mimeType"), Mime);
				SeenMimes.Add(Mime);
			}
			TestTrue(TEXT("PNG block emitted"), SeenMimes.Contains(TEXT("image/png")));
			TestTrue(TEXT("JPEG block emitted"), SeenMimes.Contains(TEXT("image/jpeg")));
		});
	});

	Describe(TEXT("when a marked slot's runtime value is malformed"), [this]
	{
		It(TEXT("fails the whole call via MakeErrorResult; no partial extraction"), [this]
		{
			TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(MakeMediaStructSchema(TEXT("ToolsetImage")));
			TSharedRef<FJsonObject> InnerValue = MakeShared<FJsonObject>();
			InnerValue->SetStringField(TEXT("mimeType"), TEXT("image/png"));
			InnerValue->SetStringField(TEXT("data"), TEXT(""));  // empty
			const FString JsonString = SerializeReturnValueObject(InnerValue);

			FModelContextProtocolToolResult Result = Transform(JsonString, OutputSchema);
			if (TestTrue(TEXT("result valid"), Result.JsonObject.IsValid()))
			{
				bool bIsError = false;
				Result.JsonObject->TryGetBoolField(TEXT("isError"), bIsError);
				TestTrue(TEXT("isError set"), bIsError);
			}
			TestEqual(TEXT("no ImageContent emitted"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 0);
		});
	});

	Describe(TEXT("URI uniqueness"), [this]
	{
		It(TEXT("two consecutive calls with identical inputs produce different URIs (per-call correlation id)"), [this]
		{
			TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(MakeMediaStructSchema(TEXT("ToolsetImage")));
			const FString JsonString = SerializeReturnValueObject(MakeMediaJson(TEXT("image/png"), TEXT("WA==")));

			FModelContextProtocolToolResult ResultA = Transform(JsonString, OutputSchema);
			FModelContextProtocolToolResult ResultB = Transform(JsonString, OutputSchema);

			TSharedPtr<FJsonValue> SlotA = ResolvePointer(ResultA.JsonObject, TEXT("/structuredContent/returnValue"));
			TSharedPtr<FJsonValue> SlotB = ResolvePointer(ResultB.JsonObject, TEXT("/structuredContent/returnValue"));
			const FString UriA = GetImageSlotUri(SlotA);
			const FString UriB = GetImageSlotUri(SlotB);
			TestTrue(TEXT("first call produces a URI"), UriA.StartsWith(TEXT("urn:toolresult:")));
			TestTrue(TEXT("second call produces a URI"), UriB.StartsWith(TEXT("urn:toolresult:")));
			TestNotEqual(TEXT("URIs differ between calls"), UriA, UriB);
		});
	});

	Describe(TEXT("with a null at the only declared media slot"), [this]
	{
		It(TEXT("skips the slot with a Warning and keeps structured output without ImageContent"), [this]
		{
			TSharedRef<FJsonObject> InnerSchema = MakeShared<FJsonObject>();
			InnerSchema->SetStringField(TEXT("type"), TEXT("object"));
			TSharedRef<FJsonObject> InnerProps = MakeShared<FJsonObject>();
			InnerProps->SetObjectField(TEXT("Caption"), MakeStringSchema());
			InnerProps->SetObjectField(TEXT("Thumbnail"), MakeMediaStructSchema(TEXT("ToolsetImage")));
			InnerSchema->SetObjectField(TEXT("properties"), InnerProps);
			TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(InnerSchema);

			TSharedRef<FJsonObject> InnerValue = MakeShared<FJsonObject>();
			InnerValue->SetStringField(TEXT("Caption"), TEXT("hello"));
			InnerValue->SetField(TEXT("Thumbnail"), MakeShared<FJsonValueNull>());
			const FString JsonString = SerializeReturnValueObject(InnerValue);

			AddExpectedError(TEXT("emitted null at media slot"), EAutomationExpectedErrorFlags::Contains, 1);

			FModelContextProtocolToolResult Result = Transform(JsonString, OutputSchema);

			TestEqual(TEXT("no ImageContent emitted"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 0);
			TestEqual(TEXT("compatibility text remains"), ContentBlocksOfType(Result.JsonObject, TEXT("text")).Num(), 1);
			const TSharedPtr<FJsonValue> Thumbnail = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/Thumbnail"));
			if (TestTrue(TEXT("null media slot stays in structured output"), Thumbnail.IsValid()))
			{
				TestEqual(TEXT("media slot remains null"), Thumbnail->Type, EJson::Null);
			}
			bool bIsError = false;
			Result.JsonObject->TryGetBoolField(TEXT("isError"), bIsError);
			TestFalse(TEXT("call is not an error"), bIsError);
		});
	});

	Describe(TEXT("with a null alongside a populated media slot"), [this]
	{
		It(TEXT("skips the null with a Warning, extracts the populated slot, and preserves the null in structuredContent"), [this]
		{
			TSharedRef<FJsonObject> InnerSchema = MakeShared<FJsonObject>();
			InnerSchema->SetStringField(TEXT("type"), TEXT("object"));
			TSharedRef<FJsonObject> InnerProps = MakeShared<FJsonObject>();
			InnerProps->SetObjectField(TEXT("Png"), MakeMediaStructSchema(TEXT("ToolsetImage")));
			InnerProps->SetObjectField(TEXT("Jpeg"), MakeMediaStructSchema(TEXT("ToolsetImage")));
			InnerSchema->SetObjectField(TEXT("properties"), InnerProps);
			TSharedRef<FJsonObject> OutputSchema = MakeReturnValueOutputSchema(InnerSchema);

			TSharedRef<FJsonObject> InnerValue = MakeShared<FJsonObject>();
			InnerValue->SetObjectField(TEXT("Png"), MakeMediaJson(TEXT("image/png"), TEXT("AA==")));
			InnerValue->SetField(TEXT("Jpeg"), MakeShared<FJsonValueNull>());
			const FString JsonString = SerializeReturnValueObject(InnerValue);

			AddExpectedError(TEXT("emitted null at media slot"), EAutomationExpectedErrorFlags::Contains, 1);

			FModelContextProtocolToolResult Result = Transform(JsonString, OutputSchema);

			TestEqual(TEXT("one ImageContent block extracted"), ContentBlocksOfType(Result.JsonObject, TEXT("image")).Num(), 1);

			TSharedPtr<FJsonValue> PngSlot = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/Png"));
			if (TestTrue(TEXT("Png slot present"), PngSlot.IsValid()))
			{
				TestTrue(TEXT("Png URI ends with the JSON Pointer path"), GetImageSlotUri(PngSlot).EndsWith(TEXT(":/returnValue/Png")));
			}

			TSharedPtr<FJsonValue> JpegSlot = ResolvePointer(Result.JsonObject, TEXT("/structuredContent/returnValue/Jpeg"));
			if (TestTrue(TEXT("Jpeg slot present"), JpegSlot.IsValid()))
			{
				TestEqual(TEXT("Jpeg slot remains JSON null"), static_cast<int32>(JpegSlot->Type), static_cast<int32>(EJson::Null));
			}
		});
	});
	Describe(TEXT("OnGatherInstructions"), [this]
	{
		It(TEXT("forwards the toolset registry instructions to the MCP module"), [this]
		{
			UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			const IModelContextProtocolModule* Module = IModelContextProtocolModule::Get();
			if (!TestNotNull(TEXT("Registry"), Registry) || !TestNotNull(TEXT("Module"), Module))
			{
				return;
			}

			const FDelegateHandle Handle = Registry->OnGatherInstructions().AddLambda([](TArray<FString>& OutInstructions)
			{
				OutInstructions.Add(TEXT("Registry instruction"));
			});
			ON_SCOPE_EXIT
			{
				Registry->OnGatherInstructions().Remove(Handle);
			};

			TestTrue(TEXT("MCP instructions contain the registry instruction"), Module->GatherInstructions().Contains(TEXT("Registry instruction")));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
