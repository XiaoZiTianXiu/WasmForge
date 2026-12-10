// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolServerAccessor.h"
#include "ModelContextProtocolTestCase.h"
#include "ModelContextProtocol.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolSettings.h"
#include "ModelContextProtocolVersion.h"
#include "ModelContextProtocolUtils.h"
#include "Mocks/MockModelContextProtocolResourceProvider.h"
#include "Mocks/MockModelContextProtocolTool.h"

#include "Containers/StringConv.h"
#include "Containers/StringView.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/PlatformMisc.h"
#include "HttpServerRequest.h"
#include "IModelContextProtocolModule.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "Misc/CommandLine.h"
#include "Misc/EngineVersion.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "Misc/StringOutputDevice.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Templates/Function.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FModelContextProtocolResponseTests, "AIAssistant.ModelContextProtocol.Response", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	TSharedPtr<FJsonObject> ParseResponse(const FHttpServerResponse& Response);
END_DEFINE_SPEC(FModelContextProtocolResponseTests)

TSharedPtr<FJsonObject> FModelContextProtocolResponseTests::ParseResponse(const FHttpServerResponse& Response)
{
	if (!TestFalse("The response body is not empty", Response.Body.IsEmpty()))
	{
		return nullptr;
	}
	const FString Body(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response.Body.GetData()), Response.Body.Num()));
	TSharedPtr<FJsonObject> Object;
	TestTrue("The response is valid JSON", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Object));
	return Object;
}

void FModelContextProtocolResponseTests::Define()
{
	using namespace UE::ModelContextProtocol;

	for (const FProtocolVersionInfo& Entry : GetProtocolVersions())
	{
		const EProtocolVersion Version = Entry.Version;
		Describe(Entry.Identifier, [this, Version]()
		{

			for (const bool bRemoveSelf : {false, true})
			{
				It(bRemoveSelf ? TEXT("retains a tool removed by its descriptor getter") : TEXT("skips a later tool removed by a descriptor getter"), [this, Version, bRemoveSelf]()
				{
					struct FRemovingTool : FMockModelContextProtocolTool
					{
						TFunction<void()> OnGetOutputSchema;
						virtual TSharedPtr<FJsonObject> GetOutputJsonSchema() const override
						{
							if (OnGetOutputSchema) { OnGetOutputSchema(); }
							return FMockModelContextProtocolTool::GetOutputJsonSchema();
						}
					};
					const TSharedRef<FRemovingTool> First = MakeShared<FRemovingTool>();
					const TSharedRef<FMockModelContextProtocolTool> Second = MakeShared<FMockModelContextProtocolTool>();
					First->Name = TEXT("descriptor_removal_first");
					Second->Name = TEXT("descriptor_removal_second");
					IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
					if (!TestTrue("The first tool registers", Module.AddTool(First))) { return; }
					ON_SCOPE_EXIT { First->OnGetOutputSchema = nullptr; Module.RemoveTool(First); Module.RemoveTool(Second); };
					if (!TestTrue("The second tool registers", Module.AddTool(Second))) { return; }
					bool bRemoved = false;
					First->OnGetOutputSchema = [&Module, &First, &Second, &bRemoved, bRemoveSelf]() { bRemoved = bRemoveSelf ? Module.RemoveTool(First) : Module.RemoveTool(Second); };
					TGuardValue<int32> PageSize(PaginationPageSize, 0);
					FModelContextProtocolServer Server;
					FHttpServerRequest Request;
					TOptional<EProtocolVersion> SelectedVersion;
					if (Version == EProtocolVersion::Version2026_07_28) { SelectedVersion = Version; }
					else
					{
						const FString SessionId = TEXT("descriptor-removal-session");
						FServerAccessor::AddInitializedSession(Server, SessionId, Version);
						Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
					}
					TUniquePtr<FHttpServerResponse> Response;
					TestTrue("Tool listing completes after deregistration", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("descriptor-removal")), TEXT("tools/list"), MakeShared<FJsonObject>(), SelectedVersion, [&Response](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); }));
					TestTrue("The descriptor getter removes its selected tool", bRemoved);
					if (!TestTrue("Tool listing returns a response", Response.IsValid())) { return; }
					TestEqual("Tool listing succeeds", Response->Code, EHttpServerResponseCodes::Ok);
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					if (!Envelope.IsValid()) { return; }
					const TSharedPtr<FJsonObject>* Result = nullptr;
					if (!TestTrue("Tool listing returns a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
					const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
					if (!TestTrue("Tool listing returns tools", (*Result)->TryGetArrayField(TEXT("tools"), Tools))) { return; }
					const bool bSecondListed = Tools->ContainsByPredicate([&Second](const TSharedPtr<FJsonValue>& Value) { return Value->AsObject()->GetStringField(TEXT("name")) == Second->Name; });
					TestEqual("Only the registered later tool is listed", bSecondListed, bRemoveSelf);
				});
			}


			Describe("NativeDescriptorDepth", [this, Version]()
			{
				for (const bool bResource : {false, true})
				{
					for (const int32 Depth : {127, 128, 129})
					{
						It(FString::Printf(TEXT("paginates %s descriptors at depth %d"), bResource ? TEXT("resource") : TEXT("tool"), Depth), [this, Version, bResource, Depth]()
						{
							IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
							const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
							const TSharedRef<FMockModelContextProtocolTool> Neighbor = MakeShared<FMockModelContextProtocolTool>();
							Tool->Name = TEXT("native_depth_probe");
							Neighbor->Name = TEXT("native_depth_neighbor");
							Tool->InputSchema = MakeShared<FJsonObject>();
							Tool->InputSchema->SetStringField(TEXT("type"), TEXT("object"));
							const TSharedRef<FMockModelContextProtocolResourceProvider> Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
							Provider->AddTextResource(TEXT("test://native-depth/probe"), TEXT("probe"), FString(TEXT("native_depth_probe")));
							Provider->AddTextResource(TEXT("test://native-depth/neighbor"), TEXT("neighbor"), FString(TEXT("native_depth_neighbor")));
							const TSharedPtr<FJsonObject> Producer = bResource ? Provider->Descriptors[0].GetJsonObject() : Tool->InputSchema.ToSharedRef();
							TArray<TSharedPtr<FJsonObject>> Parents;
							TSharedPtr<FJsonObject> Node = Producer;
							const int32 InitialDepth = bResource ? 1 : 2;
							for (int32 Level = InitialDepth; Level < Depth; ++Level)
							{
								const TSharedRef<FJsonObject> Child = MakeShared<FJsonObject>();
								Parents.Add(Node);
								Node->SetObjectField(TEXT("depthProbe"), Child);
								Node = Child;
							}
							ON_SCOPE_EXIT { for (const TSharedPtr<FJsonObject>& Parent : Parents) { Parent->RemoveField(TEXT("depthProbe")); } };
							if (bResource) { Module.AddResourceProvider(Provider); }
							else { if (!TestTrue(TEXT("the producer registers"), Module.AddTool(Tool))) { return; } if (!TestTrue(TEXT("the neighbor registers"), Module.AddTool(Neighbor))) { Module.RemoveTool(Tool); return; } }
							ON_SCOPE_EXIT { if (bResource) { Module.RemoveResourceProvider(Provider); } else { Module.RemoveTool(Tool); Module.RemoveTool(Neighbor); } };
							TGuardValue<int32> PageSize(PaginationPageSize, 1);
							FModelContextProtocolServer Server;
							FHttpServerRequest Request;
							TOptional<EProtocolVersion> SelectedVersion;
							if (Version == EProtocolVersion::Version2026_07_28) { SelectedVersion = Version; }
							else { FServerAccessor::AddInitializedSession(Server, TEXT("native-depth-session"), Version); Request.Headers.Add(TEXT("Mcp-Session-Id"), {TEXT("native-depth-session")}); }
							FModelContextProtocolResourceDescriptorList ResourceDescriptors;
							if (bResource) { for (const TSharedRef<IModelContextProtocolResourceProvider>& RegisteredProvider : Module.GetResourceProviders()) { RegisteredProvider->ListResources(ResourceDescriptors); } }
							const int32 MaximumPages = bResource ? ResourceDescriptors.Num() + 1 : Module.GetTools().Num() + 1;
							int32 ProbeCount = 0;
							int32 NeighborCount = 0;
							FString Cursor;
							bool bFinished = false;
							if (Depth > MaximumJsonContainerDepth) { AddExpectedError(bResource ? TEXT("Omitting an invalid MCP resource descriptor") : TEXT("Omitting MCP tool with an invalid or excessive descriptor graph"), EAutomationExpectedErrorFlags::Contains, FMath::Max(1, MaximumPages - 2)); }
							for (int32 Page = 0; Page < MaximumPages; ++Page)
							{
								const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
								if (!Cursor.IsEmpty()) { Parameters->SetStringField(TEXT("cursor"), Cursor); }
								TUniquePtr<FHttpServerResponse> Response;
								TestTrue(TEXT("the page completes"), FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("native-depth")), bResource ? TEXT("resources/list") : TEXT("tools/list"), Parameters, SelectedVersion, [&Response](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); }));
								if (!TestTrue(TEXT("the page response exists"), Response.IsValid())) { return; }
								TestEqual(TEXT("depth rejection does not reject the page"), Response->Code, EHttpServerResponseCodes::Ok);
								const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
								const TSharedPtr<FJsonObject>* Result = nullptr;
								if (!Envelope.IsValid() || !TestTrue(TEXT("the page result exists"), Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
								const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
								if (!TestTrue(TEXT("the descriptor array exists"), (*Result)->TryGetArrayField(bResource ? TEXT("resources") : TEXT("tools"), Items))) { return; }
								TestTrue(TEXT("the filtered page respects its size"), Items->Num() <= 1);
								for (const TSharedPtr<FJsonValue>& Item : *Items)
								{
									const TSharedPtr<FJsonObject>* Descriptor = nullptr;
								if (!Item.IsValid() || !Item->TryGetObject(Descriptor) || !Descriptor || !Descriptor->IsValid()) { AddError(TEXT("the descriptor is an object")); return; }
									FString Name;
									if (!TestTrue(TEXT("the descriptor has a name"), (*Descriptor)->TryGetStringField(TEXT("name"), Name))) { return; }
									ProbeCount += Name == TEXT("native_depth_probe");
									NeighborCount += Name == TEXT("native_depth_neighbor");
								}
								if (!(*Result)->TryGetStringField(TEXT("nextCursor"), Cursor)) { bFinished = true; break; }
							}
							TestTrue(TEXT("pagination terminates"), bFinished);
							TestEqual(TEXT("only accepted producer depths appear"), ProbeCount, Depth <= MaximumJsonContainerDepth ? 1 : 0);
							TestEqual(TEXT("the valid neighbor appears once"), NeighborCount, 1);
							TestTrue(TEXT("the producer retains its original child reference"), Producer->GetObjectField(TEXT("depthProbe")) == Parents[1]);
						});
					}
				}
			});

			Describe("ParameterHeaders", [this, Version]()
			{

				It("terminates for a cyclic property schema", [this, Version]()
				{
					const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
					Tool->Name = TEXT("cyclic_parameter_header_probe");
					Tool->InputSchema = MakeShared<FJsonObject>();
					Tool->InputSchema->SetStringField(TEXT("type"), TEXT("object"));
					const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
					Properties->SetObjectField(TEXT("child"), Tool->InputSchema);
					Tool->InputSchema->SetObjectField(TEXT("properties"), Properties);
					IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
					if (!TestTrue("The cyclic-schema tool registers", Module.AddTool(Tool))) { Properties->RemoveField(TEXT("child")); return; }
					ON_SCOPE_EXIT { Properties->RemoveField(TEXT("child")); Module.RemoveTool(Tool); };
					FModelContextProtocolServer Server;
					const TSharedPtr<FModelContextProtocolSession> Session = Version == EProtocolVersion::Version2026_07_28 ? TSharedPtr<FModelContextProtocolSession>() : FServerAccessor::AddInitializedSession(Server, TEXT("cyclic-schema-session"), Version);
					FHttpServerRequest Request;
					TUniquePtr<FHttpServerResponse> Response;
					TestTrue("The cyclic-schema call completes", FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueString>(TEXT("cyclic-schema")), Tool->Name, Request, MakeShared<FJsonObject>(), [&Response](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); }));
					TestTrue("The schema walk reaches tool execution", Tool->bRunCalled);
					if (!TestTrue("The cyclic-schema call returns a response", Response.IsValid())) { return; }
					TestEqual("The cyclic-schema call succeeds", Response->Code, EHttpServerResponseCodes::Ok);
				});

				const TCHAR* InvalidTypes[] = {nullptr, TEXT("String"), TEXT("INTEGER"), TEXT("Boolean")};
				for (const TCHAR* InvalidType : InvalidTypes)
				{
					It(InvalidType ? FString::Printf(TEXT("filters invalid %s definitions and rechecks changed annotations"), InvalidType) : TEXT("filters invalid definitions and rechecks changed annotations"), [this, Version, InvalidType]()
					{
						const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
						const TSharedRef<FMockModelContextProtocolTool> Neighbor = MakeShared<FMockModelContextProtocolTool>();
						Tool->Name = TEXT("parameter_header_changed_probe");
						Neighbor->Name = TEXT("parameter_header_valid_neighbor");
						Tool->InputSchema = FMockModelContextProtocolTool::MakeTestInputSchema({{TEXT("region"), TEXT("string")}, {TEXT("broken"), TEXT("string")}});
						const TSharedPtr<FJsonObject> Region = Tool->InputSchema->GetObjectField(TEXT("properties"))->GetObjectField(TEXT("region"));
						const TSharedPtr<FJsonObject> Broken = Tool->InputSchema->GetObjectField(TEXT("properties"))->GetObjectField(TEXT("broken"));
						Region->SetStringField(TEXT("x-mcp-header"), TEXT("Region"));
						Neighbor->InputSchema = FMockModelContextProtocolTool::MakeTestInputSchema({{TEXT("region"), TEXT("string")}});
						Neighbor->InputSchema->GetObjectField(TEXT("properties"))->GetObjectField(TEXT("region"))->SetStringField(TEXT("x-mcp-header"), TEXT("Region"));
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						if (!TestTrue("The producer registers", Module.AddTool(Tool))) { return; }
						ON_SCOPE_EXIT { Module.RemoveTool(Tool); Module.RemoveTool(Neighbor); };
						if (!TestTrue("The valid neighbor registers", Module.AddTool(Neighbor))) { return; }
						TGuardValue<int32> PageSize(PaginationPageSize, 0);
						FModelContextProtocolServer Server;
						FHttpServerRequest Request;
						TOptional<EProtocolVersion> SelectedVersion;
						TSharedPtr<FModelContextProtocolSession> Session;
						if (Version == EProtocolVersion::Version2026_07_28) { SelectedVersion = Version; }
						else { Session = FServerAccessor::AddInitializedSession(Server, TEXT("parameter-header-changed-session"), Version); Request.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID}); }
						for (const bool bInvalid : {false, true})
						{
							if (bInvalid)
							{
								if (InvalidType) { Broken->SetStringField(TEXT("type"), InvalidType); Broken->SetStringField(TEXT("x-mcp-header"), TEXT("Broken")); }
								else { Broken->SetNumberField(TEXT("x-mcp-header"), 7); }
							}
							if (bInvalid && Version == EProtocolVersion::Version2026_07_28) { AddExpectedError(TEXT("Omitting MCP tool 'parameter_header_changed_probe' with an invalid descriptor"), EAutomationExpectedErrorFlags::Contains, 1); }
							TUniquePtr<FHttpServerResponse> Response;
							TestTrue("Discovery completes", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("header-discovery")), TEXT("tools/list"), MakeShared<FJsonObject>(), SelectedVersion, [&Response](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); }));
							if (!TestTrue("Discovery returns a response", Response.IsValid())) { return; }
							TestEqual("Invalid definitions do not reject discovery", Response->Code, EHttpServerResponseCodes::Ok);
							const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
							const TSharedPtr<FJsonObject>* Result = nullptr;
							const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
							if (!Envelope.IsValid() || !TestTrue("Discovery returns tools", Envelope->TryGetObjectField(TEXT("result"), Result) && (*Result)->TryGetArrayField(TEXT("tools"), Tools))) { return; }
							if (!Tools) { return; }
							int32 ProducerCount = 0;
							int32 NeighborCount = 0;
							for (const TSharedPtr<FJsonValue>& Value : *Tools)
							{
								const TSharedPtr<FJsonObject>* Descriptor = nullptr;
								FString Name;
								if (!TestTrue("Each descriptor has a name", Value.IsValid() && Value->TryGetObject(Descriptor) && (*Descriptor)->TryGetStringField(TEXT("name"), Name))) { return; }
								ProducerCount += Name == Tool->Name;
								NeighborCount += Name == Neighbor->Name;
							}
							TestEqual("Only July omits invalid annotations", ProducerCount, bInvalid && Version == EProtocolVersion::Version2026_07_28 ? 0 : 1);
							TestEqual("The valid annotated neighbor stays available", NeighborCount, 1);
							TestFalse("Discovery does not execute the producer", Tool->bRunAsyncCalled);
						}
						const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
						Arguments->SetStringField(TEXT("region"), TEXT("west"));
						Request.Headers.Add(TEXT("Mcp-Param-Region"), {TEXT("west")});
						TUniquePtr<FHttpServerResponse> Response;
						TestTrue("The changed-schema call completes", FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueString>(TEXT("changed-header")), Tool->Name, Request, Arguments, [&Response](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); }));
						const bool bAccepted = Version != EProtocolVersion::Version2026_07_28;
						TestEqual("Changed invalid annotations block July asynchronous execution", Tool->bRunAsyncCalled, bAccepted);
						TestEqual("Changed invalid annotations block July producer execution", Tool->bRunCalled, bAccepted);
						if (!TestTrue("The call returns a response", Response.IsValid())) { return; }
						TestEqual("Changed invalid annotations produce recoverable rejection", Response->Code, bAccepted ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::BadRequest);
						if (InvalidType) { TestTrue("The producer keeps its invalid type", Broken->GetStringField(TEXT("type")).Equals(InvalidType, ESearchCase::CaseSensitive)); }
						else { TestEqual("The producer keeps its invalid annotation", Broken->GetNumberField(TEXT("x-mcp-header")), 7.0); }
					});

				}

				for (const bool bNested : {false, true})
				{
					It(bNested ? TEXT("rejects duplicate annotations beneath shared parents") : TEXT("rejects duplicate annotations on shared properties"), [this, Version, bNested]()
					{
						const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
						const TSharedRef<FMockModelContextProtocolTool> Neighbor = MakeShared<FMockModelContextProtocolTool>();
						Tool->Name = TEXT("parameter_header_shared_probe");
						Neighbor->Name = TEXT("parameter_header_valid_neighbor");
						Tool->InputSchema = FMockModelContextProtocolTool::MakeTestInputSchema({});
						const TSharedPtr<FJsonObject> Properties = Tool->InputSchema->GetObjectField(TEXT("properties"));
						const TSharedRef<FJsonObject> Region = MakeShared<FJsonObject>();
						Region->SetStringField(TEXT("type"), TEXT("string"));
						Region->SetStringField(TEXT("x-mcp-header"), TEXT("Region"));
						const TSharedRef<FJsonObject> Shared = bNested ? FMockModelContextProtocolTool::MakeTestInputSchema({}) : Region;
						if (bNested) { Shared->GetObjectField(TEXT("properties"))->SetObjectField(TEXT("region"), Region); }
						Properties->SetObjectField(TEXT("first"), Shared);
						Neighbor->InputSchema = FMockModelContextProtocolTool::MakeTestInputSchema({{TEXT("region"), TEXT("string")}});
						Neighbor->InputSchema->GetObjectField(TEXT("properties"))->GetObjectField(TEXT("region"))->SetStringField(TEXT("x-mcp-header"), TEXT("Region"));
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						if (!TestTrue("The producer registers", Module.AddTool(Tool))) { return; }
						ON_SCOPE_EXIT { Module.RemoveTool(Tool); Module.RemoveTool(Neighbor); };
						if (!TestTrue("The valid neighbor registers", Module.AddTool(Neighbor))) { return; }
						TGuardValue<int32> PageSize(PaginationPageSize, 0);
						FModelContextProtocolServer Server;
						FHttpServerRequest Request;
						TOptional<EProtocolVersion> SelectedVersion;
						TSharedPtr<FModelContextProtocolSession> Session;
						if (Version == EProtocolVersion::Version2026_07_28) { SelectedVersion = Version; }
						else { Session = FServerAccessor::AddInitializedSession(Server, TEXT("parameter-header-changed-session"), Version); Request.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID}); }
						for (const bool bInvalid : {false, true})
						{
							if (bInvalid) { Properties->SetObjectField(TEXT("second"), Shared); }
							if (bInvalid && Version == EProtocolVersion::Version2026_07_28) { AddExpectedError(TEXT("Omitting MCP tool 'parameter_header_shared_probe' with an invalid descriptor"), EAutomationExpectedErrorFlags::Contains, 1); }
							TUniquePtr<FHttpServerResponse> Response;
							TestTrue("Discovery completes", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("header-discovery")), TEXT("tools/list"), MakeShared<FJsonObject>(), SelectedVersion, [&Response](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); }));
							if (!TestTrue("Discovery returns a response", Response.IsValid())) { return; }
							TestEqual("Invalid definitions do not reject discovery", Response->Code, EHttpServerResponseCodes::Ok);
							const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
							const TSharedPtr<FJsonObject>* Result = nullptr;
							const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
							if (!Envelope.IsValid() || !TestTrue("Discovery returns tools", Envelope->TryGetObjectField(TEXT("result"), Result) && (*Result)->TryGetArrayField(TEXT("tools"), Tools))) { return; }
							if (!Tools) { return; }
							int32 ProducerCount = 0;
							int32 NeighborCount = 0;
							for (const TSharedPtr<FJsonValue>& Value : *Tools)
							{
								const TSharedPtr<FJsonObject>* Descriptor = nullptr;
								FString Name;
								if (!TestTrue("Each descriptor has a name", Value.IsValid() && Value->TryGetObject(Descriptor) && (*Descriptor)->TryGetStringField(TEXT("name"), Name))) { return; }
								ProducerCount += Name == Tool->Name;
								NeighborCount += Name == Neighbor->Name;
							}
							TestEqual("Only July omits invalid annotations", ProducerCount, bInvalid && Version == EProtocolVersion::Version2026_07_28 ? 0 : 1);
							TestEqual("The valid annotated neighbor stays available", NeighborCount, 1);
							TestFalse("Discovery does not execute the producer", Tool->bRunAsyncCalled);
						}
						const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
						const TSharedRef<FJsonObject> NestedArguments = MakeShared<FJsonObject>();
						NestedArguments->SetStringField(TEXT("region"), TEXT("west"));
						if (bNested) { Arguments->SetObjectField(TEXT("first"), NestedArguments); Arguments->SetObjectField(TEXT("second"), NestedArguments); }
						else { Arguments->SetStringField(TEXT("first"), TEXT("west")); Arguments->SetStringField(TEXT("second"), TEXT("west")); }
						Request.Headers.Add(TEXT("Mcp-Param-Region"), {TEXT("west")});
						TUniquePtr<FHttpServerResponse> Response;
						TestTrue("The changed-schema call completes", FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueString>(TEXT("changed-header")), Tool->Name, Request, Arguments, [&Response](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); }));
						const bool bAccepted = Version != EProtocolVersion::Version2026_07_28;
						TestEqual("Changed invalid annotations block July asynchronous execution", Tool->bRunAsyncCalled, bAccepted);
						TestEqual("Changed invalid annotations block July producer execution", Tool->bRunCalled, bAccepted);
						if (!TestTrue("The call returns a response", Response.IsValid())) { return; }
						TestEqual("Changed invalid annotations produce recoverable rejection", Response->Code, bAccepted ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::BadRequest);
						TestTrue("Validation preserves shared producer references", Properties->GetObjectField(TEXT("first")) == Properties->GetObjectField(TEXT("second")));
					});

				}

				struct FHeaderCase
				{
					const TCHAR* Name;
					const TCHAR* Arguments;
					TArray<TPair<FString, FString>> Headers;
					bool bAccepted;
					const TCHAR* Schema = nullptr;
				};
				const TCHAR* DefaultSchema = TEXT("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"},\"count\":{\"type\":\"integer\",\"x-mcp-header\":\"Count\"},\"flag\":{\"type\":\"boolean\",\"x-mcp-header\":\"Flag\"},\"nested\":{\"type\":\"object\",\"properties\":{\"value/with~symbols\":{\"type\":\"string\",\"x-mcp-header\":\"Nested\"}}}}}");
				const FHeaderCase Cases[] = {
					{TEXT("absent optional properties"), TEXT("{}"), {}, true},
					{TEXT("null value without header"), TEXT("{\"region\":null}"), {}, true},
					{TEXT("null value with header"), TEXT("{\"region\":null}"), {{TEXT("Mcp-Param-Region"), TEXT("west")}}, false},
					{TEXT("plain string matching"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("west")}}, true},
					{TEXT("plain string missing"), TEXT("{\"region\":\"west\"}"), {}, false},
					{TEXT("empty string matching"), TEXT("{\"region\":\"\"}"), {{TEXT("Mcp-Param-Region"), TEXT("")}}, true},
					{TEXT("empty string missing"), TEXT("{\"region\":\"\"}"), {}, false},
					{TEXT("encoded unicode matching"), TEXT("{\"region\":\"\\u00e9\"}"), {{TEXT("Mcp-Param-Region"), TEXT("=?base64?w6k=?=")}}, true},
					{TEXT("encoded unicode missing"), TEXT("{\"region\":\"\\u00e9\"}"), {}, false},
					{TEXT("encoded whitespace matching"), TEXT("{\"region\":\" padded \"}"), {{TEXT("Mcp-Param-Region"), TEXT("=?base64?IHBhZGRlZCA=?=")}}, true},
					{TEXT("encoded whitespace missing"), TEXT("{\"region\":\" padded \"}"), {}, false},
					{TEXT("encoded newline matching"), TEXT("{\"region\":\"line1\\nline2\"}"), {{TEXT("Mcp-Param-Region"), TEXT("=?base64?bGluZTEKbGluZTI=?=")}}, true},
					{TEXT("encoded newline missing"), TEXT("{\"region\":\"line1\\nline2\"}"), {}, false},
					{TEXT("encoded sentinel matching"), TEXT("{\"region\":\"=?base64?literal?=\"}"), {{TEXT("Mcp-Param-Region"), TEXT("=?base64?PT9iYXNlNjQ/bGl0ZXJhbD89?=")}}, true},
					{TEXT("encoded sentinel missing"), TEXT("{\"region\":\"=?base64?literal?=\"}"), {}, false},
					{TEXT("plain comma matching"), TEXT("{\"region\":\"west,east\"}"), {{TEXT("Mcp-Param-Region"), TEXT("west,east")}}, true},
					{TEXT("plain comma missing"), TEXT("{\"region\":\"west,east\"}"), {}, false},
					{TEXT("encoded comma matching"), TEXT("{\"region\":\"west,east\"}"), {{TEXT("Mcp-Param-Region"), TEXT("=?base64?d2VzdCxlYXN0?=")}}, true},
					{TEXT("encoded comma missing"), TEXT("{\"region\":\"west,east\"}"), {}, false},
					{TEXT("wrong string"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("east")}}, false},
					{TEXT("wrong case"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("WEST")}}, false},
					{TEXT("invalid base64"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("=?base64?!!!!?=")}}, false},
					{TEXT("invalid UTF8"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("=?base64?/w==?=")}}, false},
					{TEXT("encoded mismatch"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("=?base64?ZWFzdA==?=")}}, false},
					{TEXT("leading comma"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT(",west")}}, false},
					{TEXT("trailing comma"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("west,")}}, false},
					{TEXT("case insensitive header name"), TEXT("{\"region\":\"west\"}"), {{TEXT("mCp-pArAm-rEgIoN"), TEXT("west")}}, true},
					{TEXT("duplicate matching header"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("west")}, {TEXT("Mcp-Param-Region"), TEXT("west")}}, false},
					{TEXT("empty then valid header"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("")}, {TEXT("Mcp-Param-Region"), TEXT("west")}}, false},
					{TEXT("boolean False matching"), TEXT("{\"flag\":false}"), {{TEXT("Mcp-Param-Flag"), TEXT("false")}}, true},
					{TEXT("boolean False missing"), TEXT("{\"flag\":false}"), {}, false},
					{TEXT("boolean False mismatch"), TEXT("{\"flag\":false}"), {{TEXT("Mcp-Param-Flag"), TEXT("true")}}, false},
					{TEXT("boolean True matching"), TEXT("{\"flag\":true}"), {{TEXT("Mcp-Param-Flag"), TEXT("true")}}, true},
					{TEXT("boolean True missing"), TEXT("{\"flag\":true}"), {}, false},
					{TEXT("boolean True mismatch"), TEXT("{\"flag\":true}"), {{TEXT("Mcp-Param-Flag"), TEXT("false")}}, false},
					{TEXT("integer 0 matching"), TEXT("{\"count\":0}"), {{TEXT("Mcp-Param-Count"), TEXT("0")}}, true},
					{TEXT("integer 0 missing"), TEXT("{\"count\":0}"), {}, false},
					{TEXT("integer 0 mismatch"), TEXT("{\"count\":0}"), {{TEXT("Mcp-Param-Count"), TEXT("1")}}, false},
					{TEXT("integer -7 matching"), TEXT("{\"count\":-7}"), {{TEXT("Mcp-Param-Count"), TEXT("-7")}}, true},
					{TEXT("integer -7 missing"), TEXT("{\"count\":-7}"), {}, false},
					{TEXT("integer -7 mismatch"), TEXT("{\"count\":-7}"), {{TEXT("Mcp-Param-Count"), TEXT("1")}}, false},
					{TEXT("integer 9007199254740991 matching"), TEXT("{\"count\":9007199254740991}"), {{TEXT("Mcp-Param-Count"), TEXT("9007199254740991")}}, true},
					{TEXT("integer 9007199254740991 missing"), TEXT("{\"count\":9007199254740991}"), {}, false},
					{TEXT("integer 9007199254740991 mismatch"), TEXT("{\"count\":9007199254740991}"), {{TEXT("Mcp-Param-Count"), TEXT("1")}}, false},
					{TEXT("integer -9007199254740991 matching"), TEXT("{\"count\":-9007199254740991}"), {{TEXT("Mcp-Param-Count"), TEXT("-9007199254740991")}}, true},
					{TEXT("integer above safe range"), TEXT("{\"count\":9007199254740992}"), {{TEXT("Mcp-Param-Count"), TEXT("9007199254740992")}}, false},
					{TEXT("integer below safe range"), TEXT("{\"count\":-9007199254740992}"), {{TEXT("Mcp-Param-Count"), TEXT("-9007199254740992")}}, false},
					{TEXT("integer above exact double range mismatch"), TEXT("{\"count\":9007199254740993}"), {{TEXT("Mcp-Param-Count"), TEXT("9007199254740992")}}, false},
					{TEXT("integer numeric comparison"), TEXT("{\"count\":42}"), {{TEXT("Mcp-Param-Count"), TEXT("42.0")}}, true},
					{TEXT("nested exact path matching"), TEXT("{\"nested\":{\"value/with~symbols\":\"west\"}}"), {{TEXT("Mcp-Param-Nested"), TEXT("west")}}, true},
					{TEXT("nested exact path missing"), TEXT("{\"nested\":{\"value/with~symbols\":\"west\"}}"), {}, false},
					{TEXT("nested exact path mismatch"), TEXT("{\"nested\":{\"value/with~symbols\":\"west\"}}"), {{TEXT("Mcp-Param-Nested"), TEXT("east")}}, false},
					{TEXT("empty nested object"), TEXT("{\"nested\":{}}"), {}, true},
					{TEXT("unknown parameter header"), TEXT("{}"), {{TEXT("Mcp-Param-Unknown"), TEXT("ignored")}}, true},
					{TEXT("non-string annotation rejects July calls"), TEXT("{\"region\":\"west\"}"), {}, false, TEXT("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":1}}}")},
					{TEXT("empty annotation rejects July calls"), TEXT("{\"region\":\"west\"}"), {}, false, TEXT("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"\"}}}")},
					{TEXT("invalid token annotation rejects July calls"), TEXT("{\"region\":\"west\"}"), {}, false, TEXT("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Bad Header\"}}}")},
					{TEXT("duplicate annotation rejects July calls"), TEXT("{\"region\":\"west\",\"flag\":true}"), {}, false, TEXT("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Shared\"},\"flag\":{\"type\":\"boolean\",\"x-mcp-header\":\"shared\"}}}")},
					{TEXT("nonprimitive annotation rejects July calls"), TEXT("{\"nested\":{}}"), {}, false, TEXT("{\"type\":\"object\",\"properties\":{\"nested\":{\"type\":\"object\",\"x-mcp-header\":\"NestedObject\"}}}")},
					{TEXT("unreachable annotation rejects July calls"), TEXT("{}"), {}, false, TEXT("{\"type\":\"object\",\"oneOf\":[{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"}}}]}")},
					{TEXT("mixed-case string annotation rejects July calls"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("west")}}, false, TEXT("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"String\",\"x-mcp-header\":\"Region\"}}}")},
					{TEXT("uppercase integer annotation rejects July calls"), TEXT("{\"count\":42}"), {{TEXT("Mcp-Param-Count"), TEXT("42")}}, false, TEXT("{\"type\":\"object\",\"properties\":{\"count\":{\"type\":\"INTEGER\",\"x-mcp-header\":\"Count\"}}}")},
					{TEXT("mixed-case boolean annotation rejects July calls"), TEXT("{\"flag\":true}"), {{TEXT("Mcp-Param-Flag"), TEXT("true")}}, false, TEXT("{\"type\":\"object\",\"properties\":{\"flag\":{\"type\":\"Boolean\",\"x-mcp-header\":\"Flag\"}}}")},
					{TEXT("wrong type annotation rejects July calls"), TEXT("{\"region\":\"west\"}"), {}, false, TEXT("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"number\",\"x-mcp-header\":\"Region\"}}}")},
					{TEXT("mixed malformed annotation with missing header"), TEXT("{\"region\":\"west\"}"), {}, false, TEXT("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"},\"broken\":{\"type\":\"string\",\"x-mcp-header\":7}}}")},
					{TEXT("mixed malformed annotation with mismatched header"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("east")}}, false, TEXT("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"},\"broken\":{\"type\":\"string\",\"x-mcp-header\":7}}}")},
					{TEXT("mixed malformed annotation with matching header"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("west")}}, false, TEXT("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"},\"broken\":{\"type\":\"string\",\"x-mcp-header\":7}}}")},
					{TEXT("mixed duplicate annotation with missing header"), TEXT("{\"region\":\"west\"}"), {}, false, TEXT("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"},\"first\":{\"type\":\"string\",\"x-mcp-header\":\"Shared\"},\"second\":{\"type\":\"string\",\"x-mcp-header\":\"shared\"}}}")},
					{TEXT("mixed duplicate annotation with mismatched header"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("east")}}, false, TEXT("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"},\"first\":{\"type\":\"string\",\"x-mcp-header\":\"Shared\"},\"second\":{\"type\":\"string\",\"x-mcp-header\":\"shared\"}}}")},
					{TEXT("mixed duplicate annotation with matching header"), TEXT("{\"region\":\"west\"}"), {{TEXT("Mcp-Param-Region"), TEXT("west")}}, false, TEXT("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"},\"first\":{\"type\":\"string\",\"x-mcp-header\":\"Shared\"},\"second\":{\"type\":\"string\",\"x-mcp-header\":\"shared\"}}}")},
					{TEXT("encoded integer numeric comparison"), TEXT("{\"count\":42}"), {{TEXT("Mcp-Param-Count"), TEXT("=?base64?NDIuMA==?=")}}, true},
					{TEXT("integer exponent comparison"), TEXT("{\"count\":42}"), {{TEXT("Mcp-Param-Count"), TEXT("4.2e1")}}, true},
					{TEXT("integer rounded fraction mismatch"), TEXT("{\"count\":9007199254740991}"), {{TEXT("Mcp-Param-Count"), TEXT("9007199254740991.1")}}, false},
					{TEXT("integer tiny fraction mismatch"), TEXT("{\"count\":0}"), {{TEXT("Mcp-Param-Count"), TEXT("1e-999")}}, false},
					{TEXT("integer trailing text"), TEXT("{\"count\":42}"), {{TEXT("Mcp-Param-Count"), TEXT("42garbage")}}, false},
					{TEXT("integer trailing comma"), TEXT("{\"count\":42}"), {{TEXT("Mcp-Param-Count"), TEXT("42,")}}, false},
					{TEXT("integer negative zero"), TEXT("{\"count\":0}"), {{TEXT("Mcp-Param-Count"), TEXT("-0.0")}}, true},
					{TEXT("integer empty header"), TEXT("{\"count\":0}"), {{TEXT("Mcp-Param-Count"), TEXT("")}}, false},
					{TEXT("encoded embedded null matches"), TEXT("{\"region\":\"a\\u0000b\"}"), {{TEXT("Mcp-Param-Region"), TEXT("=?base64?YQBi?=")}}, true},
					{TEXT("encoded embedded null mismatch"), TEXT("{\"region\":\"a\\u0000b\"}"), {{TEXT("Mcp-Param-Region"), TEXT("=?base64?YQBj?=")}}, false},
				};
				for (const FHeaderCase& Case : Cases)
				{
					It(Case.Name, [this, Version, Case, DefaultSchema]()
					{
						const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
						Tool->Name = TEXT("parameter_header_probe");
						if (!TestTrue("The annotated schema parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString(Case.Schema ? Case.Schema : DefaultSchema)), Tool->InputSchema))) { return; }
						TSharedPtr<FJsonObject> Arguments;
						if (!TestTrue("The arguments parse", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString(Case.Arguments)), Arguments, FJsonSerializer::EFlags::StoreNumbersAsStrings))) { return; }
						FString OriginalSchema;
						TestTrue("The schema serializes", FJsonSerializer::Serialize(Tool->InputSchema.ToSharedRef(), TJsonWriterFactory<>::Create(&OriginalSchema)));
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						if (!TestTrue("The annotated producer registers", Module.AddTool(Tool))) { return; }
						ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
						FModelContextProtocolServer Server;
						const TSharedPtr<FModelContextProtocolSession> Session = Version == EProtocolVersion::Version2026_07_28 ? TSharedPtr<FModelContextProtocolSession>() : FServerAccessor::AddInitializedSession(Server, TEXT("parameter-header-session"), Version);
						FHttpServerRequest Request;
						for (const TPair<FString, FString>& Header : Case.Headers) { Request.Headers.FindOrAdd(Header.Key).Add(Header.Value); }
						TUniquePtr<FHttpServerResponse> Response;
						int32 CompletionCount = 0;
						TestTrue("The selected tool call is handled", FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueString>(TEXT("parameter-header")), Tool->Name, Request, Arguments, [&Response, &CompletionCount](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); ++CompletionCount; }));
						TestEqual("The call completes once", CompletionCount, 1);
						const bool bAccepted = Case.bAccepted || Version != EProtocolVersion::Version2026_07_28;
						TestEqual("Only accepted requests start asynchronous execution", Tool->bRunAsyncCalled, bAccepted);
						TestEqual("Only accepted requests execute the producer", Tool->bRunCalled, bAccepted);
						if (!TestTrue("The call returns a response", Response.IsValid())) { return; }
						TestEqual("Header validation determines response status", Response->Code, bAccepted ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::BadRequest);
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
						if (!Envelope.IsValid()) { return; }
						TestEqual("The request ID is preserved", Envelope->GetStringField(TEXT("id")), FString(TEXT("parameter-header")));
						if (bAccepted)
						{
							TestTrue("Accepted requests return a result", Envelope->HasTypedField<EJson::Object>(TEXT("result")));
							TestFalse("Accepted requests have no protocol error", Envelope->HasField(TEXT("error")));
						}
						else
						{
							TestFalse("Rejected requests have no result", Envelope->HasField(TEXT("result")));
							const TSharedPtr<FJsonObject>* Error = nullptr;
							if (TestTrue("Rejected requests return an error", Envelope->TryGetObjectField(TEXT("error"), Error))) { TestEqual("The error is HeaderMismatch", (*Error)->GetNumberField(TEXT("code")), -32020.0); }
						}
						FString CurrentSchema;
						TestTrue("The schema still serializes", FJsonSerializer::Serialize(Tool->InputSchema.ToSharedRef(), TJsonWriterFactory<>::Create(&CurrentSchema)));
						TestEqual("Header validation preserves the producer schema", CurrentSchema, OriginalSchema);
					});
				}
			});

			It("ToolOutputSchema", [this, Version]()
			{
				struct FSchemaCase
				{
					const TCHAR* Name;
					const TCHAR* Json;
					bool bPublishedInLegacy;
				};
				const FSchemaCase Cases[] = {
					{TEXT("omitted output schema"), nullptr, true},
					{TEXT("unconstrained schema"), TEXT("{}"), false},
					{TEXT("object root"), TEXT("{\"type\":\"object\"}"), true},
					{TEXT("object with properties"), TEXT("{\"type\":\"object\",\"properties\":{\"value\":{\"type\":\"string\"}}}"), true},
					{TEXT("string root"), TEXT("{\"type\":\"string\"}"), false},
					{TEXT("number root"), TEXT("{\"type\":\"number\"}"), false},
					{TEXT("array root"), TEXT("{\"type\":\"array\",\"items\":{\"type\":\"string\"}}"), false},
					{TEXT("null root"), TEXT("{\"type\":\"null\"}"), false},
					{TEXT("object union root"), TEXT("{\"type\":[\"object\",\"null\"]}"), false},
					{TEXT("composed object root"), TEXT("{\"allOf\":[{\"type\":\"object\"}]}"), false},
				};
				for (const FSchemaCase& Case : Cases)
				{
					Tests::RunTestCase(*this, Case.Name, [this, Version, Case]()
					{
						const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
						Tool->Name = TEXT("tool_output_schema_probe");
						const bool bPublished = Case.bPublishedInLegacy || (Version != EProtocolVersion::Version2025_06_18 && Version != EProtocolVersion::Version2025_11_25);
						if (Case.Json && !TestTrue("The schema fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString(Case.Json)), Tool->OutputSchema))) { return; }
						FString OriginalSchema;
						if (Tool->OutputSchema.IsValid()) { TestTrue("The original schema serializes", FJsonSerializer::Serialize(Tool->OutputSchema.ToSharedRef(), TJsonWriterFactory<>::Create(&OriginalSchema))); }
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						if (!TestTrue("The schema producer registers", Module.AddTool(Tool))) { return; }
						const int32 SavedPageSize = PaginationPageSize;
						PaginationPageSize = 0;
						ON_SCOPE_EXIT { PaginationPageSize = SavedPageSize; Module.RemoveTool(Tool); };
						FModelContextProtocolServer Server;
						FHttpServerRequest Request;
						TOptional<EProtocolVersion> SelectedVersion;
						if (Version == EProtocolVersion::Version2026_07_28)
						{
							SelectedVersion = Version;
						}
						else
						{
							const FString SessionId = TEXT("tool-output-schema-session");
							FServerAccessor::AddInitializedSession(Server, SessionId, Version);
							Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
						}
						TUniquePtr<FHttpServerResponse> Response;
						int32 CompletionCount = 0;
						TestTrue("The tool list is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("tool-output-schema")), TEXT("tools/list"), MakeShared<FJsonObject>(), SelectedVersion, [&Response, &CompletionCount](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); ++CompletionCount; }));
						TestEqual("The tool list completes once", CompletionCount, 1);
						if (!TestTrue("The tool list has a response", Response.IsValid())) { return; }
						TestEqual("The tool list remains available", Response->Code, EHttpServerResponseCodes::Ok);
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
						if (!Envelope.IsValid()) { return; }
						TestEqual("The tool list preserves the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("tool-output-schema")));
						const TSharedPtr<FJsonObject>* Result = nullptr;
						if (!TestTrue("The tool list produces a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
						const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
						if (!TestTrue("The result contains tools", (*Result)->TryGetArrayField(TEXT("tools"), Tools))) { return; }
						int32 MatchingTools = 0;
						for (const TSharedPtr<FJsonValue>& PublishedTool : *Tools)
						{
							const TSharedPtr<FJsonObject>& Descriptor = PublishedTool->AsObject();
							if (Descriptor->GetStringField(TEXT("name")) != Tool->Name) { continue; }
							++MatchingTools;
							const TSharedPtr<FJsonObject>* Schema = nullptr;
							if (bPublished && Tool->OutputSchema.IsValid())
							{
								if (TestTrue("The published tool has its output schema", Descriptor->TryGetObjectField(TEXT("outputSchema"), Schema)))
								{
									TestTrue("Publication preserves the producer schema", FJsonValue::CompareEqual(*MakeShared<FJsonValueObject>(*Schema), *MakeShared<FJsonValueObject>(Tool->OutputSchema)));
								}
							}
							else
							{
								TestFalse("An incompatible or omitted output schema stays absent", Descriptor->HasField(TEXT("outputSchema")));
							}
						}
						TestEqual("The producer appears once", MatchingTools, 1);
						FString CurrentSchema;
						if (Tool->OutputSchema.IsValid()) { TestTrue("The retained schema serializes", FJsonSerializer::Serialize(Tool->OutputSchema.ToSharedRef(), TJsonWriterFactory<>::Create(&CurrentSchema))); }
						TestEqual("Validation does not change the producer schema", CurrentSchema, OriginalSchema);
						TestFalse("Discovery does not execute the producer", Tool->bRunAsyncCalled);
					});
				}
			});

			for (const FString Field : {TEXT("properties"), TEXT("property value"), TEXT("required"), TEXT("required value"), TEXT("$schema"), TEXT("output $schema"), TEXT("cyclic input"), TEXT("null input value"), TEXT("shared input expansion"), TEXT("valid shared input"), TEXT("raw invalid number"), TEXT("raw boolean number"), TEXT("raw object number"), TEXT("raw leading zero number"), TEXT("raw valid exponent number"), TEXT("infinite number"), TEXT("unpaired string"), TEXT("unpaired key"), TEXT("paired string"), TEXT("title"), TEXT("readOnlyHint"), TEXT("destructiveHint"), TEXT("idempotentHint"), TEXT("openWorldHint")})
			{
				It(FString::Printf(TEXT("filters invalid tool descriptor field %s"), *Field), [this, Version, Field]()
				{
					struct FDescriptorTool : FMockModelContextProtocolTool
					{
						TSharedPtr<FJsonObject> Annotations;
						virtual TSharedPtr<FJsonObject> GetAnnotations() const override { return Annotations; }
					};
					const TSharedRef<FDescriptorTool> Tool = MakeShared<FDescriptorTool>();
					Tool->Name = TEXT("invalid_descriptor_field_probe");
					Tool->InputSchema = MakeShared<FJsonObject>();
					Tool->InputSchema->SetStringField(TEXT("type"), TEXT("object"));
					bool bInvalid = true;
					if (Field == TEXT("properties")) { Tool->InputSchema->SetBoolField(TEXT("properties"), false); bInvalid = Version != EProtocolVersion::Version2026_07_28; }
					else if (Field == TEXT("property value"))
					{
						const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
						Properties->SetBoolField(TEXT("value"), false);
						Tool->InputSchema->SetObjectField(TEXT("properties"), Properties);
						bInvalid = Version != EProtocolVersion::Version2026_07_28;
					}
					else if (Field == TEXT("required")) { Tool->InputSchema->SetBoolField(TEXT("required"), false); bInvalid = Version != EProtocolVersion::Version2026_07_28; }
					else if (Field == TEXT("required value")) { Tool->InputSchema->SetArrayField(TEXT("required"), {MakeShared<FJsonValueBoolean>(false)}); bInvalid = Version != EProtocolVersion::Version2026_07_28; }
					else if (Field == TEXT("$schema")) { Tool->InputSchema->SetBoolField(TEXT("$schema"), false); bInvalid = Version == EProtocolVersion::Version2025_11_25 || Version == EProtocolVersion::Version2026_07_28; }
					else if (Field == TEXT("output $schema"))
					{
						Tool->OutputSchema = MakeShared<FJsonObject>();
						Tool->OutputSchema->SetStringField(TEXT("type"), TEXT("object"));
						Tool->OutputSchema->SetBoolField(TEXT("$schema"), false);
						bInvalid = Version == EProtocolVersion::Version2025_11_25 || Version == EProtocolVersion::Version2026_07_28;
					}
					else if (Field.StartsWith(TEXT("raw ")))
					{
						const FString Token = Field == TEXT("raw invalid number") ? TEXT("NaN") : Field == TEXT("raw boolean number") ? TEXT("true") : Field == TEXT("raw object number") ? TEXT("{}") : Field == TEXT("raw leading zero number") ? TEXT("01") : TEXT("1e9999");
						Tool->InputSchema->SetField(TEXT("default"), MakeShared<FJsonValueNumberString>(Token));
						bInvalid = Field != TEXT("raw valid exponent number");
					}
					else if (Field == TEXT("infinite number")) { Tool->InputSchema->SetNumberField(TEXT("default"), std::numeric_limits<double>::infinity()); }
					else if (Field == TEXT("unpaired string") || Field == TEXT("unpaired key") || Field == TEXT("paired string"))
					{
						FString Text;
						if constexpr (sizeof(TCHAR) == 2)
						{
							Text.AppendChar(static_cast<TCHAR>(0xD83D));
							if (Field == TEXT("paired string")) { Text.AppendChar(static_cast<TCHAR>(0xDE00)); }
						}
						else { Text.AppendChar(static_cast<TCHAR>(Field == TEXT("paired string") ? 0x1F600 : 0xD83D)); }
						if (Field == TEXT("unpaired key")) { Tool->InputSchema->SetBoolField(Text, true); }
						else { Tool->InputSchema->SetStringField(TEXT("description"), Text); }
						bInvalid = Field != TEXT("paired string");
					}
					else if (Field == TEXT("cyclic input")) { Tool->InputSchema->SetObjectField(TEXT("items"), Tool->InputSchema); }
					else if (Field == TEXT("null input value")) { Tool->InputSchema->SetField(TEXT("items"), nullptr); }
					else if (Field == TEXT("shared input expansion") || Field == TEXT("valid shared input"))
					{
						TSharedPtr<FJsonObject> SharedSchema = MakeShared<FJsonObject>();
						const int32 Depth = Field == TEXT("shared input expansion") ? 20 : 3;
						for (int32 Index = 0; Index < Depth; ++Index)
						{
							const TSharedPtr<FJsonObject> Parent = MakeShared<FJsonObject>();
							Parent->SetObjectField(TEXT("left"), SharedSchema);
							Parent->SetObjectField(TEXT("right"), SharedSchema);
							SharedSchema = Parent;
						}
						Tool->InputSchema->SetObjectField(TEXT("items"), SharedSchema);
						bInvalid = Field == TEXT("shared input expansion");
					}
					else
					{
						Tool->Annotations = MakeShared<FJsonObject>();
						if (Field == TEXT("title")) { Tool->Annotations->SetBoolField(Field, false); }
						else { Tool->Annotations->SetStringField(Field, TEXT("false")); }
						bInvalid = Version != EProtocolVersion::Version2024_11_05;
					}
					ON_SCOPE_EXIT { if (Field == TEXT("cyclic input")) { Tool->InputSchema->RemoveField(TEXT("items")); } };
					IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
					if (!TestTrue(TEXT("descriptor producer registers"), Module.AddTool(Tool))) { return; }
					ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
					const TSharedRef<FMockModelContextProtocolTool> Neighbor = MakeShared<FMockModelContextProtocolTool>();
					Neighbor->Name = TEXT("valid_descriptor_neighbor_probe");
					if (!TestTrue(TEXT("valid neighbor registers"), Module.AddTool(Neighbor))) { return; }
					ON_SCOPE_EXIT { Module.RemoveTool(Neighbor); };
					TGuardValue<int32> PageSize(PaginationPageSize, 0);
					FModelContextProtocolServer Server;
					FHttpServerRequest Request;
					TOptional<EProtocolVersion> SelectedVersion;
					if (Version == EProtocolVersion::Version2026_07_28) { SelectedVersion = Version; }
					else
					{
						const FString SessionId = TEXT("descriptor-field-session");
						FServerAccessor::AddInitializedSession(Server, SessionId, Version);
						Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
					}
					if (bInvalid) { AddExpectedError(TEXT("Omitting MCP tool"), EAutomationExpectedErrorFlags::Contains, 1); }
					TUniquePtr<FHttpServerResponse> Response;
					TestTrue(TEXT("descriptor list completes"), FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("descriptor-fields")), TEXT("tools/list"), MakeShared<FJsonObject>(), SelectedVersion, [&Response](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); }));
					if (!TestTrue(TEXT("descriptor list returns a response"), Response.IsValid())) { return; }
					TestEqual(TEXT("invalid producer does not reject the page"), Response->Code, EHttpServerResponseCodes::Ok);
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					const TSharedPtr<FJsonObject>* Result = nullptr;
					if (!Envelope.IsValid() || !TestTrue(TEXT("descriptor list has a result"), Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
					const bool bListed = (*Result)->GetArrayField(TEXT("tools")).ContainsByPredicate([&Tool](const TSharedPtr<FJsonValue>& Value) { return Value->AsObject()->GetStringField(TEXT("name")) == Tool->Name; });
					TestEqual(TEXT("version rules determine producer visibility"), bListed, !bInvalid);
					TestTrue(TEXT("invalid producer preserves the valid neighbor"), (*Result)->GetArrayField(TEXT("tools")).ContainsByPredicate([&Neighbor](const TSharedPtr<FJsonValue>& Value) { return Value->AsObject()->GetStringField(TEXT("name")) == Neighbor->Name; }));
					if (Field == TEXT("cyclic input") || Field == TEXT("null input value") || Field == TEXT("shared input expansion") || Field == TEXT("valid shared input"))
					{
						TestTrue(TEXT("descriptor checking preserves the producer graph"), Tool->InputSchema->Values.Contains(TEXT("items")));
					}
				});
			}

			Describe("ToolInputSchema", [this, Version]()
			{
				struct FSchemaCase
				{
					const TCHAR* Name;
					const TCHAR* Json;
					bool bValid;
					bool bUseDefault = false;
				};
				const FSchemaCase Cases[] = {
					{TEXT("ordinary mock default"), nullptr, true, true},
					{TEXT("missing schema"), nullptr, false},
					{TEXT("missing root type"), TEXT("{}"), false},
					{TEXT("null root type"), TEXT("{\"type\":null}"), false},
					{TEXT("boolean root type"), TEXT("{\"type\":false}"), false},
					{TEXT("numeric root type"), TEXT("{\"type\":0}"), false},
					{TEXT("object root type"), TEXT("{\"type\":{}}"), false},
					{TEXT("empty array root type"), TEXT("{\"type\":[]}"), false},
					{TEXT("single object union root type"), TEXT("{\"type\":[\"object\"]}"), false},
					{TEXT("array root type"), TEXT("{\"type\":\"array\"}"), false},
					{TEXT("wrong case root type"), TEXT("{\"type\":\"Object\"}"), false},
					{TEXT("object root type string"), TEXT("{\"type\":\"object\"}"), true},
					{TEXT("object with properties"), TEXT("{\"type\":\"object\",\"properties\":{\"value\":{\"type\":\"string\"}},\"required\":[]}"), true},
				};
				for (const FSchemaCase& Case : Cases)
				{
					It(Case.Name, [this, Version, Case]()
					{
						const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
						Tool->Name = TEXT("tool_input_schema_probe");
						if (!Case.bUseDefault)
						{
							Tool->InputSchema.Reset();
							if (Case.Json && !TestTrue("The schema fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString(Case.Json)), Tool->InputSchema))) { return; }
						}
						FString OriginalSchema;
						if (Tool->InputSchema.IsValid()) { TestTrue("The original schema serializes", FJsonSerializer::Serialize(Tool->InputSchema.ToSharedRef(), TJsonWriterFactory<>::Create(&OriginalSchema))); }
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						if (!TestTrue("The schema producer registers", Module.AddTool(Tool))) { return; }
						const int32 SavedPageSize = PaginationPageSize;
						PaginationPageSize = 0;
						ON_SCOPE_EXIT { PaginationPageSize = SavedPageSize; Module.RemoveTool(Tool); };
						FModelContextProtocolServer Server;
						FHttpServerRequest Request;
						TOptional<EProtocolVersion> SelectedVersion;
						if (Version == EProtocolVersion::Version2026_07_28)
						{
							SelectedVersion = Version;
						}
						else
						{
							const FString SessionId = TEXT("tool-input-schema-session");
							FServerAccessor::AddInitializedSession(Server, SessionId, Version);
							Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
						}
						TUniquePtr<FHttpServerResponse> Response;
						int32 CompletionCount = 0;
						if (!Case.bValid) { AddExpectedError(TEXT("Omitting MCP tool"), EAutomationExpectedErrorFlags::Contains, 1); }
						TestTrue("The tool list is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("tool-input-schema")), TEXT("tools/list"), MakeShared<FJsonObject>(), SelectedVersion, [&Response, &CompletionCount](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); ++CompletionCount; }));
						TestEqual("The tool list completes once", CompletionCount, 1);
						if (!TestTrue("The tool list has a response", Response.IsValid())) { return; }
						TestEqual("The schema contract determines response status", Response->Code, EHttpServerResponseCodes::Ok);
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
						if (!Envelope.IsValid()) { return; }
						TestEqual("The tool list preserves the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("tool-input-schema")));
						if (Case.bValid)
						{
							const TSharedPtr<FJsonObject>* Result = nullptr;
							if (!TestTrue("Valid declarations produce a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
							const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
							if (!TestTrue("The result contains tools", (*Result)->TryGetArrayField(TEXT("tools"), Tools))) { return; }
							int32 MatchingTools = 0;
							for (const TSharedPtr<FJsonValue>& PublishedTool : *Tools)
							{
								const TSharedPtr<FJsonObject>& Descriptor = PublishedTool->AsObject();
								if (Descriptor->GetStringField(TEXT("name")) != Tool->Name) { continue; }
								++MatchingTools;
								const TSharedPtr<FJsonObject>* Schema = nullptr;
								if (TestTrue("The published tool has its required input schema", Descriptor->TryGetObjectField(TEXT("inputSchema"), Schema)))
								{
									TestTrue("Publication preserves the producer schema", FJsonValue::CompareEqual(*MakeShared<FJsonValueObject>(*Schema), *MakeShared<FJsonValueObject>(Tool->InputSchema)));
								}
							}
							TestEqual("The producer appears once", MatchingTools, 1);
						}
						else
						{
							TestFalse("An invalid declaration does not reject valid tools", Envelope->HasField(TEXT("error")));
							const TSharedPtr<FJsonObject>* Result = nullptr;
							if (!TestTrue("Filtered declarations produce a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
							TestFalse("The invalid tool is absent", (*Result)->GetArrayField(TEXT("tools")).ContainsByPredicate([&Tool](const TSharedPtr<FJsonValue>& Value) { return Value->AsObject()->GetStringField(TEXT("name")) == Tool->Name; }));
						}
						FString CurrentSchema;
						if (Tool->InputSchema.IsValid()) { TestTrue("The retained schema serializes", FJsonSerializer::Serialize(Tool->InputSchema.ToSharedRef(), TJsonWriterFactory<>::Create(&CurrentSchema))); }
						TestEqual("Validation does not change the producer schema", CurrentSchema, OriginalSchema);
						TestFalse("Discovery does not execute the producer", Tool->bRunAsyncCalled);
					});
				}
			});

			It("PaginationContinuation", [this, Version]()
			{
				for (const FString Collection : {TEXT("tools"), TEXT("resources")})
				{
					Tests::RunTestCase(*this, FString::Printf(TEXT("continues %s with changed page sizes and repeated cursors"), *Collection), [this, Version, Collection]()
					{
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						const TSharedRef<FMockModelContextProtocolResourceProvider> Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
						TArray<TSharedRef<FMockModelContextProtocolTool>> AddedTools;
						const int32 SavedPageSize = PaginationPageSize;
						ON_SCOPE_EXIT { PaginationPageSize = SavedPageSize; for (const TSharedRef<FMockModelContextProtocolTool>& Tool : AddedTools) { Module.RemoveTool(Tool); } Module.RemoveResourceProvider(Provider); };
						for (int32 Index = 0; Index != 7; ++Index)
						{
							const FString Name = FString::Printf(TEXT("pagination_continuation_%d"), Index);
							if (Collection == TEXT("tools"))
							{
								const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
								Tool->Name = Name;
								if (!TestTrue("The distinct tool is registered", Module.AddTool(Tool))) { return; }
								AddedTools.Add(Tool);
							}
							else
							{
								Provider->AddTextResource(FString::Printf(TEXT("test://pagination-continuation/%d"), Index), Name, Name);
							}
						}
						if (Collection == TEXT("resources")) { Module.AddResourceProvider(Provider); }
						FModelContextProtocolServer Server;
						FHttpServerRequest Request;
						TOptional<EProtocolVersion> SelectedVersion;
						if (Version == EProtocolVersion::Version2026_07_28)
						{
							SelectedVersion = Version;
						}
						else
						{
							const FString SessionId = TEXT("pagination-continuation-session");
							FServerAccessor::AddInitializedSession(Server, SessionId, Version);
							Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
						}
						const auto CallPage = [this, &Server, &Request, SelectedVersion, Version, &Collection](const TOptional<FString>& Cursor)
						{
							const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
							if (Cursor.IsSet()) { Params->SetStringField(TEXT("cursor"), Cursor.GetValue()); }
							TUniquePtr<FHttpServerResponse> Response;
							int32 CompletionCount = 0;
							TestTrue("The list call is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("pagination-continuation")), Collection + TEXT("/list"), Params, SelectedVersion, [&Response, &CompletionCount](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); ++CompletionCount; }));
							TestEqual("The list completes once", CompletionCount, 1);
							if (!TestTrue("The list has a response", Response.IsValid())) { return TSharedPtr<FJsonObject>(); }
							TestEqual("The list succeeds", Response->Code, EHttpServerResponseCodes::Ok);
							const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
							if (!Envelope.IsValid()) { return TSharedPtr<FJsonObject>(); }
							TestEqual("The list retains the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("pagination-continuation")));
							const TSharedPtr<FJsonObject>* Result = nullptr;
							if (!TestTrue("The list has a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return TSharedPtr<FJsonObject>(); }
							if (Version == EProtocolVersion::Version2026_07_28)
							{
								TestEqual("The list keeps the current cache lifetime", (*Result)->GetNumberField(TEXT("ttlMs")), 0.0);
								TestEqual("The list keeps the current private cache scope", (*Result)->GetStringField(TEXT("cacheScope")), FString(TEXT("private")));
							}
							return *Result;
						};
						PaginationPageSize = 0;
						const TSharedPtr<FJsonObject> Baseline = CallPage({});
						if (!Baseline.IsValid()) { return; }
						const TArray<TSharedPtr<FJsonValue>>* ExpectedItems = nullptr;
						if (!TestTrue("The baseline contains the requested collection", Baseline->TryGetArrayField(Collection, ExpectedItems))) { return; }
						if (!TestTrue("The catalogue can fill all configured pages", ExpectedItems->Num() >= 7)) { return; }
						TestFalse("The unpaginated baseline has no continuation", Baseline->HasField(TEXT("nextCursor")));
						TOptional<FString> Cursor;
						int32 Offset = 0;
						for (const int32 PageSize : {1, 3, 2, MAX_int32})
						{
							PaginationPageSize = PageSize;
							const TSharedPtr<FJsonObject> Page = CallPage(Cursor);
							if (!Page.IsValid()) { return; }
							const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
							if (!TestTrue("The page contains the requested collection", Page->TryGetArrayField(Collection, Items))) { return; }
							const int32 ExpectedCount = FMath::Min(PageSize, ExpectedItems->Num() - Offset);
							if (!TestEqual("The page uses the current size without restarting", Items->Num(), ExpectedCount)) { return; }
							for (int32 Index = 0; Index != Items->Num(); ++Index)
							{
								TestTrue("Continuation preserves each descriptor without a skip or duplicate", FJsonValue::CompareEqual(*(*Items)[Index], *(*ExpectedItems)[Offset + Index]));
							}
							const TSharedPtr<FJsonObject> RepeatedPage = CallPage(Cursor);
							if (!RepeatedPage.IsValid()) { return; }
							TestTrue("A repeated cursor returns the same page for an unchanged catalogue", FJsonValue::CompareEqual(*MakeShared<FJsonValueObject>(Page), *MakeShared<FJsonValueObject>(RepeatedPage)));
							Offset += Items->Num();
							const bool bHasMore = Offset < ExpectedItems->Num();
							TestEqual("Only a nonterminal page supplies a cursor", Page->HasField(TEXT("nextCursor")), bHasMore);
							if (bHasMore)
							{
								FString NextCursor;
								if (!TestTrue("The continuation cursor is a string", Page->TryGetStringField(TEXT("nextCursor"), NextCursor))) { return; }
								Cursor = MoveTemp(NextCursor);
							}
							else
							{
								Cursor.Reset();
							}
						}
						TestEqual("Pagination consumes the complete unchanged catalogue", Offset, ExpectedItems->Num());
						TestFalse("The final page ends the continuation", Cursor.IsSet());
					});
				}
			});

			Describe("ResourceDescriptorFields", [this, Version]()
			{
				struct FResourceDescriptorCase
				{
					const TCHAR* Name;
					const TCHAR* Json;
					TArray<EProtocolVersion> ValidVersions;
				};
				const FResourceDescriptorCase Cases[] = {
					{TEXT("absent optional fields"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("empty name"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"\",\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("file URI"), TEXT("{\"uri\":\"file:///Project/Content/Test.verse\",\"name\":\"descriptor\"}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("URN"), TEXT("{\"uri\":\"urn:example:animal:ferret:nose\",\"name\":\"descriptor\"}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("uppercase scheme with query and fragment"), TEXT("{\"uri\":\"TEST://Example.COM/a%20b?x=1/2?3#part\",\"name\":\"descriptor\"}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("IPv6 authority"), TEXT("{\"uri\":\"test://[2001:db8::1]:8080/resource\",\"name\":\"descriptor\"}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("IPvFuture authority"), TEXT("{\"uri\":\"test://[v1.a:b]/resource\",\"name\":\"descriptor\"}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("missing URI scheme"), TEXT("{\"uri\":\"resource/path\",\"name\":\"descriptor\"}"), {}},
					{TEXT("space in URI"), TEXT("{\"uri\":\"test://resource/with space\",\"name\":\"descriptor\"}"), {}},
					{TEXT("invalid percent escape"), TEXT("{\"uri\":\"test://resource/%GG\",\"name\":\"descriptor\"}"), {}},
					{TEXT("unclosed IP literal"), TEXT("{\"uri\":\"test://[2001:db8::1/resource\",\"name\":\"descriptor\"}"), {}},
					{TEXT("escaped IPvFuture address"), TEXT("{\"uri\":\"test://[v1.a%20b]/resource\",\"name\":\"descriptor\"}"), {}},
					{TEXT("invalid authority port"), TEXT("{\"uri\":\"test://resource:port/path\",\"name\":\"descriptor\"}"), {}},
					{TEXT("repeated URI fragment"), TEXT("{\"uri\":\"test://resource/path#one#two\",\"name\":\"descriptor\"}"), {}},
					{TEXT("annotation null annotations"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":null,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation boolean annotations"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":false,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation number annotations"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":42,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation string annotations"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":\"invalid\",\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation array annotations"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":[],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation object annotations"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("annotation null audience"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":null},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation boolean audience"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":false},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation number audience"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":42},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation string audience"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":\"invalid\"},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation array audience"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("annotation object audience"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":{}},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation user"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[\"user\"]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("annotation assistant"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[\"assistant\"]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("annotation both roles"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[\"user\",\"assistant\"]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("annotation duplicate roles"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[\"user\",\"user\"]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("annotation unknown role"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[\"system\"]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation wrong case role"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[\"User\"]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation null role"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[null]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation boolean role"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[false]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation numeric role"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[42]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation object role"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[{}]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation array role"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[[]]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation invalid trailing role"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[\"user\",\"system\"]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation null priority"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"priority\":null},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation boolean priority"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"priority\":false},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation number priority"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"priority\":42},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation string priority"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"priority\":\"invalid\"},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation array priority"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"priority\":[]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation object priority"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"priority\":{}},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation zero priority"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"priority\":0},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("annotation one priority"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"priority\":1},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("annotation fraction priority"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"priority\":0.5},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("annotation negative priority"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"priority\":-0.1},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation above one priority"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"priority\":1.1},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("annotation null lastModified"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"lastModified\":null},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("annotation boolean lastModified"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"lastModified\":false},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("annotation number lastModified"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"lastModified\":42},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("annotation string lastModified"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"lastModified\":\"invalid\"},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("annotation array lastModified"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"lastModified\":[]},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("annotation object lastModified"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"lastModified\":{}},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("annotation ISO lastModified"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"lastModified\":\"2026-09-29T00:00:00Z\"},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("annotation empty lastModified structural control"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"lastModified\":\"\"},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("annotation unknown annotation property"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"custom\":{\"audience\":false,\"priority\":\"invalid\"}},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("annotation complete annotations"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"audience\":[\"user\",\"assistant\"],\"priority\":0.5,\"lastModified\":\"2026-09-29T00:00:00Z\"},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource above one annotations"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"annotations\":{\"priority\":2},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource null title"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"title\":null,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("resource boolean title"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"title\":false,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("resource number title"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"title\":42,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("resource string title"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"title\":\"invalid\",\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource array title"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"title\":[],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("resource object title"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"title\":{},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("resource empty title"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"title\":\"\",\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource null description"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"description\":null,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource boolean description"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"description\":false,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource number description"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"description\":42,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource string description"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"description\":\"invalid\",\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource array description"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"description\":[],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource object description"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"description\":{},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource empty description"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"description\":\"\",\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource null mimeType"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"mimeType\":null,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource boolean mimeType"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"mimeType\":false,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource number mimeType"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"mimeType\":42,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource string mimeType"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"mimeType\":\"invalid\",\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource array mimeType"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"mimeType\":[],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource object mimeType"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"mimeType\":{},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource empty mimeType"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"mimeType\":\"\",\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource null size"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"size\":null,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource boolean size"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"size\":false,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource number size"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"size\":42,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource string size"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"size\":\"invalid\",\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource array size"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"size\":[],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource object size"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"size\":{},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource zero size"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"size\":0,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource negative integer structural control size"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"size\":-1,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource fraction size"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"size\":0.5,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {}},
					{TEXT("resource integral decimal size"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"size\":1.0,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource large integer size"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"size\":9007199254740992,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource null icons"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":null,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource boolean icons"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":false,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource number icons"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":42,\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource string icons"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":\"invalid\",\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource array icons"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource object icons"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":{},\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource missing src"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[{}],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource numeric src"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[{\"src\":42}],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource malformed src"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[{\"src\":\"test://icon/%GG\"}],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource null item"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[null],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource array item"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[[]],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource complete icon"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[{\"src\":\"test://icon\",\"mimeType\":\"image/png\",\"sizes\":[\"16x16\",\"any\"],\"theme\":\"dark\"}],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource light icon"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[{\"src\":\"test://icon\",\"theme\":\"light\"}],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource numeric MIME"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[{\"src\":\"test://icon\",\"mimeType\":42}],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource string sizes"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[{\"src\":\"test://icon\",\"sizes\":\"16x16\"}],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource numeric size item"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[{\"src\":\"test://icon\",\"sizes\":[42]}],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource unknown theme"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[{\"src\":\"test://icon\",\"theme\":\"system\"}],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource numeric theme"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[{\"src\":\"test://icon\",\"theme\":42}],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18}},
					{TEXT("resource empty sizes"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[{\"src\":\"test://icon\",\"sizes\":[]}],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource additional icon fields"), TEXT("{\"uri\":\"test://resource-descriptor-fields\",\"name\":\"descriptor\",\"icons\":[{\"src\":\"test://icon\",\"custom\":{\"sizes\":false}}],\"custom\":{\"name\":false,\"icons\":42,\"annotations\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
				};
				for (const FResourceDescriptorCase& Case : Cases)
				{
					It(Case.Name, [this, Version, Case]()
					{
						const bool bValid = Case.ValidVersions.Contains(Version);
						TSharedPtr<FJsonObject> Input;
						if (!TestTrue("The descriptor fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString(Case.Json)), Input)) || !Input.IsValid()) { return; }
						const FString Uri = TEXT("test://resource-descriptor-fields");
						const TSharedRef<FMockModelContextProtocolResourceProvider> Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
						Provider->AddTextResource(Uri, TEXT("resource-value"), FString(TEXT("descriptor")));
						const TSharedRef<FJsonObject> Producer = Provider->Descriptors[0].GetJsonObject();
						Producer->Values = Input->Values;
						FString OriginalJson;
						if (!TestTrue("The descriptor serializes", FJsonSerializer::Serialize(Producer, TJsonWriterFactory<>::Create(&OriginalJson)))) { return; }
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						Module.AddResourceProvider(Provider);
						const int32 SavedPageSize = PaginationPageSize;
						PaginationPageSize = 0;
						ON_SCOPE_EXIT { PaginationPageSize = SavedPageSize; Module.RemoveResourceProvider(Provider); };
						FModelContextProtocolServer Server;
						FHttpServerRequest Request;
						TOptional<EProtocolVersion> SelectedVersion;
						if (Version == EProtocolVersion::Version2026_07_28)
						{
							SelectedVersion = Version;
						}
						else
						{
							const FString SessionId = TEXT("resource-descriptor-fields-session");
							FServerAccessor::AddInitializedSession(Server, SessionId, Version);
							Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
						}
						TUniquePtr<FHttpServerResponse> Response;
						int32 CompletionCount = 0;
						if (!bValid) { AddExpectedError(TEXT("Omitting an invalid MCP resource descriptor"), EAutomationExpectedErrorFlags::Contains, 1); }
						TestTrue("The descriptor list is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("resource-descriptor-fields")), TEXT("resources/list"), MakeShared<FJsonObject>(), SelectedVersion, [&Response, &CompletionCount](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); ++CompletionCount; }));
						TestTrue("The registered provider supplies descriptors", Provider->bListResourcesCalled);
						TestFalse("Listing does not read resource contents", Provider->bReadResourceCalled);
						TestEqual("The descriptor list completes once", CompletionCount, 1);
						FString CurrentJson;
						TestTrue("The descriptor still serializes", FJsonSerializer::Serialize(Producer, TJsonWriterFactory<>::Create(&CurrentJson)));
						TestEqual("The descriptor remains unchanged", CurrentJson, OriginalJson);
						if (!TestTrue("The descriptor list has a response", Response.IsValid())) { return; }
						TestEqual("Descriptor validity sets the HTTP status", Response->Code, EHttpServerResponseCodes::Ok);
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
						if (!Envelope.IsValid()) { return; }
						TestEqual("The descriptor response retains the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("resource-descriptor-fields")));
						TestEqual("The descriptor response retains JSON-RPC", Envelope->GetStringField(TEXT("jsonrpc")), FString(TEXT("2.0")));
						if (bValid)
						{
							TestFalse("Valid descriptors have no protocol error", Envelope->HasField(TEXT("error")));
							const TSharedPtr<FJsonObject>* Result = nullptr;
							if (!TestTrue("Valid descriptors have a result", Envelope->TryGetObjectField(TEXT("result"), Result)) || Result == nullptr || !Result->IsValid()) { return; }
							const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
							if (!TestTrue("The result has resource descriptors", (*Result)->TryGetArrayField(TEXT("resources"), Items)) || Items == nullptr) { return; }
							const FString ExpectedUri = Producer->GetStringField(TEXT("uri"));
							const TSharedPtr<FJsonValue>* Item = Items->FindByPredicate([&ExpectedUri](const TSharedPtr<FJsonValue>& Value) { return Value.IsValid() && Value->AsObject()->GetStringField(TEXT("uri")) == ExpectedUri; });
							TestNotNull("The result includes the registered descriptor", Item);
							if (Item == nullptr || !Item->IsValid()) { return; }
							TestTrue("All descriptor fields remain unchanged", FJsonValue::CompareEqual(FJsonValueObject(Producer), **Item));
							TestEqual("The descriptor result uses selected protocol fields", (*Result)->HasField(TEXT("resultType")), Version == EProtocolVersion::Version2026_07_28);
						}
						else
						{
							TestFalse("Invalid descriptors do not reject the list", Envelope->HasField(TEXT("error")));
							const TSharedPtr<FJsonObject>* Result = nullptr;
							if (!TestTrue("Filtered descriptors have a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
							TestTrue("The invalid producer descriptor is absent", (*Result)->GetArrayField(TEXT("resources")).ContainsByPredicate([&Producer](const TSharedPtr<FJsonValue>& Value) { return FJsonValue::CompareEqual(FJsonValueObject(Producer), *Value); }) == false);
						}
					});
				}
			});

			It("ResourceContentFields", [this, Version]()
			{
				struct FResourceContentCase
				{
					const TCHAR* Name;
					const TCHAR* Json;
					bool bValid;
				};
				const FResourceContentCase Cases[] = {
					{TEXT("text without name"), TEXT("{\"uri\":\"test://resource-content\",\"text\":\"resource-value\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), true},
					{TEXT("blob without name"), TEXT("{\"uri\":\"test://resource-content\",\"blob\":\"AA==\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), true},
					{TEXT("both content alternatives"), TEXT("{\"uri\":\"test://resource-content\",\"text\":\"resource-value\",\"blob\":\"AA==\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), true},
					{TEXT("text with unknown blob type"), TEXT("{\"uri\":\"test://resource-content\",\"text\":\"resource-value\",\"blob\":false,\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), true},
					{TEXT("blob with unknown text type"), TEXT("{\"uri\":\"test://resource-content\",\"blob\":\"AA==\",\"text\":[],\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), true},
					{TEXT("empty text"), TEXT("{\"uri\":\"test://resource-content\",\"text\":\"\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), true},
					{TEXT("empty blob"), TEXT("{\"uri\":\"test://resource-content\",\"blob\":\"\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), true},
					{TEXT("invalid blob encoding"), TEXT("{\"uri\":\"test://resource-content\",\"blob\":\"!!!!\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("noncanonical blob encoding"), TEXT("{\"uri\":\"test://resource-content\",\"blob\":\"AB==\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("unpadded blob encoding"), TEXT("{\"uri\":\"test://resource-content\",\"blob\":\"AA\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("empty MIME"), TEXT("{\"uri\":\"test://resource-content\",\"text\":\"resource-value\",\"mimeType\":\"\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), true},
					{TEXT("valid MIME"), TEXT("{\"uri\":\"test://resource-content\",\"text\":\"resource-value\",\"mimeType\":\"text/plain\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), true},
					{TEXT("missing URI"), TEXT("{\"text\":\"resource-value\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("missing content alternatives"), TEXT("{\"uri\":\"test://resource-content\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("null uri"), TEXT("{\"uri\":null,\"text\":\"resource-value\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("boolean uri"), TEXT("{\"uri\":false,\"text\":\"resource-value\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("number uri"), TEXT("{\"uri\":42,\"text\":\"resource-value\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("array uri"), TEXT("{\"uri\":[],\"text\":\"resource-value\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("object uri"), TEXT("{\"uri\":{},\"text\":\"resource-value\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("malformed uri"), TEXT("{\"uri\":\"test://resource/%GG\",\"text\":\"resource-value\",\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("null text"), TEXT("{\"uri\":\"test://resource-content\",\"text\":null,\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("boolean text"), TEXT("{\"uri\":\"test://resource-content\",\"text\":false,\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("number text"), TEXT("{\"uri\":\"test://resource-content\",\"text\":42,\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("array text"), TEXT("{\"uri\":\"test://resource-content\",\"text\":[],\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("object text"), TEXT("{\"uri\":\"test://resource-content\",\"text\":{},\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("null blob"), TEXT("{\"uri\":\"test://resource-content\",\"blob\":null,\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("boolean blob"), TEXT("{\"uri\":\"test://resource-content\",\"blob\":false,\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("number blob"), TEXT("{\"uri\":\"test://resource-content\",\"blob\":42,\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("array blob"), TEXT("{\"uri\":\"test://resource-content\",\"blob\":[],\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("object blob"), TEXT("{\"uri\":\"test://resource-content\",\"blob\":{},\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("null mimeType"), TEXT("{\"uri\":\"test://resource-content\",\"text\":\"resource-value\",\"mimeType\":null,\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("boolean mimeType"), TEXT("{\"uri\":\"test://resource-content\",\"text\":\"resource-value\",\"mimeType\":false,\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("number mimeType"), TEXT("{\"uri\":\"test://resource-content\",\"text\":\"resource-value\",\"mimeType\":42,\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("array mimeType"), TEXT("{\"uri\":\"test://resource-content\",\"text\":\"resource-value\",\"mimeType\":[],\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
					{TEXT("object mimeType"), TEXT("{\"uri\":\"test://resource-content\",\"text\":\"resource-value\",\"mimeType\":{},\"custom\":{\"text\":false,\"mimeType\":[],\"annotations\":42}}"), false},
				};
				for (const FResourceContentCase& Case : Cases)
				{
					Tests::RunTestCase(*this, Case.Name, [this, Version, Case]()
					{
						TSharedPtr<FJsonObject> Input;
						if (!TestTrue("The resource fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString(Case.Json)), Input)) || !Input.IsValid()) { return; }
						const FString Uri = TEXT("test://resource-content");
						const TSharedRef<FMockModelContextProtocolResourceProvider> Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
						Provider->AddTextResource(Uri, TEXT("original"), FString(TEXT("resource-content")));
						const TSharedRef<FJsonObject> Producer = Provider->Resources.FindChecked(Uri).GetJsonObject();
						Producer->Values = Input->Values;
						FString OriginalJson;
						if (!TestTrue("The original resource serializes", FJsonSerializer::Serialize(Producer, TJsonWriterFactory<>::Create(&OriginalJson)))) { return; }
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						Module.AddResourceProvider(Provider);
						ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
						FModelContextProtocolServer Server;
						FHttpServerRequest Request;
						TOptional<EProtocolVersion> SelectedVersion;
						if (Version == EProtocolVersion::Version2026_07_28)
						{
							SelectedVersion = Version;
						}
						else
						{
							const FString SessionId = TEXT("resource-content-session");
							FServerAccessor::AddInitializedSession(Server, SessionId, Version);
							Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
						}
						const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
						Params->SetStringField(TEXT("uri"), Uri);
						TUniquePtr<FHttpServerResponse> Response;
						int32 CompletionCount = 0;
						TestTrue("The resource read is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("resource-content")), TEXT("resources/read"), Params, SelectedVersion, [&Response, &CompletionCount](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); ++CompletionCount; }));
						TestTrue("The resource read reaches its registered provider", Provider->bReadResourceCalled);
						TestEqual("The provider receives the requested URI", Provider->LastReadUri, Uri);
						TestEqual("The resource read completes once", CompletionCount, 1);
						FString CurrentJson;
						TestTrue("The provider resource still serializes", FJsonSerializer::Serialize(Producer, TJsonWriterFactory<>::Create(&CurrentJson)));
						TestEqual("The provider resource remains unchanged", CurrentJson, OriginalJson);
						if (!TestTrue("The resource read has a response", Response.IsValid())) { return; }
						TestEqual("Resource content validity sets the HTTP status", Response->Code, Case.bValid ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::ServerError);
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
						if (!Envelope.IsValid()) { return; }
						TestEqual("The resource response retains the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("resource-content")));
						if (Case.bValid)
						{
							TestFalse("Valid resource contents have no protocol error", Envelope->HasField(TEXT("error")));
							const TSharedPtr<FJsonObject>* Result = nullptr;
							if (!TestTrue("Valid resource contents have a result", Envelope->TryGetObjectField(TEXT("result"), Result)) || Result == nullptr || !Result->IsValid()) { return; }
							const TArray<TSharedPtr<FJsonValue>>* Contents = nullptr;
							if (!TestTrue("The result has resource contents", (*Result)->TryGetArrayField(TEXT("contents"), Contents)) || Contents == nullptr) { return; }
							if (!TestEqual("The result contains one resource", Contents->Num(), 1)) { return; }
							if (!TestTrue("The returned resource is valid", (*Contents)[0].IsValid())) { return; }
							TestTrue("All resource fields remain unchanged", FJsonValue::CompareEqual(FJsonValueObject(Producer), *(*Contents)[0]));
							TestEqual("The resource result uses selected protocol fields", (*Result)->HasField(TEXT("resultType")), Version == EProtocolVersion::Version2026_07_28);
						}
						else
						{
							TestFalse("Invalid resource contents have no partial result", Envelope->HasField(TEXT("result")));
							const TSharedPtr<FJsonObject>* Error = nullptr;
							if (!TestTrue("Invalid resource contents have a protocol error", Envelope->TryGetObjectField(TEXT("error"), Error)) || Error == nullptr || !Error->IsValid()) { return; }
							TestEqual("Invalid resource contents are internal producer errors", (*Error)->GetNumberField(TEXT("code")), -32603.0);
						}
					});
				}
			});

			It("ResourceRequestUri", [this, Version]()
			{
				Tests::RunTestCase(*this, "rejects a malformed URI before provider execution", [this, Version]()
				{
					const FString Uri = FString::Printf(TEXT("test://resource/%%GG%cprivate"), TCHAR(0x202e));
					const TSharedRef<FMockModelContextProtocolResourceProvider> Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
					Provider->AddTextResource(Uri, TEXT("resource-value"), FString(TEXT("resource")));
					IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
					Module.AddResourceProvider(Provider);
					ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
					FModelContextProtocolServer Server;
					FHttpServerRequest Request;
					TOptional<EProtocolVersion> SelectedVersion;
					if (Version == EProtocolVersion::Version2026_07_28)
					{
						SelectedVersion = Version;
					}
					else
					{
						const FString SessionId = TEXT("resource-uri-session");
						FServerAccessor::AddInitializedSession(Server, SessionId, Version);
						Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
					}
					const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
					Params->SetStringField(TEXT("uri"), Uri);
					TUniquePtr<FHttpServerResponse> Response;
					int32 CompletionCount = 0;
#if !NO_LOGGING
					FStringOutputDevice LogOutput;
					FLogScopedVerbosityOverride VerbosityOverride(&LogModelContextProtocol, ELogVerbosity::Verbose);
					GLog->AddOutputDevice(&LogOutput);
					ON_SCOPE_EXIT { GLog->RemoveOutputDevice(&LogOutput); };
#endif
					TestTrue("The malformed resource read is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("resource-uri")), TEXT("resources/read"), Params, SelectedVersion, [&Response, &CompletionCount](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); ++CompletionCount; }));
#if !NO_LOGGING
					GLog->FlushThreadedLogs();
					TestTrue("The rejection reason enters the log", LogOutput.Contains(TEXT("Expected a valid uri param for call to resources/read")));
					TestFalse("The raw malformed URI does not enter the log", LogOutput.Contains(Uri));
					TestFalse("The escaped malformed URI does not enter the log", LogOutput.Contains(EscapeControlCharactersForLog(Uri)));
#endif
					TestFalse("A malformed URI does not execute the provider", Provider->bReadResourceCalled);
					TestEqual("The malformed resource read completes once", CompletionCount, 1);
					if (!TestTrue("The malformed resource read has a response", Response.IsValid())) { return; }
					TestEqual("A malformed resource URI returns BadRequest", Response->Code, EHttpServerResponseCodes::BadRequest);
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					if (!Envelope.IsValid()) { return; }
					const TSharedPtr<FJsonObject>* Error = nullptr;
					if (TestTrue("The malformed URI has a protocol error", Envelope->TryGetObjectField(TEXT("error"), Error))) { TestEqual("The malformed URI is InvalidParams", (*Error)->GetNumberField(TEXT("code")), -32602.0); }
				});
			});

			It("OptionalContentFields", [this, Version]()
			{
				struct FOptionalContentCase
				{
					const TCHAR* Name;
					const TCHAR* Json;
					TArray<EProtocolVersion> ValidVersions;
				};
				const FOptionalContentCase Cases[] = {
					{TEXT("absent optional result fields"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("null isError"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"isError\":null}"), {}},
					{TEXT("boolean isError"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"isError\":false}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("number isError"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"isError\":42}"), {}},
					{TEXT("string isError"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"isError\":\"invalid\"}"), {}},
					{TEXT("array isError"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"isError\":[]}"), {}},
					{TEXT("object isError"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"isError\":{}}"), {}},
					{TEXT("true isError"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"isError\":true}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("null structuredContent"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"structuredContent\":null}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2026_07_28}},
					{TEXT("boolean structuredContent"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"structuredContent\":false}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2026_07_28}},
					{TEXT("number structuredContent"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"structuredContent\":42}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2026_07_28}},
					{TEXT("string structuredContent"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"structuredContent\":\"invalid\"}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2026_07_28}},
					{TEXT("array structuredContent"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"structuredContent\":[]}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2026_07_28}},
					{TEXT("object structuredContent"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"structuredContent\":{}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("null structuredContent on tool error"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"isError\":true,\"structuredContent\":null}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2026_07_28}},
					{TEXT("structured user object"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"structuredContent\":{\"type\":\"image\",\"data\":false,\"annotations\":42}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("null annotations"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":null}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("boolean annotations"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":false}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("number annotations"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":42}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("string annotations"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":\"invalid\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("array annotations"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":[]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("object annotations"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("null audience"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":null}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("boolean audience"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":false}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("number audience"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":42}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("string audience"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":\"invalid\"}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("array audience"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("object audience"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":{}}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("user"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[\"user\"]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("assistant"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[\"assistant\"]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("both roles"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[\"user\",\"assistant\"]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("duplicate roles"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[\"user\",\"user\"]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("unknown role"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[\"system\"]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("wrong case role"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[\"User\"]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("null role"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[null]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("boolean role"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[false]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("numeric role"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[42]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("object role"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[{}]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("array role"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[[]]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("invalid trailing role"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[\"user\",\"system\"]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("null priority"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"priority\":null}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("boolean priority"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"priority\":false}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("number priority"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"priority\":42}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("string priority"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"priority\":\"invalid\"}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("array priority"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"priority\":[]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("object priority"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"priority\":{}}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("zero priority"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"priority\":0}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("one priority"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"priority\":1}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("fraction priority"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"priority\":0.5}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("negative priority"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"priority\":-0.1}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("above one priority"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"priority\":1.1}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("null lastModified"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"lastModified\":null}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("boolean lastModified"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"lastModified\":false}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("number lastModified"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"lastModified\":42}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("string lastModified"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"lastModified\":\"invalid\"}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("array lastModified"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"lastModified\":[]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("object lastModified"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"lastModified\":{}}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05}},
					{TEXT("ISO lastModified"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"lastModified\":\"2026-09-29T00:00:00Z\"}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("empty lastModified structural control"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"lastModified\":\"\"}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("unknown annotation property"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"custom\":{\"audience\":false,\"priority\":\"invalid\"}}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("tool error invalid annotations"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":false}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]},\"isError\":true}"), {}},
					{TEXT("complete annotations"), TEXT("{\"content\":[{\"type\":\"text\",\"text\":\"producer-value\",\"annotations\":{\"audience\":[\"user\",\"assistant\"],\"priority\":0.5,\"lastModified\":\"2026-09-29T00:00:00Z\"}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("image empty annotations"), TEXT("{\"content\":[{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":\"image/png\",\"annotations\":{}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("image null annotations"), TEXT("{\"content\":[{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":\"image/png\",\"annotations\":null}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("image unknown role annotations"), TEXT("{\"content\":[{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":\"image/png\",\"annotations\":{\"audience\":[\"system\"]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("image above one annotations"), TEXT("{\"content\":[{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":\"image/png\",\"annotations\":{\"priority\":2}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("audio empty annotations"), TEXT("{\"content\":[{\"type\":\"audio\",\"data\":\"AA==\",\"mimeType\":\"audio/wav\",\"annotations\":{}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("audio null annotations"), TEXT("{\"content\":[{\"type\":\"audio\",\"data\":\"AA==\",\"mimeType\":\"audio/wav\",\"annotations\":null}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("audio unknown role annotations"), TEXT("{\"content\":[{\"type\":\"audio\",\"data\":\"AA==\",\"mimeType\":\"audio/wav\",\"annotations\":{\"audience\":[\"system\"]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("audio above one annotations"), TEXT("{\"content\":[{\"type\":\"audio\",\"data\":\"AA==\",\"mimeType\":\"audio/wav\",\"annotations\":{\"priority\":2}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("resource empty annotations"), TEXT("{\"content\":[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\"},\"annotations\":{}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource null annotations"), TEXT("{\"content\":[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\"},\"annotations\":null}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("resource unknown role annotations"), TEXT("{\"content\":[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\"},\"annotations\":{\"audience\":[\"system\"]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("resource above one annotations"), TEXT("{\"content\":[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\"},\"annotations\":{\"priority\":2}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("resource_link empty annotations"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"annotations\":{}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("resource_link null annotations"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"annotations\":null}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("resource_link unknown role annotations"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"annotations\":{\"audience\":[\"system\"]}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("resource_link above one annotations"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"annotations\":{\"priority\":2}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link null title"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"title\":null}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link boolean title"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"title\":false}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link number title"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"title\":42}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link string title"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"title\":\"invalid\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link array title"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"title\":[]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link object title"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"title\":{}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link empty title"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"title\":\"\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link null description"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"description\":null}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link boolean description"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"description\":false}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link number description"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"description\":42}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link string description"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"description\":\"invalid\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link array description"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"description\":[]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link object description"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"description\":{}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link empty description"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"description\":\"\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link null mimeType"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"mimeType\":null}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link boolean mimeType"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"mimeType\":false}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link number mimeType"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"mimeType\":42}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link string mimeType"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"mimeType\":\"invalid\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link array mimeType"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"mimeType\":[]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link object mimeType"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"mimeType\":{}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link empty mimeType"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"mimeType\":\"\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link null size"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"size\":null}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link boolean size"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"size\":false}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link number size"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"size\":42}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link string size"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"size\":\"invalid\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link array size"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"size\":[]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link object size"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"size\":{}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link zero size"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"size\":0}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link negative integer structural control size"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"size\":-1}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link fraction size"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"size\":0.5}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {}},
					{TEXT("link integral decimal size"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"size\":1.0}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link large integer size"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"size\":9007199254740992}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link null icons"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":null}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link boolean icons"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":false}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link number icons"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":42}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link string icons"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":\"invalid\"}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link array icons"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link object icons"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":{}}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link missing src"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[{}]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link numeric src"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[{\"src\":42}]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link null item"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[null]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link array item"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[[]]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link complete icon"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[{\"src\":\"test://icon\",\"mimeType\":\"image/png\",\"sizes\":[\"16x16\",\"any\"],\"theme\":\"dark\"}]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link light icon"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[{\"src\":\"test://icon\",\"theme\":\"light\"}]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link numeric MIME"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[{\"src\":\"test://icon\",\"mimeType\":42}]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link string sizes"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[{\"src\":\"test://icon\",\"sizes\":\"16x16\"}]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link numeric size item"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[{\"src\":\"test://icon\",\"sizes\":[42]}]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link unknown theme"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[{\"src\":\"test://icon\",\"theme\":\"system\"}]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link numeric theme"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[{\"src\":\"test://icon\",\"theme\":42}]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18}},
					{TEXT("link empty sizes"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[{\"src\":\"test://icon\",\"sizes\":[]}]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
					{TEXT("link additional icon fields"), TEXT("{\"content\":[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"icons\":[{\"src\":\"test://icon\",\"custom\":{\"sizes\":false}}]}],\"custom\":{\"annotations\":false,\"isError\":42,\"structuredContent\":[]}}"), {EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28}},
				};
				for (const FOptionalContentCase& Case : Cases)
				{
					for (const bool bWithProgress : {false, true})
					{
						Tests::RunTestCase(*this, FString::Printf(TEXT("%s %s progress"), Case.Name, bWithProgress ? TEXT("with") : TEXT("without")), [this, Version, Case, bWithProgress]()
						{
							const bool bValid = Case.ValidVersions.Contains(Version);
							TSharedPtr<FJsonObject> Input;
							if (!TestTrue("The optional-field fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Case.Json), Input))) { return; }
							if (!Input.IsValid()) { return; }
							FString OriginalJson;
							TestTrue("The producer result serializes", FJsonSerializer::Serialize(Input.ToSharedRef(), TJsonWriterFactory<>::Create(&OriginalJson)));
							const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
							Tool->Name = TEXT("optional_content_probe");
							Tool->RunFunction = [Input](const TSharedPtr<FJsonObject>&) { return FModelContextProtocolToolResult(Input); };
							IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
							if (!TestTrue("The optional-field producer registers", Module.AddTool(Tool))) { return; }
							ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
							FModelContextProtocolServer Server;
							TSharedPtr<FModelContextProtocolSession> Session;
							if (Version != EProtocolVersion::Version2026_07_28)
							{
								Session = FServerAccessor::AddInitializedSession(Server, TEXT("optional-content-session"), Version);
							}
							const bool bStreaming = bWithProgress;
							TArray<TUniquePtr<FHttpServerResponse>> Responses;
							const int32 UnfinishedBefore = FServerAccessor::GetUnfinishedToolInvocationCount();
							TestTrue("The optional-field producer call is handled", FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueString>(TEXT("optional-content")), Tool->Name, FHttpServerRequest(), nullptr, [&Responses](TUniquePtr<FHttpServerResponse>&& Response) { Responses.Add(MoveTemp(Response)); }, bWithProgress));
							TestTrue("The optional-field producer ran", Tool->bRunCalled);
							TestEqual("The optional-field result releases invocation ownership", FServerAccessor::GetUnfinishedToolInvocationCount(), UnfinishedBefore);
							FString CurrentJson;
							TestTrue("The producer result still serializes", FJsonSerializer::Serialize(Input.ToSharedRef(), TJsonWriterFactory<>::Create(&CurrentJson)));
							TestEqual("The producer result remains unchanged", CurrentJson, OriginalJson);
							if (!TestEqual("The optional-field call writes one response", Responses.Num(), 1)) { return; }
							if (!Responses[0].IsValid()) { AddError(TEXT("The optional-field response is null")); return; }
							const FHttpServerResponse& Response = *Responses[0];
							TestEqual("The optional-field call uses the selected response path", Response.StreamingBodyQueue.IsValid(), bStreaming);
							TestEqual("Optional-field validity sets the HTTP status", Response.Code, bValid || bStreaming ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::ServerError);
							const TArray<FString> Events = FServerAccessor::DrainStreamingBody(Response.StreamingBodyQueue);
							FString Body = bStreaming ? (Events.IsEmpty() ? FString() : Events.Last()) : FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response.Body.GetData()), Response.Body.Num()));
							if (!TestFalse("The optional-field completion has a body", Body.IsEmpty())) { return; }
							if (bStreaming)
							{
								TestEqual("The optional-field stream holds the opening comment and the result", Events.Num(), 2);
								TestTrue("The optional-field completion closes the stream", Response.StreamingBodyComplete.IsValid() && Response.StreamingBodyComplete->Load());
								if (!TestTrue("The optional-field completion is an SSE event", Body.RemoveFromStart(TEXT("event: message\r\ndata: "), ESearchCase::CaseSensitive))) { return; }
								if (!TestTrue("The optional-field event has its delimiter", Body.RemoveFromEnd(TEXT("\r\n\r\n"), ESearchCase::CaseSensitive))) { return; }
							}
							TSharedPtr<FJsonObject> Envelope;
							if (!TestTrue("The optional-field completion is JSON", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Envelope))) { return; }
							if (!Envelope.IsValid()) { return; }
							TestEqual("The optional-field response keeps the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("optional-content")));
							if (bValid)
							{
								TestFalse("Valid optional fields have no protocol error", Envelope->HasField(TEXT("error")));
								const TSharedPtr<FJsonObject>* Result = nullptr;
								TestTrue("Valid optional fields have a result", Envelope->TryGetObjectField(TEXT("result"), Result));
								if (Result == nullptr || !Result->IsValid()) { return; }
								for (const auto& Field : Input->Values)
								{
									const TSharedPtr<FJsonValue> Returned = (*Result)->TryGetField(Field.Key);
									TestTrue("The response retains each producer field", Returned.IsValid());
									if (!Returned.IsValid()) { return; }
									TestTrue("The response preserves each producer field", FJsonValue::CompareEqual(*Field.Value, *Returned));
								}
								TestEqual("The response preserves isError absence", (*Result)->HasField(TEXT("isError")), Input->HasField(TEXT("isError")));
								TestEqual("The response preserves structuredContent absence", (*Result)->HasField(TEXT("structuredContent")), Input->HasField(TEXT("structuredContent")));
							}
							else
							{
								TestFalse("Invalid optional fields have no partial result", Envelope->HasField(TEXT("result")));
								const TSharedPtr<FJsonObject>* Error = nullptr;
								TestTrue("Invalid optional fields have a protocol error", Envelope->TryGetObjectField(TEXT("error"), Error));
								if (Error == nullptr || !Error->IsValid()) { return; }
								TestEqual("Invalid optional fields are internal producer errors", (*Error)->GetNumberField(TEXT("code")), -32603.0);
							}
						});
					}
				}
			});

			It("EmbeddedResourcePointers", [this, Version]()
			{
				for (const FString Variant : {TEXT("valid MIME"), TEXT("absent MIME"), TEXT("null MIME"), TEXT("null URI"), TEXT("null text"), TEXT("null resource object")})
				{
					Tests::RunTestCase(*this, Variant, [this, Version, Variant]()
					{
						const bool bValid = Variant == TEXT("valid MIME") || Variant == TEXT("absent MIME");
						const TSharedRef<FJsonObject> Resource = MakeShared<FJsonObject>();
						Resource->SetStringField(TEXT("uri"), TEXT("test://embedded-pointer"));
						Resource->SetStringField(TEXT("text"), TEXT("pointer-producer-value"));
						if (Variant == TEXT("valid MIME")) { Resource->SetStringField(TEXT("mimeType"), TEXT("text/plain")); }
						if (Variant == TEXT("null MIME")) { Resource->SetField(TEXT("mimeType"), nullptr); }
						if (Variant == TEXT("null URI")) { Resource->SetField(TEXT("uri"), nullptr); }
						if (Variant == TEXT("null text")) { Resource->SetField(TEXT("text"), nullptr); }
						const TSharedRef<FJsonObject> Content = MakeShared<FJsonObject>();
						Content->SetStringField(TEXT("type"), TEXT("resource"));
						Content->SetObjectField(TEXT("resource"), Variant == TEXT("null resource object") ? TSharedPtr<FJsonObject>() : TSharedPtr<FJsonObject>(Resource));
						const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
						Input->SetArrayField(TEXT("content"), {MakeShared<FJsonValueObject>(Content)});
						const auto OriginalFields = Resource->Values;
						const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
						Tool->Name = TEXT("embedded_pointer_probe");
						Tool->RunFunction = [Input](const TSharedPtr<FJsonObject>&) { return FModelContextProtocolToolResult(Input); };
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						if (!TestTrue("The pointer producer registers", Module.AddTool(Tool))) { return; }
						ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
						FModelContextProtocolServer Server;
						TSharedPtr<FModelContextProtocolSession> Session;
						if (Version != EProtocolVersion::Version2026_07_28)
						{
							Session = FServerAccessor::AddInitializedSession(Server, TEXT("embedded-pointer-session"), Version);
						}
						TArray<TUniquePtr<FHttpServerResponse>> Responses;
						const int32 UnfinishedBefore = FServerAccessor::GetUnfinishedToolInvocationCount();
						{
#if !NO_LOGGING
							FLogScopedVerbosityOverride VerbosityOverride(&LogModelContextProtocol, ELogVerbosity::VeryVerbose);
							TestTrue("VeryVerbose logging is active during pointer validation", UE_LOG_ACTIVE(LogModelContextProtocol, VeryVerbose));
#endif
							TestTrue("The pointer producer call is handled", FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueString>(TEXT("embedded-pointer")), Tool->Name, FHttpServerRequest(), nullptr, [&Responses](TUniquePtr<FHttpServerResponse>&& Response) { Responses.Add(MoveTemp(Response)); }, false));
						}
						TestTrue("The pointer producer ran", Tool->bRunCalled);
						TestEqual("Pointer validation releases invocation ownership", FServerAccessor::GetUnfinishedToolInvocationCount(), UnfinishedBefore);
						TestTrue("The producer resource retains its field pointers", Resource->Values.OrderIndependentCompareEqual(OriginalFields));
						TestEqual("The producer result retains its field count", Input->Values.Num(), 1);
						if (!TestEqual("The pointer call completes exactly once", Responses.Num(), 1)) { return; }
						if (!Responses[0].IsValid()) { AddError(TEXT("The pointer response is null")); return; }
						const FHttpServerResponse& Response = *Responses[0];
						TestEqual("Pointer validity sets the response status", Response.Code, bValid ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::ServerError);
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(Response);
						if (!Envelope.IsValid()) { return; }
						TestEqual("The pointer response keeps its request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("embedded-pointer")));
						if (bValid)
						{
							TestFalse("Valid pointers produce no protocol error", Envelope->HasField(TEXT("error")));
							const TSharedPtr<FJsonObject>* Result = nullptr;
							TestTrue("Valid pointers produce a result", Envelope->TryGetObjectField(TEXT("result"), Result));
							if (Result == nullptr || !Result->IsValid()) { return; }
							const TSharedPtr<FJsonValue> ReturnedContent = (*Result)->TryGetField(TEXT("content"));
							if (!ReturnedContent.IsValid()) { AddError(TEXT("The pointer response has no content")); return; }
							TestTrue("Valid pointer content remains unchanged", FJsonValue::CompareEqual(*Input->TryGetField(TEXT("content")), *ReturnedContent));
						}
						else
						{
							TestFalse("Invalid pointers produce no partial result", Envelope->HasField(TEXT("result")));
							const TSharedPtr<FJsonObject>* Error = nullptr;
							TestTrue("Invalid pointers produce a protocol error", Envelope->TryGetObjectField(TEXT("error"), Error));
							if (Error == nullptr || !Error->IsValid()) { return; }
							TestEqual("Invalid producer pointers are internal errors", (*Error)->GetNumberField(TEXT("code")), -32603.0);
						}
					});
				}
			});
			It("ContentBoundaries", [this, Version]()
			{
				struct FContentBoundaryCase
				{
					const TCHAR* Name;
					const TCHAR* Json;
					bool bValid;
					bool bToolError = false;
					bool bValidIn2024_11_05 = true;
				};
				const FContentBoundaryCase Cases[] = {
					{TEXT("missing content"), TEXT(""), false, false, true},
					{TEXT("null content"), TEXT("null"), false, false, true},
					{TEXT("false content"), TEXT("false"), false, false, true},
					{TEXT("true content"), TEXT("true"), false, false, true},
					{TEXT("number content"), TEXT("42"), false, false, true},
					{TEXT("string content"), TEXT("\"value\""), false, false, true},
					{TEXT("object content"), TEXT("{}"), false, false, true},
					{TEXT("null item"), TEXT("[null]"), false, false, true},
					{TEXT("false item"), TEXT("[false]"), false, false, true},
					{TEXT("true item"), TEXT("[true]"), false, false, true},
					{TEXT("number item"), TEXT("[42]"), false, false, true},
					{TEXT("string item"), TEXT("[\"value\"]"), false, false, true},
					{TEXT("array item"), TEXT("[[]]"), false, false, true},
					{TEXT("missing discriminator"), TEXT("[{\"text\":\"value\"}]"), false, false, true},
					{TEXT("null discriminator"), TEXT("[{\"type\":null,\"text\":\"value\"}]"), false, false, true},
					{TEXT("false discriminator"), TEXT("[{\"type\":false,\"text\":\"value\"}]"), false, false, true},
					{TEXT("true discriminator"), TEXT("[{\"type\":true,\"text\":\"value\"}]"), false, false, true},
					{TEXT("number discriminator"), TEXT("[{\"type\":42,\"text\":\"value\"}]"), false, false, true},
					{TEXT("array discriminator"), TEXT("[{\"type\":[],\"text\":\"value\"}]"), false, false, true},
					{TEXT("object discriminator"), TEXT("[{\"type\":{},\"text\":\"value\"}]"), false, false, true},
					{TEXT("empty discriminator"), TEXT("[{\"type\":\"\",\"text\":\"value\"}]"), false, false, true},
					{TEXT("wrong case discriminator"), TEXT("[{\"type\":\"Text\",\"text\":\"value\"}]"), false, false, true},
					{TEXT("custom discriminator"), TEXT("[{\"type\":\"com.example/custom\",\"text\":\"value\"}]"), false, false, true},
					{TEXT("empty content"), TEXT("[]"), true, false, true},
					{TEXT("text content"), TEXT("[{\"type\":\"text\",\"text\":\"value\"}]"), true, false, true},
					{TEXT("image content"), TEXT("[{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":\"image/png\"}]"), true, false, true},
					{TEXT("embedded content"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\"}}]"), true, false, true},
					{TEXT("mixed valid content"), TEXT("[{\"type\":\"text\",\"text\":\"value\"},{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":\"image/png\"},{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\"}}]"), true, false, true},
					{TEXT("audio content"), TEXT("[{\"type\":\"audio\",\"data\":\"AA==\",\"mimeType\":\"audio/wav\"}]"), true, false, false},
					{TEXT("resource link content"), TEXT("[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\"}]"), true, false, false},
					{TEXT("invalid first item"), TEXT("[null,{\"type\":\"text\",\"text\":\"value\"}]"), false, false, true},
					{TEXT("invalid last item"), TEXT("[{\"type\":\"text\",\"text\":\"value\"},null]"), false, false, true},
					{TEXT("custom mixed item"), TEXT("[{\"type\":\"text\",\"text\":\"value\"},{\"type\":\"com.example/custom\"}]"), false, false, true},
					{TEXT("tool error valid content"), TEXT("[{\"type\":\"text\",\"text\":\"value\"}]"), true, true, true},
					{TEXT("tool error missing content"), TEXT(""), false, true, true},
					{TEXT("tool error invalid item"), TEXT("[false]"), false, true, true},
					{TEXT("additional content fields"), TEXT("[{\"type\":\"text\",\"text\":\"value\",\"com.example/custom\":{\"type\":\"invalid\",\"content\":null}}]"), true, false, true},
					{TEXT("image missing required data"), TEXT("[{\"type\":\"image\",\"mimeType\":\"image/png\"}]"), false, false, true},
					{TEXT("image null required data"), TEXT("[{\"type\":\"image\",\"data\":null,\"mimeType\":\"image/png\"}]"), false, false, true},
					{TEXT("image boolean required data"), TEXT("[{\"type\":\"image\",\"data\":false,\"mimeType\":\"image/png\"}]"), false, false, true},
					{TEXT("image number required data"), TEXT("[{\"type\":\"image\",\"data\":42,\"mimeType\":\"image/png\"}]"), false, false, true},
					{TEXT("image array required data"), TEXT("[{\"type\":\"image\",\"data\":[],\"mimeType\":\"image/png\"}]"), false, false, true},
					{TEXT("image object required data"), TEXT("[{\"type\":\"image\",\"data\":{},\"mimeType\":\"image/png\"}]"), false, false, true},
					{TEXT("image missing required mimeType"), TEXT("[{\"type\":\"image\",\"data\":\"AA==\"}]"), false, false, true},
					{TEXT("image null required mimeType"), TEXT("[{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":null}]"), false, false, true},
					{TEXT("image boolean required mimeType"), TEXT("[{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":false}]"), false, false, true},
					{TEXT("image number required mimeType"), TEXT("[{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":42}]"), false, false, true},
					{TEXT("image array required mimeType"), TEXT("[{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":[]}]"), false, false, true},
					{TEXT("image object required mimeType"), TEXT("[{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":{}}]"), false, false, true},
					{TEXT("image complete required fields"), TEXT("[{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":\"image/png\"}]"), true, false, true},
					{TEXT("image invalid data encoding"), TEXT("[{\"type\":\"image\",\"data\":\"!!!!\",\"mimeType\":\"image/png\"}]"), false, false, true},
					{TEXT("image noncanonical data encoding"), TEXT("[{\"type\":\"image\",\"data\":\"AB==\",\"mimeType\":\"image/png\"}]"), false, false, true},
					{TEXT("image uninterpreted additional fields"), TEXT("[{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":\"image/png\",\"additional\":{\"data\":false,\"uri\":42}}]"), true, false, true},
					{TEXT("audio missing required data"), TEXT("[{\"type\":\"audio\",\"mimeType\":\"audio/wav\"}]"), false, false, false},
					{TEXT("audio null required data"), TEXT("[{\"type\":\"audio\",\"data\":null,\"mimeType\":\"audio/wav\"}]"), false, false, false},
					{TEXT("audio boolean required data"), TEXT("[{\"type\":\"audio\",\"data\":false,\"mimeType\":\"audio/wav\"}]"), false, false, false},
					{TEXT("audio number required data"), TEXT("[{\"type\":\"audio\",\"data\":42,\"mimeType\":\"audio/wav\"}]"), false, false, false},
					{TEXT("audio array required data"), TEXT("[{\"type\":\"audio\",\"data\":[],\"mimeType\":\"audio/wav\"}]"), false, false, false},
					{TEXT("audio object required data"), TEXT("[{\"type\":\"audio\",\"data\":{},\"mimeType\":\"audio/wav\"}]"), false, false, false},
					{TEXT("audio missing required mimeType"), TEXT("[{\"type\":\"audio\",\"data\":\"AA==\"}]"), false, false, false},
					{TEXT("audio null required mimeType"), TEXT("[{\"type\":\"audio\",\"data\":\"AA==\",\"mimeType\":null}]"), false, false, false},
					{TEXT("audio boolean required mimeType"), TEXT("[{\"type\":\"audio\",\"data\":\"AA==\",\"mimeType\":false}]"), false, false, false},
					{TEXT("audio number required mimeType"), TEXT("[{\"type\":\"audio\",\"data\":\"AA==\",\"mimeType\":42}]"), false, false, false},
					{TEXT("audio array required mimeType"), TEXT("[{\"type\":\"audio\",\"data\":\"AA==\",\"mimeType\":[]}]"), false, false, false},
					{TEXT("audio object required mimeType"), TEXT("[{\"type\":\"audio\",\"data\":\"AA==\",\"mimeType\":{}}]"), false, false, false},
					{TEXT("audio complete required fields"), TEXT("[{\"type\":\"audio\",\"data\":\"AA==\",\"mimeType\":\"audio/wav\"}]"), true, false, false},
					{TEXT("audio invalid data encoding"), TEXT("[{\"type\":\"audio\",\"data\":\"!!!!\",\"mimeType\":\"audio/wav\"}]"), false, false, false},
					{TEXT("audio uninterpreted additional fields"), TEXT("[{\"type\":\"audio\",\"data\":\"AA==\",\"mimeType\":\"audio/wav\",\"additional\":{\"data\":false,\"uri\":42}}]"), true, false, false},
					{TEXT("resource_link missing required uri"), TEXT("[{\"type\":\"resource_link\",\"name\":\"link\"}]"), false, false, false},
					{TEXT("resource_link null required uri"), TEXT("[{\"type\":\"resource_link\",\"uri\":null,\"name\":\"link\"}]"), false, false, false},
					{TEXT("resource_link boolean required uri"), TEXT("[{\"type\":\"resource_link\",\"uri\":false,\"name\":\"link\"}]"), false, false, false},
					{TEXT("resource_link number required uri"), TEXT("[{\"type\":\"resource_link\",\"uri\":42,\"name\":\"link\"}]"), false, false, false},
					{TEXT("resource_link array required uri"), TEXT("[{\"type\":\"resource_link\",\"uri\":[],\"name\":\"link\"}]"), false, false, false},
					{TEXT("resource_link object required uri"), TEXT("[{\"type\":\"resource_link\",\"uri\":{},\"name\":\"link\"}]"), false, false, false},
					{TEXT("resource_link malformed uri"), TEXT("[{\"type\":\"resource_link\",\"uri\":\"test://link/%GG\",\"name\":\"link\"}]"), false, false, false},
					{TEXT("resource_link missing required name"), TEXT("[{\"type\":\"resource_link\",\"uri\":\"test://link\"}]"), false, false, false},
					{TEXT("resource_link null required name"), TEXT("[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":null}]"), false, false, false},
					{TEXT("resource_link boolean required name"), TEXT("[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":false}]"), false, false, false},
					{TEXT("resource_link number required name"), TEXT("[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":42}]"), false, false, false},
					{TEXT("resource_link array required name"), TEXT("[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":[]}]"), false, false, false},
					{TEXT("resource_link object required name"), TEXT("[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":{}}]"), false, false, false},
					{TEXT("resource_link complete required fields"), TEXT("[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\"}]"), true, false, false},
					{TEXT("resource_link uninterpreted additional fields"), TEXT("[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"link\",\"additional\":{\"data\":false,\"uri\":42}}]"), true, false, false},
					{TEXT("resource_link empty required name"), TEXT("[{\"type\":\"resource_link\",\"uri\":\"test://link\",\"name\":\"\"}]"), true, false, false},
					{TEXT("embedded missing required resource"), TEXT("[{\"type\":\"resource\"}]"), false, false, true},
					{TEXT("embedded null required resource"), TEXT("[{\"type\":\"resource\",\"resource\":null}]"), false, false, true},
					{TEXT("embedded boolean required resource"), TEXT("[{\"type\":\"resource\",\"resource\":false}]"), false, false, true},
					{TEXT("embedded number required resource"), TEXT("[{\"type\":\"resource\",\"resource\":42}]"), false, false, true},
					{TEXT("embedded array required resource"), TEXT("[{\"type\":\"resource\",\"resource\":[]}]"), false, false, true},
					{TEXT("embedded object required resource"), TEXT("[{\"type\":\"resource\",\"resource\":{}}]"), false, false, true},
					{TEXT("embedded text missing uri"), TEXT("[{\"type\":\"resource\",\"resource\":{\"text\":\"value\"}}]"), false, false, true},
					{TEXT("embedded text null uri"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":null,\"text\":\"value\"}}]"), false, false, true},
					{TEXT("embedded text boolean uri"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":false,\"text\":\"value\"}}]"), false, false, true},
					{TEXT("embedded text number uri"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":42,\"text\":\"value\"}}]"), false, false, true},
					{TEXT("embedded text array uri"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":[],\"text\":\"value\"}}]"), false, false, true},
					{TEXT("embedded text object uri"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":{},\"text\":\"value\"}}]"), false, false, true},
					{TEXT("embedded text malformed uri"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded/%GG\",\"text\":\"value\"}}]"), false, false, true},
					{TEXT("embedded text missing text"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\"}}]"), false, false, true},
					{TEXT("embedded text null text"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":null}}]"), false, false, true},
					{TEXT("embedded text boolean text"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":false}}]"), false, false, true},
					{TEXT("embedded text number text"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":42}}]"), false, false, true},
					{TEXT("embedded text array text"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":[]}}]"), false, false, true},
					{TEXT("embedded text object text"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":{}}}]"), false, false, true},
					{TEXT("embedded text missing mimeType"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\"}}]"), true, false, true},
					{TEXT("embedded text null mimeType"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\",\"mimeType\":null}}]"), false, false, true},
					{TEXT("embedded text boolean mimeType"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\",\"mimeType\":false}}]"), false, false, true},
					{TEXT("embedded text number mimeType"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\",\"mimeType\":42}}]"), false, false, true},
					{TEXT("embedded text array mimeType"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\",\"mimeType\":[]}}]"), false, false, true},
					{TEXT("embedded text object mimeType"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\",\"mimeType\":{}}}]"), false, false, true},
					{TEXT("embedded complete text fields"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\",\"mimeType\":\"text/plain\"}}]"), true, false, true},
					{TEXT("embedded empty text"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"\"}}]"), true, false, true},
					{TEXT("embedded blob missing uri"), TEXT("[{\"type\":\"resource\",\"resource\":{\"blob\":\"AA==\"}}]"), false, false, true},
					{TEXT("embedded blob null uri"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":null,\"blob\":\"AA==\"}}]"), false, false, true},
					{TEXT("embedded blob boolean uri"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":false,\"blob\":\"AA==\"}}]"), false, false, true},
					{TEXT("embedded blob number uri"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":42,\"blob\":\"AA==\"}}]"), false, false, true},
					{TEXT("embedded blob array uri"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":[],\"blob\":\"AA==\"}}]"), false, false, true},
					{TEXT("embedded blob object uri"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":{},\"blob\":\"AA==\"}}]"), false, false, true},
					{TEXT("embedded blob invalid encoding"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":\"!!!!\"}}]"), false, false, true},
					{TEXT("embedded blob missing blob"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\"}}]"), false, false, true},
					{TEXT("embedded blob null blob"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":null}}]"), false, false, true},
					{TEXT("embedded blob boolean blob"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":false}}]"), false, false, true},
					{TEXT("embedded blob number blob"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":42}}]"), false, false, true},
					{TEXT("embedded blob array blob"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":[]}}]"), false, false, true},
					{TEXT("embedded blob object blob"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":{}}}]"), false, false, true},
					{TEXT("embedded blob missing mimeType"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":\"AA==\"}}]"), true, false, true},
					{TEXT("embedded blob null mimeType"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":\"AA==\",\"mimeType\":null}}]"), false, false, true},
					{TEXT("embedded blob boolean mimeType"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":\"AA==\",\"mimeType\":false}}]"), false, false, true},
					{TEXT("embedded blob number mimeType"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":\"AA==\",\"mimeType\":42}}]"), false, false, true},
					{TEXT("embedded blob array mimeType"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":\"AA==\",\"mimeType\":[]}}]"), false, false, true},
					{TEXT("embedded blob object mimeType"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":\"AA==\",\"mimeType\":{}}}]"), false, false, true},
					{TEXT("embedded complete blob fields"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":\"AA==\",\"mimeType\":\"application/octet-stream\"}}]"), true, false, true},
					{TEXT("embedded empty blob"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":\"\"}}]"), true, false, true},
					{TEXT("embedded both content alternatives"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\",\"blob\":\"AA==\"}}]"), true, false, true},
					{TEXT("embedded text alternative with unrelated invalid blob"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"text\":\"value\",\"blob\":false}}]"), true, false, true},
					{TEXT("embedded blob alternative with unrelated invalid text"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":\"AA==\",\"text\":false}}]"), true, false, true},
					{TEXT("embedded neither valid alternative"), TEXT("[{\"type\":\"resource\",\"resource\":{\"uri\":\"test://embedded\",\"blob\":false,\"text\":false}}]"), false, false, true},
				};
				for (const FContentBoundaryCase& Case : Cases)
				{
					for (const bool bWithProgress : {false, true})
					{
						Tests::RunTestCase(*this, FString::Printf(TEXT("%s %s progress"), Case.Name, bWithProgress ? TEXT("with") : TEXT("without")), [this, Version, Case, bWithProgress]()
						{
							const bool bValid = Case.bValid && (Version != EProtocolVersion::Version2024_11_05 || Case.bValidIn2024_11_05);
							TSharedPtr<FJsonObject> Input;
							const FString InputJson = Case.Json[0] == '\0' ? TEXT("{}") : FString::Printf(TEXT("{\"content\":%s}"), Case.Json);
							if (!TestTrue("The boundary fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(InputJson), Input))) { return; }
							if (!Input.IsValid()) { return; }
							Input->SetBoolField(TEXT("isError"), Case.bToolError);
							const TSharedRef<FJsonObject> UserData = MakeShared<FJsonObject>();
							UserData->SetStringField(TEXT("type"), TEXT("text"));
							UserData->SetNumberField(TEXT("text"), 42);
							Input->SetObjectField(TEXT("structuredContent"), UserData);
							FString OriginalJson;
							TestTrue("The producer result serializes", FJsonSerializer::Serialize(Input.ToSharedRef(), TJsonWriterFactory<>::Create(&OriginalJson)));
							const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
							Tool->Name = TEXT("content_boundary_probe");
							Tool->RunFunction = [Input](const TSharedPtr<FJsonObject>&) { return FModelContextProtocolToolResult(Input); };
							IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
							if (!TestTrue("The content producer registers", Module.AddTool(Tool))) { return; }
							ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
							FModelContextProtocolServer Server;
							TSharedPtr<FModelContextProtocolSession> Session;
							if (Version != EProtocolVersion::Version2026_07_28)
							{
								Session = FServerAccessor::AddInitializedSession(Server, TEXT("content-boundary-session"), Version);
							}
							const bool bStreaming = bWithProgress;
							TArray<TUniquePtr<FHttpServerResponse>> Responses;
							const int32 UnfinishedBefore = FServerAccessor::GetUnfinishedToolInvocationCount();
							TestTrue("The content producer call is handled", FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueString>(TEXT("content-boundary")), Tool->Name, FHttpServerRequest(), nullptr, [&Responses](TUniquePtr<FHttpServerResponse>&& Response) { Responses.Add(MoveTemp(Response)); }, bWithProgress));
							TestTrue("The content producer ran", Tool->bRunCalled);
							TestEqual("The content result releases its invocation", FServerAccessor::GetUnfinishedToolInvocationCount(), UnfinishedBefore);
							FString CurrentJson;
							TestTrue("The producer result still serializes", FJsonSerializer::Serialize(Input.ToSharedRef(), TJsonWriterFactory<>::Create(&CurrentJson)));
							TestEqual("The producer result remains unchanged", CurrentJson, OriginalJson);
							if (!TestEqual("The content call writes one response", Responses.Num(), 1)) { return; }
							if (!Responses[0].IsValid()) { AddError(TEXT("The content completion response is null")); return; }
							const FHttpServerResponse& Response = *Responses[0];
							TestEqual("The content call uses the selected response path", Response.StreamingBodyQueue.IsValid(), bStreaming);
							TestEqual("Content validity sets the HTTP status", Response.Code, bValid || bStreaming ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::ServerError);
							const TArray<FString> Events = FServerAccessor::DrainStreamingBody(Response.StreamingBodyQueue);
							FString Body = bStreaming ? (Events.IsEmpty() ? FString() : Events.Last()) : FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response.Body.GetData()), Response.Body.Num()));
							if (!TestFalse("The content completion has a body", Body.IsEmpty())) { return; }
							if (bStreaming)
							{
								TestTrue("The content stream opens with an empty body", Response.Body.IsEmpty());
								TestEqual("The content stream holds the opening comment and the result", Events.Num(), 2);
								TestTrue("The content completion closes the stream", Response.StreamingBodyComplete.IsValid() && Response.StreamingBodyComplete->Load());
								if (!TestTrue("The content completion is an SSE event", Body.RemoveFromStart(TEXT("event: message\r\ndata: "), ESearchCase::CaseSensitive))) { return; }
								if (!TestTrue("The content event has its delimiter", Body.RemoveFromEnd(TEXT("\r\n\r\n"), ESearchCase::CaseSensitive))) { return; }
							}
							TSharedPtr<FJsonObject> Envelope;
							if (!TestTrue("The content completion is JSON", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Envelope))) { return; }
							if (!Envelope.IsValid()) { return; }
							TestEqual("The content response keeps the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("content-boundary")));
							TestEqual("The content response keeps JSON-RPC", Envelope->GetStringField(TEXT("jsonrpc")), FString(TEXT("2.0")));
							if (bValid)
							{
								TestFalse("Valid content has no protocol error", Envelope->HasField(TEXT("error")));
								const TSharedPtr<FJsonObject>* Result = nullptr;
								TestTrue("Valid content has a result", Envelope->TryGetObjectField(TEXT("result"), Result));
								if (Result == nullptr || !Result->IsValid()) { return; }
								TestEqual("Valid content preserves the tool error flag", (*Result)->GetBoolField(TEXT("isError")), Case.bToolError);
								const TSharedPtr<FJsonValue> ReturnedContent = (*Result)->TryGetField(TEXT("content"));
								const TSharedPtr<FJsonValue> ReturnedUserData = (*Result)->TryGetField(TEXT("structuredContent"));
								TestTrue("Valid content retains content", ReturnedContent.IsValid());
								TestTrue("Valid content retains structured data", ReturnedUserData.IsValid());
								if (!ReturnedContent.IsValid() || !ReturnedUserData.IsValid()) { return; }
								TestTrue("Valid content preserves content", FJsonValue::CompareEqual(*Input->TryGetField(TEXT("content")), *ReturnedContent));
								TestTrue("Text-like user data remains uninterpreted", FJsonValue::CompareEqual(*Input->TryGetField(TEXT("structuredContent")), *ReturnedUserData));
							}
							else
							{
								TestFalse("Invalid content has no partial result", Envelope->HasField(TEXT("result")));
								const TSharedPtr<FJsonObject>* Error = nullptr;
								TestTrue("Invalid content has a protocol error", Envelope->TryGetObjectField(TEXT("error"), Error));
								if (Error == nullptr || !Error->IsValid()) { return; }
								TestEqual("Invalid content is an internal producer error", (*Error)->GetNumberField(TEXT("code")), -32603.0);
							}
						});
					}
				}
			});

			It("TextContentValues", [this, Version]()
			{
				struct FTextContentCase
				{
					const TCHAR* Name;
					const TCHAR* Json;
					bool bValid;
					bool bToolError = false;
				};
				const FTextContentCase Cases[] = {
					{TEXT("missing text"), TEXT(""), false},
					{TEXT("null text"), TEXT("null"), false},
					{TEXT("false text"), TEXT("false"), false},
					{TEXT("true text"), TEXT("true"), false},
					{TEXT("number text"), TEXT("42"), false},
					{TEXT("array text"), TEXT("[]"), false},
					{TEXT("object text"), TEXT("{}"), false},
					{TEXT("empty text"), TEXT("\"\""), true},
					{TEXT("ordinary text"), TEXT("\"producer-text\""), true},
					{TEXT("tool error text"), TEXT("\"tool-failed\""), true, true},
					{TEXT("tool error boolean"), TEXT("false"), false, true},
				};
				for (const FTextContentCase& Case : Cases)
				{
					for (const bool bWithProgress : {false, true})
					{
						Tests::RunTestCase(*this, FString::Printf(TEXT("%s %s progress"), Case.Name, bWithProgress ? TEXT("with") : TEXT("without")), [this, Version, Case, bWithProgress]()
						{
							TSharedPtr<FJsonObject> Content;
							const FString ContentJson = Case.Json[0] == '\0' ? TEXT("{\"type\":\"text\"}") : FString::Printf(TEXT("{\"type\":\"text\",\"text\":%s}"), Case.Json);
							if (!TestTrue("The text fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ContentJson), Content))) { return; }
							if (!Content.IsValid()) { return; }
							const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
							Input->SetArrayField(TEXT("content"), {MakeShared<FJsonValueObject>(Content)});
							Input->SetBoolField(TEXT("isError"), Case.bToolError);
							const TSharedRef<FJsonObject> UserData = MakeShared<FJsonObject>();
							UserData->SetStringField(TEXT("type"), TEXT("text"));
							UserData->SetNumberField(TEXT("text"), 42);
							Input->SetObjectField(TEXT("structuredContent"), UserData);
							FString OriginalJson;
							TestTrue("The producer result serializes", FJsonSerializer::Serialize(Input, TJsonWriterFactory<>::Create(&OriginalJson)));
							const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
							Tool->Name = TEXT("text_content_probe");
							Tool->RunFunction = [Input](const TSharedPtr<FJsonObject>&) { return FModelContextProtocolToolResult(Input); };
							IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
							if (!TestTrue("The text producer registers", Module.AddTool(Tool))) { return; }
							ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
							FModelContextProtocolServer Server;
							TSharedPtr<FModelContextProtocolSession> Session;
							if (Version != EProtocolVersion::Version2026_07_28)
							{
								Session = FServerAccessor::AddInitializedSession(Server, TEXT("text-content-session"), Version);
							}
							const bool bStreaming = bWithProgress;
							TArray<TUniquePtr<FHttpServerResponse>> Responses;
							const int32 UnfinishedBefore = FServerAccessor::GetUnfinishedToolInvocationCount();
							TestTrue("The text producer call is handled", FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueString>(TEXT("text-content")), Tool->Name, FHttpServerRequest(), nullptr, [&Responses](TUniquePtr<FHttpServerResponse>&& Response) { Responses.Add(MoveTemp(Response)); }, bWithProgress));
							TestTrue("The text producer ran", Tool->bRunCalled);
							TestEqual("The text result releases its invocation", FServerAccessor::GetUnfinishedToolInvocationCount(), UnfinishedBefore);
							FString CurrentJson;
							TestTrue("The producer result still serializes", FJsonSerializer::Serialize(Input, TJsonWriterFactory<>::Create(&CurrentJson)));
							TestEqual("The producer result remains unchanged", CurrentJson, OriginalJson);
							if (!TestEqual("The text call writes one response", Responses.Num(), 1)) { return; }
							if (!Responses[0].IsValid()) { AddError(TEXT("The text completion response is null")); return; }
							const FHttpServerResponse& Response = *Responses[0];
							TestEqual("The text call uses the selected response path", Response.StreamingBodyQueue.IsValid(), bStreaming);
							TestEqual("Text validity sets the HTTP status", Response.Code, Case.bValid || bStreaming ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::ServerError);
							const TArray<FString> Events = FServerAccessor::DrainStreamingBody(Response.StreamingBodyQueue);
							FString Body = bStreaming ? (Events.IsEmpty() ? FString() : Events.Last()) : FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response.Body.GetData()), Response.Body.Num()));
							if (!TestFalse("The text completion has a body", Body.IsEmpty())) { return; }
							if (bStreaming)
							{
								TestTrue("The text stream opens with an empty body", Response.Body.IsEmpty());
								TestEqual("The text stream holds the opening comment and the result", Events.Num(), 2);
								TestTrue("The text completion closes the stream", Response.StreamingBodyComplete.IsValid() && Response.StreamingBodyComplete->Load());
								if (!TestTrue("The text completion is an SSE event", Body.RemoveFromStart(TEXT("event: message\r\ndata: "), ESearchCase::CaseSensitive))) { return; }
								if (!TestTrue("The text event has its delimiter", Body.RemoveFromEnd(TEXT("\r\n\r\n"), ESearchCase::CaseSensitive))) { return; }
							}
							TSharedPtr<FJsonObject> Envelope;
							if (!TestTrue("The text completion is JSON", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Envelope))) { return; }
							if (!Envelope.IsValid()) { return; }
							TestEqual("The text response keeps the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("text-content")));
							TestEqual("The text response keeps JSON-RPC", Envelope->GetStringField(TEXT("jsonrpc")), FString(TEXT("2.0")));
							if (Case.bValid)
							{
								TestFalse("Valid text has no protocol error", Envelope->HasField(TEXT("error")));
								const TSharedPtr<FJsonObject>* Result = nullptr;
								TestTrue("Valid text has a result", Envelope->TryGetObjectField(TEXT("result"), Result));
								if (Result == nullptr || !Result->IsValid()) { return; }
								TestEqual("Valid text preserves the tool error flag", (*Result)->GetBoolField(TEXT("isError")), Case.bToolError);
								const TSharedPtr<FJsonValue> ReturnedContent = (*Result)->TryGetField(TEXT("content"));
								const TSharedPtr<FJsonValue> ReturnedUserData = (*Result)->TryGetField(TEXT("structuredContent"));
								TestTrue("Valid text retains content", ReturnedContent.IsValid());
								TestTrue("Valid text retains structured data", ReturnedUserData.IsValid());
								if (!ReturnedContent.IsValid() || !ReturnedUserData.IsValid()) { return; }
								TestTrue("Valid text preserves content", FJsonValue::CompareEqual(*Input->TryGetField(TEXT("content")), *ReturnedContent));
								TestTrue("Text-like user data remains uninterpreted", FJsonValue::CompareEqual(*Input->TryGetField(TEXT("structuredContent")), *ReturnedUserData));
							}
							else
							{
								TestFalse("Invalid text has no partial result", Envelope->HasField(TEXT("result")));
								const TSharedPtr<FJsonObject>* Error = nullptr;
								TestTrue("Invalid text has a protocol error", Envelope->TryGetObjectField(TEXT("error"), Error));
								if (Error == nullptr || !Error->IsValid()) { return; }
								TestEqual("Invalid text is an internal producer error", (*Error)->GetNumberField(TEXT("code")), -32603.0);
							}
						});
					}
				}
			});

#if !NO_LOGGING
			It("PayloadLogging", [this, Version]()
			{
				for (const bool bValid : {true, false})
				{
					for (const bool bWithProgress : {false, true})
					{
						Tests::RunTestCase(*this, FString::Printf(TEXT("%s %s progress"), bValid ? TEXT("omits valid payload metadata from logs") : TEXT("rejects null metadata"), bWithProgress ? TEXT("with") : TEXT("without")), [this, Version, bValid, bWithProgress]()
						{
							const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
							const TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
							Metadata->SetStringField(TEXT("com.example/custom"), TEXT("producer-metadata"));
							if (bValid)
							{
								Input->SetObjectField(TEXT("_meta"), Metadata);
							}
							else
							{
								Input->SetField(TEXT("_meta"), nullptr);
							}
							const TSharedRef<FJsonObject> Content = MakeShared<FJsonObject>();
							Content->SetStringField(TEXT("type"), TEXT("text"));
							Content->SetStringField(TEXT("text"), TEXT("sensitive-result-U0VDUkVU"));
							Input->SetArrayField(TEXT("content"), {MakeShared<FJsonValueObject>(Content)});
							const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
							Tool->Name = TEXT("debug_serialization_probe");
							Tool->RunFunction = [Input](const TSharedPtr<FJsonObject>&) { return FModelContextProtocolToolResult(Input); };
							const TSharedRef<FJsonObject> Arguments = MakeShared<FJsonObject>();
							Arguments->SetStringField(TEXT("value"), TEXT("sensitive-argument-QUJDREVGRw=="));
							IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
							if (!TestTrue("The debug producer registers", Module.AddTool(Tool))) { return; }
							ON_SCOPE_EXIT { Module.RemoveTool(Tool); };
							FModelContextProtocolServer Server;
							TSharedPtr<FModelContextProtocolSession> Session;
							if (Version != EProtocolVersion::Version2026_07_28)
							{
								Session = FServerAccessor::AddInitializedSession(Server, TEXT("debug-serialization-session"), Version);
							}
							const bool bStreaming = bWithProgress;
							TArray<TUniquePtr<FHttpServerResponse>> Responses;
							FStringOutputDevice LogOutput;
							const int32 UnfinishedBefore = FServerAccessor::GetUnfinishedToolInvocationCount();
							{
								FLogScopedVerbosityOverride VerbosityOverride(&LogModelContextProtocol, ELogVerbosity::VeryVerbose);
								GLog->AddOutputDevice(&LogOutput);
								ON_SCOPE_EXIT { GLog->RemoveOutputDevice(&LogOutput); };
								TestTrue("VeryVerbose logging is active", UE_LOG_ACTIVE(LogModelContextProtocol, VeryVerbose));
								TestTrue("The debug producer call is handled", FServerAccessor::RunToolCall(Server, Session, MakeShared<FJsonValueString>(TEXT("debug-serialization")), Tool->Name, FHttpServerRequest(), Arguments, [&Responses](TUniquePtr<FHttpServerResponse>&& Response) { Responses.Add(MoveTemp(Response)); }, bWithProgress));
								GLog->FlushThreadedLogs();
							}
							TestTrue("The debug producer ran", Tool->bRunCalled);
							TestEqual("The result releases its invocation", FServerAccessor::GetUnfinishedToolInvocationCount(), UnfinishedBefore);
							TestFalse("The log excludes tool arguments", LogOutput.Contains(TEXT("sensitive-argument-QUJDREVGRw==")));
							TestFalse("The log excludes tool results", LogOutput.Contains(TEXT("sensitive-result-U0VDUkVU")));
							TestEqual("The producer result keeps its fields", Input->Values.Num(), 2);
							const FStringView MetadataField = TEXT("_meta");
							const TSharedPtr<FJsonValue>* RetainedMetadata = Input->Values.FindByHash(GetTypeHash(MetadataField), MetadataField);
							if (!TestNotNull("The producer keeps its metadata entry", RetainedMetadata)) { return; }
							TestEqual("The producer metadata pointer remains unchanged", RetainedMetadata->IsValid(), bValid);
							TestEqual("The producer content remains unchanged", Content->GetStringField(TEXT("text")), FString(TEXT("sensitive-result-U0VDUkVU")));
							if (!TestEqual("The call writes one response", Responses.Num(), 1)) { return; }
							if (!TestNotNull("The response exists", Responses[0].Get())) { return; }
							const FHttpServerResponse& Response = *Responses[0];
							TestEqual("The call uses the selected response path", Response.StreamingBodyQueue.IsValid(), bStreaming);
							TestEqual("The response has the expected HTTP status", Response.Code, bValid || bStreaming ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::ServerError);
							const TArray<FString> Events = FServerAccessor::DrainStreamingBody(Response.StreamingBodyQueue);
							FString Body = bStreaming ? (Events.IsEmpty() ? FString() : Events.Last()) : FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response.Body.GetData()), Response.Body.Num()));
							if (!TestFalse("The final response has a body", Body.IsEmpty())) { return; }
							if (bStreaming)
							{
								TestTrue("The opening write has an empty body", Response.Body.IsEmpty());
								TestEqual("The stream holds the opening comment and the result", Events.Num(), 2);
								TestTrue("The result closes the stream", Response.StreamingBodyComplete.IsValid() && Response.StreamingBodyComplete->Load());
								if (!TestTrue("The final body is an SSE event", Body.RemoveFromStart(TEXT("event: message\r\ndata: "), ESearchCase::CaseSensitive))) { return; }
								if (!TestTrue("The final event has its delimiter", Body.RemoveFromEnd(TEXT("\r\n\r\n"), ESearchCase::CaseSensitive))) { return; }
							}
							TSharedPtr<FJsonObject> Envelope;
							if (!TestTrue("The final response is valid JSON", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Envelope))) { return; }
							if (!Envelope.IsValid()) { return; }
							TestEqual("The final response keeps the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("debug-serialization")));
							TestEqual("The final response keeps JSON-RPC", Envelope->GetStringField(TEXT("jsonrpc")), FString(TEXT("2.0")));
							if (bValid)
							{
								TestFalse("Valid output has no error", Envelope->HasField(TEXT("error")));
								const TSharedPtr<FJsonObject>* Result = nullptr;
								if (!TestTrue("The response contains a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
								TestEqual("The response keeps producer metadata", (*Result)->GetObjectField(TEXT("_meta"))->GetStringField(TEXT("com.example/custom")), FString(TEXT("producer-metadata")));
								TestTrue("The response keeps producer content", FJsonValue::CompareEqual(*Input->TryGetField(TEXT("content")), *(*Result)->TryGetField(TEXT("content"))));
								TestTrue("The producer keeps its original metadata object", (*RetainedMetadata)->AsObject() == Metadata);
								TestEqual("The producer metadata keeps its fields", Metadata->Values.Num(), 1);
							}
							else
							{
								TestFalse("Invalid output has no result", Envelope->HasField(TEXT("result")));
								const TSharedPtr<FJsonObject>* Error = nullptr;
								if (!TestTrue("The producer error exists", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
								TestEqual("Invalid producer output is an internal error", (*Error)->GetNumberField(TEXT("code")), -32603.0);
							}
						});
					}
				}
			});
#endif

			It("TraceMetadata", [this, Version]()
			{
				struct FTraceMetadataCase
				{
					const TCHAR* Name;
					const TCHAR* Key;
					FString Json;
					bool bValid;
				};
				const FTraceMetadataCase Cases[] = {
					{TEXT("traceparent null"), TEXT("traceparent"), TEXT("null"), false},
					{TEXT("traceparent number"), TEXT("traceparent"), TEXT("1"), false},
					{TEXT("traceparent boolean"), TEXT("traceparent"), TEXT("false"), false},
					{TEXT("traceparent array"), TEXT("traceparent"), TEXT("[]"), false},
					{TEXT("traceparent object"), TEXT("traceparent"), TEXT("{}"), false},
					{TEXT("tracestate null"), TEXT("tracestate"), TEXT("null"), false},
					{TEXT("tracestate number"), TEXT("tracestate"), TEXT("1"), false},
					{TEXT("tracestate boolean"), TEXT("tracestate"), TEXT("false"), false},
					{TEXT("tracestate array"), TEXT("tracestate"), TEXT("[]"), false},
					{TEXT("tracestate object"), TEXT("tracestate"), TEXT("{}"), false},
					{TEXT("baggage null"), TEXT("baggage"), TEXT("null"), false},
					{TEXT("baggage number"), TEXT("baggage"), TEXT("1"), false},
					{TEXT("baggage boolean"), TEXT("baggage"), TEXT("false"), false},
					{TEXT("baggage array"), TEXT("baggage"), TEXT("[]"), false},
					{TEXT("baggage object"), TEXT("baggage"), TEXT("{}"), false},
					{TEXT("traceparent sampled"), TEXT("traceparent"), TEXT("\"00-0af7651916cd43dd8448eb211c80319c-00f067aa0ba902b7-01\""), true},
					{TEXT("traceparent unsampled"), TEXT("traceparent"), TEXT("\"00-0af7651916cd43dd8448eb211c80319c-00f067aa0ba902b7-00\""), true},
					{TEXT("traceparent opaque flag bits"), TEXT("traceparent"), TEXT("\"00-0af7651916cd43dd8448eb211c80319c-00f067aa0ba902b7-03\""), true},
					{TEXT("traceparent future prefix"), TEXT("traceparent"), TEXT("\"01-0af7651916cd43dd8448eb211c80319c-00f067aa0ba902b7-01\""), true},
					{TEXT("traceparent future extension"), TEXT("traceparent"), TEXT("\"01-0af7651916cd43dd8448eb211c80319c-00f067aa0ba902b7-01-opaque\""), true},
					{TEXT("traceparent empty"), TEXT("traceparent"), TEXT("\"\""), false},
					{TEXT("traceparent short"), TEXT("traceparent"), TEXT("\"00-0af7651916cd43dd8448eb211c80319c-00f067aa0ba902b7-0\""), false},
					{TEXT("traceparent extra version zero field"), TEXT("traceparent"), TEXT("\"00-0af7651916cd43dd8448eb211c80319c-00f067aa0ba902b7-01-extra\""), false},
					{TEXT("traceparent forbidden version"), TEXT("traceparent"), TEXT("\"ff-0af7651916cd43dd8448eb211c80319c-00f067aa0ba902b7-01\""), false},
					{TEXT("traceparent uppercase version"), TEXT("traceparent"), TEXT("\"0A-0af7651916cd43dd8448eb211c80319c-00f067aa0ba902b7-01\""), false},
					{TEXT("traceparent uppercase trace ID"), TEXT("traceparent"), TEXT("\"00-0AF7651916CD43DD8448EB211C80319C-00f067aa0ba902b7-01\""), false},
					{TEXT("traceparent zero trace ID"), TEXT("traceparent"), TEXT("\"00-00000000000000000000000000000000-00f067aa0ba902b7-01\""), false},
					{TEXT("traceparent zero parent ID"), TEXT("traceparent"), TEXT("\"00-0af7651916cd43dd8448eb211c80319c-0000000000000000-01\""), false},
					{TEXT("traceparent wrong separator"), TEXT("traceparent"), TEXT("\"00-0af7651916cd43dd8448eb211c80319c:00f067aa0ba902b7-01\""), false},
					{TEXT("traceparent invalid flags"), TEXT("traceparent"), TEXT("\"00-0af7651916cd43dd8448eb211c80319c-00f067aa0ba902b7-gg\""), false},
					{TEXT("traceparent future missing separator"), TEXT("traceparent"), TEXT("\"01-0af7651916cd43dd8448eb211c80319c-00f067aa0ba902b7-01extra\""), false},
					{TEXT("tracestate empty"), TEXT("tracestate"), TEXT("\"\""), true},
					{TEXT("tracestate whitespace"), TEXT("tracestate"), TEXT("\" \\t \""), true},
					{TEXT("tracestate simple key"), TEXT("tracestate"), TEXT("\"vendor=value\""), true},
					{TEXT("tracestate tenant key"), TEXT("tracestate"), TEXT("\"1tenant@system=value\""), true},
					{TEXT("tracestate empty members"), TEXT("tracestate"), TEXT("\",vendor=value,,other=second,\""), true},
					{TEXT("tracestate interior value space"), TEXT("tracestate"), TEXT("\"vendor=two words\""), true},
					{TEXT("tracestate beyond 512 characters"), TEXT("tracestate"), TEXT("\"a=") + FString::ChrN(256, TEXT('x')) + TEXT(",b=") + FString::ChrN(256, TEXT('y')) + TEXT("\""), true},
					{TEXT("tracestate 32 members"), TEXT("tracestate"), TEXT("\"v0=x,v1=x,v2=x,v3=x,v4=x,v5=x,v6=x,v7=x,v8=x,v9=x,v10=x,v11=x,v12=x,v13=x,v14=x,v15=x,v16=x,v17=x,v18=x,v19=x,v20=x,v21=x,v22=x,v23=x,v24=x,v25=x,v26=x,v27=x,v28=x,v29=x,v30=x,v31=x\""), true},
					{TEXT("tracestate 32 members with empty members"), TEXT("tracestate"), TEXT("\",v0=x,v1=x,v2=x,v3=x,v4=x,v5=x,v6=x,v7=x,v8=x,v9=x,v10=x,v11=x,v12=x,v13=x,v14=x,v15=x,v16=x,v17=x,v18=x,v19=x,v20=x,v21=x,v22=x,v23=x,v24=x,v25=x,v26=x,v27=x,v28=x,v29=x,v30=x,v31=x,,,\""), true},
					{TEXT("tracestate 32 members with whitespace members"), TEXT("tracestate"), TEXT("\" ,v0=x,v1=x,v2=x,v3=x,v4=x,v5=x,v6=x,v7=x,v8=x,v9=x,v10=x,v11=x,v12=x,v13=x,v14=x,v15=x,v16=x,v17=x,v18=x,v19=x,v20=x,v21=x,v22=x,v23=x,v24=x,v25=x,v26=x,v27=x,v28=x,v29=x,v30=x,v31=x, \\t ,\""), true},
					{TEXT("tracestate only empty members beyond 32 separators"), TEXT("tracestate"), TEXT("\",,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,\""), true},
					{TEXT("tracestate 33 members with empty members"), TEXT("tracestate"), TEXT("\",v0=x,v1=x,v2=x,v3=x,v4=x,v5=x,v6=x,v7=x,v8=x,v9=x,v10=x,v11=x,v12=x,v13=x,v14=x,v15=x,v16=x,v17=x,v18=x,v19=x,v20=x,v21=x,v22=x,v23=x,v24=x,v25=x,v26=x,v27=x,v28=x,v29=x,v30=x,v31=x,,v32=x,\""), false},
					{TEXT("tracestate 33 members"), TEXT("tracestate"), TEXT("\"v0=x,v1=x,v2=x,v3=x,v4=x,v5=x,v6=x,v7=x,v8=x,v9=x,v10=x,v11=x,v12=x,v13=x,v14=x,v15=x,v16=x,v17=x,v18=x,v19=x,v20=x,v21=x,v22=x,v23=x,v24=x,v25=x,v26=x,v27=x,v28=x,v29=x,v30=x,v31=x,v32=x\""), false},
					{TEXT("tracestate missing equals"), TEXT("tracestate"), TEXT("\"vendor\""), false},
					{TEXT("tracestate empty key"), TEXT("tracestate"), TEXT("\"=value\""), false},
					{TEXT("tracestate empty value"), TEXT("tracestate"), TEXT("\"vendor=\""), false},
					{TEXT("tracestate digit simple key"), TEXT("tracestate"), TEXT("\"1vendor=value\""), false},
					{TEXT("tracestate uppercase key"), TEXT("tracestate"), TEXT("\"Vendor=value\""), false},
					{TEXT("tracestate long simple key"), TEXT("tracestate"), TEXT("\"") + FString::ChrN(257, TEXT('v')) + TEXT("=value\""), false},
					{TEXT("tracestate long tenant"), TEXT("tracestate"), TEXT("\"") + FString::ChrN(242, TEXT('v')) + TEXT("@system=value\""), false},
					{TEXT("tracestate long system"), TEXT("tracestate"), TEXT("\"tenant@sssssssssssssss=value\""), false},
					{TEXT("tracestate long value"), TEXT("tracestate"), TEXT("\"vendor=") + FString::ChrN(257, TEXT('x')) + TEXT("\""), false},
					{TEXT("tracestate duplicate key"), TEXT("tracestate"), TEXT("\"vendor=first,vendor=second\""), false},
					{TEXT("tracestate interior tab"), TEXT("tracestate"), TEXT("\"vendor=two\\twords\""), false},
					{TEXT("tracestate extra equals"), TEXT("tracestate"), TEXT("\"vendor=a=b\""), false},
					{TEXT("tracestate newline"), TEXT("tracestate"), TEXT("\"vendor=value\\n\""), false},
					{TEXT("baggage simple member"), TEXT("baggage"), TEXT("\"key=value\""), true},
					{TEXT("baggage empty value"), TEXT("baggage"), TEXT("\"key=\""), true},
					{TEXT("baggage duplicate keys"), TEXT("baggage"), TEXT("\"key=first,key=second\""), true},
					{TEXT("baggage equals in value"), TEXT("baggage"), TEXT("\"key=a=b=c\""), true},
					{TEXT("baggage properties"), TEXT("baggage"), TEXT("\"key = value ; flag ; property = other\""), true},
					{TEXT("baggage percent encoding"), TEXT("baggage"), TEXT("\"key=%20%25%C3%A9\""), true},
					{TEXT("baggage encoded non UTF8 octet"), TEXT("baggage"), TEXT("\"key=%FF\""), true},
					{TEXT("baggage percent in key"), TEXT("baggage"), TEXT("\"key%=value\""), true},
					{TEXT("baggage 65 members"), TEXT("baggage"), TEXT("\"k0=v,k1=v,k2=v,k3=v,k4=v,k5=v,k6=v,k7=v,k8=v,k9=v,k10=v,k11=v,k12=v,k13=v,k14=v,k15=v,k16=v,k17=v,k18=v,k19=v,k20=v,k21=v,k22=v,k23=v,k24=v,k25=v,k26=v,k27=v,k28=v,k29=v,k30=v,k31=v,k32=v,k33=v,k34=v,k35=v,k36=v,k37=v,k38=v,k39=v,k40=v,k41=v,k42=v,k43=v,k44=v,k45=v,k46=v,k47=v,k48=v,k49=v,k50=v,k51=v,k52=v,k53=v,k54=v,k55=v,k56=v,k57=v,k58=v,k59=v,k60=v,k61=v,k62=v,k63=v,k64=v\""), true},
					{TEXT("baggage beyond 8192 bytes"), TEXT("baggage"), TEXT("\"key=") + FString::ChrN(8193, TEXT('v')) + TEXT("\""), true},
					{TEXT("baggage 180 members"), TEXT("baggage"), TEXT("\"k0=v,k1=v,k2=v,k3=v,k4=v,k5=v,k6=v,k7=v,k8=v,k9=v,k10=v,k11=v,k12=v,k13=v,k14=v,k15=v,k16=v,k17=v,k18=v,k19=v,k20=v,k21=v,k22=v,k23=v,k24=v,k25=v,k26=v,k27=v,k28=v,k29=v,k30=v,k31=v,k32=v,k33=v,k34=v,k35=v,k36=v,k37=v,k38=v,k39=v,k40=v,k41=v,k42=v,k43=v,k44=v,k45=v,k46=v,k47=v,k48=v,k49=v,k50=v,k51=v,k52=v,k53=v,k54=v,k55=v,k56=v,k57=v,k58=v,k59=v,k60=v,k61=v,k62=v,k63=v,k64=v,k65=v,k66=v,k67=v,k68=v,k69=v,k70=v,k71=v,k72=v,k73=v,k74=v,k75=v,k76=v,k77=v,k78=v,k79=v,k80=v,k81=v,k82=v,k83=v,k84=v,k85=v,k86=v,k87=v,k88=v,k89=v,k90=v,k91=v,k92=v,k93=v,k94=v,k95=v,k96=v,k97=v,k98=v,k99=v,k100=v,k101=v,k102=v,k103=v,k104=v,k105=v,k106=v,k107=v,k108=v,k109=v,k110=v,k111=v,k112=v,k113=v,k114=v,k115=v,k116=v,k117=v,k118=v,k119=v,k120=v,k121=v,k122=v,k123=v,k124=v,k125=v,k126=v,k127=v,k128=v,k129=v,k130=v,k131=v,k132=v,k133=v,k134=v,k135=v,k136=v,k137=v,k138=v,k139=v,k140=v,k141=v,k142=v,k143=v,k144=v,k145=v,k146=v,k147=v,k148=v,k149=v,k150=v,k151=v,k152=v,k153=v,k154=v,k155=v,k156=v,k157=v,k158=v,k159=v,k160=v,k161=v,k162=v,k163=v,k164=v,k165=v,k166=v,k167=v,k168=v,k169=v,k170=v,k171=v,k172=v,k173=v,k174=v,k175=v,k176=v,k177=v,k178=v,k179=v\""), true},
					{TEXT("baggage 181 members"), TEXT("baggage"), TEXT("\"k0=v,k1=v,k2=v,k3=v,k4=v,k5=v,k6=v,k7=v,k8=v,k9=v,k10=v,k11=v,k12=v,k13=v,k14=v,k15=v,k16=v,k17=v,k18=v,k19=v,k20=v,k21=v,k22=v,k23=v,k24=v,k25=v,k26=v,k27=v,k28=v,k29=v,k30=v,k31=v,k32=v,k33=v,k34=v,k35=v,k36=v,k37=v,k38=v,k39=v,k40=v,k41=v,k42=v,k43=v,k44=v,k45=v,k46=v,k47=v,k48=v,k49=v,k50=v,k51=v,k52=v,k53=v,k54=v,k55=v,k56=v,k57=v,k58=v,k59=v,k60=v,k61=v,k62=v,k63=v,k64=v,k65=v,k66=v,k67=v,k68=v,k69=v,k70=v,k71=v,k72=v,k73=v,k74=v,k75=v,k76=v,k77=v,k78=v,k79=v,k80=v,k81=v,k82=v,k83=v,k84=v,k85=v,k86=v,k87=v,k88=v,k89=v,k90=v,k91=v,k92=v,k93=v,k94=v,k95=v,k96=v,k97=v,k98=v,k99=v,k100=v,k101=v,k102=v,k103=v,k104=v,k105=v,k106=v,k107=v,k108=v,k109=v,k110=v,k111=v,k112=v,k113=v,k114=v,k115=v,k116=v,k117=v,k118=v,k119=v,k120=v,k121=v,k122=v,k123=v,k124=v,k125=v,k126=v,k127=v,k128=v,k129=v,k130=v,k131=v,k132=v,k133=v,k134=v,k135=v,k136=v,k137=v,k138=v,k139=v,k140=v,k141=v,k142=v,k143=v,k144=v,k145=v,k146=v,k147=v,k148=v,k149=v,k150=v,k151=v,k152=v,k153=v,k154=v,k155=v,k156=v,k157=v,k158=v,k159=v,k160=v,k161=v,k162=v,k163=v,k164=v,k165=v,k166=v,k167=v,k168=v,k169=v,k170=v,k171=v,k172=v,k173=v,k174=v,k175=v,k176=v,k177=v,k178=v,k179=v,k180=v\""), false},
					{TEXT("baggage empty"), TEXT("baggage"), TEXT("\"\""), false},
					{TEXT("baggage missing equals"), TEXT("baggage"), TEXT("\"key\""), false},
					{TEXT("baggage empty key"), TEXT("baggage"), TEXT("\"=value\""), false},
					{TEXT("baggage interior value space"), TEXT("baggage"), TEXT("\"key=two words\""), false},
					{TEXT("baggage raw percent"), TEXT("baggage"), TEXT("\"key=%\""), false},
					{TEXT("baggage invalid escape"), TEXT("baggage"), TEXT("\"key=%GG\""), false},
					{TEXT("baggage short escape"), TEXT("baggage"), TEXT("\"key=%0\""), false},
					{TEXT("baggage quote"), TEXT("baggage"), TEXT("\"key=\\\"value\\\"\""), false},
					{TEXT("baggage backslash"), TEXT("baggage"), TEXT("\"key=\\\\value\""), false},
					{TEXT("baggage raw non ASCII"), TEXT("baggage"), TEXT("\"key=caf\\u00e9\""), false},
					{TEXT("baggage empty member"), TEXT("baggage"), TEXT("\"key=one,,other=two\""), false},
					{TEXT("baggage empty property"), TEXT("baggage"), TEXT("\"key=value;\""), false},
					{TEXT("baggage invalid property key"), TEXT("baggage"), TEXT("\"key=value;=other\""), false},
					{TEXT("case sensitive trace field"), TEXT("Traceparent"), TEXT("null"), true},
					{TEXT("prefixed unknown trace field"), TEXT("io.modelcontextprotocol/traceparent"), TEXT("null"), true},
					{TEXT("nested user trace field"), TEXT("com.example/custom"), TEXT("{\"_meta\":{\"traceparent\":null}}"), true},
				};
				for (const FTraceMetadataCase& Case : Cases)
				{
					for (const bool bNested : {false, true})
					{
						Tests::RunTestCase(*this, FString::Printf(TEXT("%s in %s metadata"), Case.Name, bNested ? TEXT("text content") : TEXT("result")), [this, Version, Case, bNested]()
						{
							TSharedPtr<FJsonObject> Fixture;
							if (!TestTrue("The trace fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("{\"value\":") + Case.Json + TEXT("}")), Fixture))) { return; }
							if (!Fixture.IsValid()) { return; }
							const TSharedPtr<FJsonValue> Value = Fixture->TryGetField(TEXT("value"));
							const TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
							Metadata->SetField(Case.Key, Value);
							const TSharedRef<FJsonObject> Content = MakeShared<FJsonObject>();
							Content->SetStringField(TEXT("type"), TEXT("text"));
							Content->SetStringField(TEXT("text"), TEXT("producer-value"));
							const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
							Input->SetArrayField(TEXT("content"), {MakeShared<FJsonValueObject>(Content)});
							(bNested ? Content : Input)->SetObjectField(TEXT("_meta"), Metadata);
							FString OriginalJson;
							TestTrue("The trace producer fixture serializes", FJsonSerializer::Serialize(Input, TJsonWriterFactory<>::Create(&OriginalJson)));
							const bool bAccepted = Case.bValid || Version != EProtocolVersion::Version2026_07_28;
							const TUniquePtr<FHttpServerResponse> Response = FServerAccessor::CreateResultResponse(MakeShared<FJsonValueString>(TEXT("trace-metadata")), MakeShared<FJsonValueObject>(Input), Version, TEXT("tools/call"));
							FString CurrentJson;
							TestTrue("The trace producer result still serializes", FJsonSerializer::Serialize(Input, TJsonWriterFactory<>::Create(&CurrentJson)));
							TestEqual("Producer trace objects remain unchanged", CurrentJson, OriginalJson);
							if (!TestEqual("The trace boundary uses the selected revision", Response->Code, bAccepted ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::ServerError)) { return; }
							const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
							if (!Envelope.IsValid()) { return; }
							TestEqual("The trace response retains the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("trace-metadata")));
							TestEqual("The trace response retains JSON-RPC", Envelope->GetStringField(TEXT("jsonrpc")), FString(TEXT("2.0")));
							if (bAccepted)
							{
								TestFalse("Accepted trace metadata produces no error", Envelope->HasField(TEXT("error")));
								const TSharedPtr<FJsonObject>* Result = nullptr;
								if (!TestTrue("The trace result exists", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
								const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
								if (!TestTrue("The result retains content", (*Result)->TryGetArrayField(TEXT("content"), Items))) { return; }
								if (!TestEqual("The result retains its content item", Items->Num(), 1)) { return; }
								const TSharedPtr<FJsonObject>* ResultMetadata = nullptr;
								const TSharedPtr<FJsonObject> MetadataOwner = bNested ? (*Items)[0]->AsObject() : *Result;
								if (!TestTrue("The result retains trace metadata", MetadataOwner->TryGetObjectField(TEXT("_meta"), ResultMetadata))) { return; }
								const TSharedPtr<FJsonValue> RetainedValue = (*ResultMetadata)->TryGetField(Case.Key);
								if (!TestTrue("The result retains the exact trace key", RetainedValue.IsValid())) { return; }
								TestTrue("The trace value remains unchanged", FJsonValue::CompareEqual(*Value, *RetainedValue));
								TestEqual("The content text remains unchanged", (*Items)[0]->AsObject()->GetStringField(TEXT("text")), FString(TEXT("producer-value")));
							}
							else
							{
								TestFalse("Invalid trace metadata has no result", Envelope->HasField(TEXT("result")));
								TestEqual("The error envelope has no added metadata", Envelope->Values.Num(), 3);
								const TSharedPtr<FJsonObject>* Error = nullptr;
								if (!TestTrue("The trace producer error exists", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
								TestEqual("Invalid producer trace metadata is an internal error", (*Error)->GetNumberField(TEXT("code")), -32603.0);
							}
						});
					}
				}
			});

			It("TypedMetadata", [this, Version]()
			{
				struct FBoundaryCase
				{
					const TCHAR* Name;
					const TCHAR* Method;
					const TCHAR* Field;
					const TCHAR* Object;
					bool bEmbedded = false;
					bool bKnown = true;
				};
				const FBoundaryCase Boundaries[] = {
					{TEXT("text content"), TEXT("tools/call"), TEXT("content"), TEXT("{\"type\":\"text\",\"text\":\"value\"}")},
					{TEXT("image content"), TEXT("tools/call"), TEXT("content"), TEXT("{\"type\":\"image\",\"data\":\"AA==\",\"mimeType\":\"image/png\"}")},
					{TEXT("audio content"), TEXT("tools/call"), TEXT("content"), TEXT("{\"type\":\"audio\",\"data\":\"AA==\",\"mimeType\":\"audio/wav\"}")},
					{TEXT("resource link"), TEXT("tools/call"), TEXT("content"), TEXT("{\"type\":\"resource_link\",\"uri\":\"test://metadata\",\"name\":\"metadata\"}")},
					{TEXT("embedded wrapper"), TEXT("tools/call"), TEXT("content"), TEXT("{\"type\":\"resource\",\"resource\":{\"uri\":\"test://metadata\",\"text\":\"value\"}}")},
					{TEXT("embedded text contents"), TEXT("tools/call"), TEXT("content"), TEXT("{\"type\":\"resource\",\"resource\":{\"uri\":\"test://metadata\",\"text\":\"value\"}}"), true},
					{TEXT("embedded blob contents"), TEXT("tools/call"), TEXT("content"), TEXT("{\"type\":\"resource\",\"resource\":{\"uri\":\"test://metadata\",\"blob\":\"AA==\"}}"), true},
					{TEXT("tool descriptor"), TEXT("tools/list"), TEXT("tools"), TEXT("{\"name\":\"metadata\",\"inputSchema\":{\"type\":\"object\",\"_meta\":{\"not a protocol key\":true}}}")},
					{TEXT("resource descriptor"), TEXT("resources/list"), TEXT("resources"), TEXT("{\"uri\":\"test://metadata\",\"name\":\"metadata\"}")},
					{TEXT("text resource contents"), TEXT("resources/read"), TEXT("contents"), TEXT("{\"uri\":\"test://metadata\",\"text\":\"value\"}")},
					{TEXT("blob resource contents"), TEXT("resources/read"), TEXT("contents"), TEXT("{\"uri\":\"test://metadata\",\"blob\":\"AA==\"}")},
					{TEXT("unknown content variant"), TEXT("tools/call"), TEXT("content"), TEXT("{\"type\":\"com.example/custom\",\"resource\":{\"_meta\":null}}"), false, false},
					{TEXT("unrelated result field"), TEXT("ping"), TEXT("content"), TEXT("{\"type\":\"text\",\"text\":\"value\"}"), false, false},
				};
				struct FMetadataCase
				{
					const TCHAR* Name;
					const TCHAR* Json;
					bool bValid;
				};
				const FMetadataCase MetadataCases[] = {
					{TEXT("absent metadata"), nullptr, true},
					{TEXT("empty metadata"), TEXT("{}"), true},
					{TEXT("reserved and nested user metadata"), TEXT("{\"mcp.dev/custom\":1,\"dev.mcp/custom\":2,\"com.example/custom\":{\"_meta\":{\"not a protocol key\":true},\"content\":[{\"type\":\"text\",\"_meta\":null}]}}"), true},
					{TEXT("invalid name"), TEXT("{\"not a protocol key\":true}"), false},
					{TEXT("invalid prefix"), TEXT("{\"1example/value\":true}"), false},
					{TEXT("null metadata"), TEXT("null"), false},
					{TEXT("string metadata"), TEXT("\"invalid\""), false},
					{TEXT("array metadata"), TEXT("[]"), false},
				};
				for (const FBoundaryCase& Boundary : Boundaries)
				{
					for (const FMetadataCase& MetadataCase : MetadataCases)
					{
						Tests::RunTestCase(*this, FString::Printf(TEXT("%s with %s"), Boundary.Name, MetadataCase.Name), [this, Version, Boundary, MetadataCase]()
						{
							TSharedPtr<FJsonObject> Object;
							if (!TestTrue("The boundary fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString(Boundary.Object)), Object))) { return; }
							if (!Object.IsValid()) { return; }
							const TSharedPtr<FJsonObject> MetadataOwner = Boundary.bEmbedded ? Object->GetObjectField(TEXT("resource")) : Object;
							if (MetadataCase.Json)
							{
								TSharedPtr<FJsonObject> MetadataFixture;
								if (!TestTrue("The metadata fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString::Printf(TEXT("{\"value\":%s}"), MetadataCase.Json)), MetadataFixture))) { return; }
								if (!MetadataFixture.IsValid()) { return; }
								MetadataOwner->SetField(TEXT("_meta"), MetadataFixture->TryGetField(TEXT("value")));
							}
							const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
							Input->SetArrayField(Boundary.Field, {MakeShared<FJsonValueObject>(Object)});
							FString OriginalJson;
							TestTrue("The producer fixture serializes", FJsonSerializer::Serialize(Input, TJsonWriterFactory<>::Create(&OriginalJson)));
							const bool bContent = FCString::Strcmp(Boundary.Method, TEXT("tools/call")) == 0;
							const FString Type = bContent ? Object->GetStringField(TEXT("type")) : FString();
							const bool bSupportedContent = !bContent || (Boundary.bKnown && (Version != EProtocolVersion::Version2024_11_05 || (Type != TEXT("audio") && Type != TEXT("resource_link"))));
							const bool bAccepted = bSupportedContent && (MetadataCase.bValid || !Boundary.bKnown || Version == EProtocolVersion::Version2024_11_05);
							const TUniquePtr<FHttpServerResponse> Response = FServerAccessor::CreateResultResponse(MakeShared<FJsonValueString>(TEXT("typed-metadata")), MakeShared<FJsonValueObject>(Input), Version, Boundary.Method);
							FString CurrentJson;
							TestTrue("The producer result still serializes", FJsonSerializer::Serialize(Input, TJsonWriterFactory<>::Create(&CurrentJson)));
							TestEqual("Producer objects remain unchanged", CurrentJson, OriginalJson);
							if (!TestEqual("The metadata boundary uses the selected revision", Response->Code, bAccepted ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::ServerError)) { return; }
							const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
							if (!Envelope.IsValid()) { return; }
							TestEqual("The response retains the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("typed-metadata")));
							if (bAccepted)
							{
								TestFalse("Accepted metadata produces no error", Envelope->HasField(TEXT("error")));
								const TSharedPtr<FJsonObject>* Result = nullptr;
								if (!TestTrue("The result exists", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
								const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
								if (!TestTrue("The result retains its array", (*Result)->TryGetArrayField(Boundary.Field, Items))) { return; }
								if (!TestEqual("The result retains its item", Items->Num(), 1)) { return; }
								FString ExpectedObject;
								FString ActualObject;
								TestTrue("The original item serializes", FJsonSerializer::Serialize(Object.ToSharedRef(), TJsonWriterFactory<>::Create(&ExpectedObject)));
								TestTrue("The response item serializes", FJsonSerializer::Serialize((*Items)[0]->AsObject().ToSharedRef(), TJsonWriterFactory<>::Create(&ActualObject)));
								TestEqual("Typed and arbitrary nested fields remain unchanged", ActualObject, ExpectedObject);
							}
							else
							{
								TestFalse("Invalid metadata has no result", Envelope->HasField(TEXT("result")));
								const TSharedPtr<FJsonObject>* Error = nullptr;
								if (!TestTrue("The producer error exists", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
								TestEqual("Invalid producer metadata is an internal error", (*Error)->GetNumberField(TEXT("code")), -32603.0);
							}
						});
					}
				}
			});

			Describe("ProviderLifetime", [this, Version]()
			{
				struct FObservedResourceProvider : FMockModelContextProtocolResourceProvider
				{
					TFunction<void()> OnListResources;
					TFunction<void()> OnReadResource;
					bool bAllowRead = true;
					mutable int32 ListCount = 0;
					mutable int32 ReadCount = 0;

					virtual void ListResources(FModelContextProtocolResourceDescriptorList& OutDescriptors) const override
					{
						++ListCount;
						if (OnListResources) { OnListResources(); }
						FMockModelContextProtocolResourceProvider::ListResources(OutDescriptors);
					}

					virtual TValueOrError<FModelContextProtocolResource, FString> ReadResource(const FString& Uri) const override
					{
						++ReadCount;
						if (OnReadResource)
						{
							OnReadResource();
						}
						if (!bAllowRead)
						{
							return MakeError(FString(TEXT("Read denied")));
						}
						return FMockModelContextProtocolResourceProvider::ReadResource(Uri);
					}
				};
				const auto PrepareRequest = [Version](FModelContextProtocolServer& Server, FHttpServerRequest& Request)
				{
					if (Version != EProtocolVersion::Version2026_07_28)
					{
						const FString SessionId = TEXT("provider-lifetime-session");
						FServerAccessor::AddInitializedSession(Server, SessionId, Version);
						Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
					}
				};
				const auto Dispatch = [this, Version](FModelContextProtocolServer& Server, const FHttpServerRequest& Request, const FString& Method, const TSharedRef<FJsonObject>& Params, EHttpServerResponseCodes ExpectedStatus, int32 ExpectedError)
				{
					if (ExpectedError == -32002)
					{
						AddExpectedError(TEXT("Resource not found: test://provider-lifetime"), EAutomationExpectedErrorFlags::Contains, 1);
					}
					if (ExpectedError == -32603 && Method == TEXT("resources/read"))
					{
						AddExpectedError(TEXT("Error reading resource: Read denied"), EAutomationExpectedErrorFlags::Contains, 1);
					}
					TOptional<EProtocolVersion> SelectedVersion;
					if (Version == EProtocolVersion::Version2026_07_28)
					{
						SelectedVersion = Version;
					}
					TUniquePtr<FHttpServerResponse> Response;
					int32 CompletionCount = 0;
					TestTrue("The provider operation is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("provider-lifetime")), Method, Params, SelectedVersion, [&Response, &CompletionCount](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); ++CompletionCount; }));
					TestEqual("The provider operation completes once", CompletionCount, 1);
					if (!TestTrue("The provider operation has a response", Response.IsValid())) { return TSharedPtr<FJsonObject>(); }
					TestEqual("The provider operation has the expected HTTP status", Response->Code, ExpectedStatus);
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					if (!Envelope.IsValid()) { return TSharedPtr<FJsonObject>(); }
					TestEqual("The provider operation retains the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("provider-lifetime")));
					TestEqual("The provider operation retains JSON-RPC", Envelope->GetStringField(TEXT("jsonrpc")), FString(TEXT("2.0")));
					if (ExpectedError != 0)
					{
						TestFalse("A rejected provider operation returns no contents", Envelope->HasField(TEXT("result")));
						const TSharedPtr<FJsonObject>* Error = nullptr;
						if (TestTrue("The provider operation returns an error", Envelope->TryGetObjectField(TEXT("error"), Error)))
						{
							TestEqual("The provider operation uses the expected error code", (*Error)->GetNumberField(TEXT("code")), static_cast<double>(ExpectedError));
						}
						return TSharedPtr<FJsonObject>();
					}
					TestFalse("A successful provider operation has no error", Envelope->HasField(TEXT("error")));
					const TSharedPtr<FJsonObject>* Result = nullptr;
					return TestTrue("The provider operation returns a result", Envelope->TryGetObjectField(TEXT("result"), Result)) ? *Result : TSharedPtr<FJsonObject>();
				};
				for (const FString Scenario : {TEXT("unchanged"), TEXT("deregistered"), TEXT("replaced"), TEXT("duplicate URI")})
				{
					for (const bool bListFirst : {false, true})
					{
						It(FString::Printf(TEXT("%s provider %s a prior list"), *Scenario, bListFirst ? TEXT("with") : TEXT("without")), [this, Version, Scenario, bListFirst, PrepareRequest, Dispatch]()
						{
							const FString Uri = TEXT("test://provider-lifetime");
							const TSharedRef<FObservedResourceProvider> Original = MakeShared<FObservedResourceProvider>();
							const TSharedRef<FObservedResourceProvider> Replacement = MakeShared<FObservedResourceProvider>();
							Original->AddTextResource(Uri, TEXT("original-value"), FString(TEXT("original")));
							Replacement->AddTextResource(Uri, TEXT("replacement-value"), FString(TEXT("replacement")));
							IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
							Module.AddResourceProvider(Original);
							if (Scenario == TEXT("duplicate URI"))
							{
								Module.AddResourceProvider(Replacement);
							}
							const int32 SavedPageSize = PaginationPageSize;
							PaginationPageSize = 0;
							ON_SCOPE_EXIT { PaginationPageSize = SavedPageSize; Module.RemoveResourceProvider(Original); Module.RemoveResourceProvider(Replacement); };
							FModelContextProtocolServer Server;
							FHttpServerRequest Request;
							PrepareRequest(Server, Request);
							if (bListFirst)
							{
								const TSharedPtr<FJsonObject> Listed = Dispatch(Server, Request, TEXT("resources/list"), MakeShared<FJsonObject>(), EHttpServerResponseCodes::Ok, 0);
								if (!Listed.IsValid()) { return; }
								TestTrue("The initial list includes the original provider", Original->ListCount > 0);
							}
							if (Scenario == TEXT("deregistered") || Scenario == TEXT("replaced"))
							{
								TestTrue("The original provider deregisters", Module.RemoveResourceProvider(Original));
							}
							const bool bUseReplacement = Scenario == TEXT("replaced");
							if (bUseReplacement)
							{
								Module.AddResourceProvider(Replacement);
							}
							const bool bMissing = Scenario == TEXT("deregistered");
							const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
							Params->SetStringField(TEXT("uri"), Uri);
							const TSharedPtr<FJsonObject> Result = Dispatch(Server, Request, TEXT("resources/read"), Params, bMissing ? EHttpServerResponseCodes::BadRequest : EHttpServerResponseCodes::Ok, bMissing ? (Version == EProtocolVersion::Version2026_07_28 ? -32602 : -32002) : 0);
							if (Scenario == TEXT("duplicate URI"))
							{
								TestEqual("Exactly one registered provider serves the duplicate URI", Original->ReadCount + Replacement->ReadCount, 1);
							}
							else
							{
								TestEqual("Only the current original provider can read", Original->ReadCount, !bMissing && !bUseReplacement ? 1 : 0);
								TestEqual("Only the selected replacement provider can read", Replacement->ReadCount, bUseReplacement ? 1 : 0);
							}
							if (Result.IsValid())
							{
								const TArray<TSharedPtr<FJsonValue>>* Contents = nullptr;
								if (!TestTrue("The selected provider returns contents", Result->TryGetArrayField(TEXT("contents"), Contents))) { return; }
								if (!TestEqual("The selected provider returns one resource", Contents->Num(), 1)) { return; }
								const bool bExpectedReplacement = Scenario == TEXT("duplicate URI") ? Replacement->ReadCount == 1 : bUseReplacement;
								TestEqual("The selected provider returns the current value", (*Contents)[0]->AsObject()->GetStringField(TEXT("text")), FString(bExpectedReplacement ? TEXT("replacement-value") : TEXT("original-value")));
							}
						});
					}
				}

				for (const FString Outcome : {TEXT("success"), TEXT("invalid descriptor"), TEXT("invalid cursor")})
				{
					It(FString::Printf(TEXT("releases provider ownership on server destruction after list %s"), *Outcome), [this, Outcome, PrepareRequest, Dispatch]()
					{
						TSharedPtr<FObservedResourceProvider> Provider = MakeShared<FObservedResourceProvider>();
						Provider->AddTextResource(TEXT("test://provider-lifetime"), TEXT("resource-value"), FString(TEXT("resource")));
						if (Outcome == TEXT("invalid descriptor"))
						{
							AddExpectedError(TEXT("Omitting an invalid MCP resource descriptor"), EAutomationExpectedErrorFlags::Contains, 1);
							Provider->Descriptors[0].GetJsonObject()->RemoveField(TEXT("name"));
						}
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						Module.AddResourceProvider(Provider.ToSharedRef());
						const int32 SavedPageSize = PaginationPageSize;
						PaginationPageSize = Outcome == TEXT("invalid cursor") ? 1 : 0;
						ON_SCOPE_EXIT { PaginationPageSize = SavedPageSize; if (Provider.IsValid()) { Module.RemoveResourceProvider(Provider.ToSharedRef()); } };
						const TWeakPtr<FObservedResourceProvider> WeakProvider = Provider;
						{
							FModelContextProtocolServer Server;
							FHttpServerRequest Request;
							PrepareRequest(Server, Request);
							const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
							if (Outcome == TEXT("invalid cursor"))
							{
								Params->SetStringField(TEXT("cursor"), TEXT("not-a-cursor"));
								AddExpectedError(TEXT("Invalid pagination cursor"), EAutomationExpectedErrorFlags::Contains, 1);
							}
							const EHttpServerResponseCodes Status = Outcome == TEXT("invalid cursor") ? EHttpServerResponseCodes::BadRequest : EHttpServerResponseCodes::Ok;
							const int32 Error = Outcome == TEXT("invalid cursor") ? -32602 : 0;
							Dispatch(Server, Request, TEXT("resources/list"), Params, Status, Error);
							TestEqual("The provider completes its list callback", Provider->ListCount, 1);
							TestTrue("The listed provider deregisters", Module.RemoveResourceProvider(Provider.ToSharedRef()));
							Provider.Reset();
						}
						TestFalse("Server destruction releases its provider ownership", WeakProvider.IsValid());
					});
				}

				It("discards resource listing when a provider stops the server", [this, PrepareRequest, Dispatch]()
				{
					FModelContextProtocolServer Server;
					const TSharedRef<FObservedResourceProvider> Provider = MakeShared<FObservedResourceProvider>();
					const FString Uri = TEXT("test://stop-during-list");
					Provider->AddTextResource(Uri, TEXT("resource-value"), FString(TEXT("resource")));
					Provider->OnListResources = [&Server]() { Server.Stop(); };
					IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
					Module.AddResourceProvider(Provider);
					ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
					FHttpServerRequest ListRequest;
					PrepareRequest(Server, ListRequest);
					Dispatch(Server, ListRequest, TEXT("resources/list"), MakeShared<FJsonObject>(), EHttpServerResponseCodes::ServiceUnavail, -32603);
					TestEqual("The stopped list calls the provider once", Provider->ListCount, 1);
					Provider->OnListResources = nullptr;
					FHttpServerRequest ReadRequest;
					PrepareRequest(Server, ReadRequest);
					const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
					Params->SetStringField(TEXT("uri"), Uri);
					Dispatch(Server, ReadRequest, TEXT("resources/read"), Params, EHttpServerResponseCodes::Ok, 0);
					TestEqual("The next read resolves the provider again", Provider->ListCount, 2);
				});

				It("checks provider permission on every read", [this, PrepareRequest, Dispatch]()
				{
					const TSharedRef<FObservedResourceProvider> Provider = MakeShared<FObservedResourceProvider>();
					Provider->AddTextResource(TEXT("test://provider-lifetime"), TEXT("sensitive-value"), FString(TEXT("resource")));
					IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
					Module.AddResourceProvider(Provider);
					ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
					FModelContextProtocolServer Server;
					FHttpServerRequest Request;
					PrepareRequest(Server, Request);
					Dispatch(Server, Request, TEXT("resources/list"), MakeShared<FJsonObject>(), EHttpServerResponseCodes::Ok, 0);
					const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
					Params->SetStringField(TEXT("uri"), TEXT("test://provider-lifetime"));
					const TSharedPtr<FJsonObject> Allowed = Dispatch(Server, Request, TEXT("resources/read"), Params, EHttpServerResponseCodes::Ok, 0);
					if (!TestTrue("The initial provider permission allows a read", Allowed.IsValid())) { return; }
					TestEqual("The first read reaches the provider", Provider->ReadCount, 1);
					Provider->bAllowRead = false;
					Dispatch(Server, Request, TEXT("resources/read"), Params, EHttpServerResponseCodes::ServerError, -32603);
					TestEqual("Permission revocation reaches the provider read check", Provider->ReadCount, 2);
					TestEqual("Permission checks do not remove the listed descriptor", Provider->Descriptors.Num(), 1);
				});


				for (const bool bList : {true, false})
				{
					for (const bool bRemoveSelf : {true, false})
					{
						It(FString::Printf(TEXT("handles %s provider deregistration during %s"), bRemoveSelf ? TEXT("current") : TEXT("later"), bList ? TEXT("listing") : TEXT("read ownership selection")), [this, Version, bList, bRemoveSelf, PrepareRequest, Dispatch]()
						{
							const TSharedRef<FObservedResourceProvider> First = MakeShared<FObservedResourceProvider>();
							const TSharedRef<FObservedResourceProvider> Second = MakeShared<FObservedResourceProvider>();
							First->AddTextResource(bRemoveSelf ? TEXT("test://provider-lifetime") : TEXT("test://unrelated-provider"), TEXT("first-value"), FString(TEXT("first")));
							Second->AddTextResource(bRemoveSelf ? TEXT("test://unrelated-provider") : TEXT("test://provider-lifetime"), TEXT("second-value"), FString(TEXT("second")));
							IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
							Module.AddResourceProvider(First);
							Module.AddResourceProvider(Second);
							ON_SCOPE_EXIT { First->OnListResources = nullptr; Module.RemoveResourceProvider(First); Module.RemoveResourceProvider(Second); };
							bool bRemoved = false;
							First->OnListResources = [&Module, &First, &Second, &bRemoved, bRemoveSelf]() { bRemoved = Module.RemoveResourceProvider(bRemoveSelf ? First : Second); };
							FModelContextProtocolServer Server;
							FHttpServerRequest Request;
							PrepareRequest(Server, Request);
							const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
							Params->SetStringField(TEXT("uri"), TEXT("test://provider-lifetime"));
							Dispatch(Server, Request, bList ? TEXT("resources/list") : TEXT("resources/read"), Params, bList ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::BadRequest, bList ? 0 : (Version == EProtocolVersion::Version2026_07_28 ? -32602 : -32002));
							TestTrue("The list callback deregisters its selected provider", bRemoved);
							TestEqual("The first callback completes once", First->ListCount, 1);
							TestEqual("Only the registered second provider is queried", Second->ListCount, bRemoveSelf ? 1 : 0);
							TestEqual("Ownership selection does not read a removed provider", First->ReadCount + Second->ReadCount, 0);
						});
					}
				}

				for (const bool bRemoveSelf : {true, false})
				{
					It(bRemoveSelf ? TEXT("does not reuse a provider removed during read") : TEXT("does not read a later provider removed during read"), [this, Version, bRemoveSelf, PrepareRequest, Dispatch]()
					{
						const TSharedRef<FObservedResourceProvider> First = MakeShared<FObservedResourceProvider>();
						const TSharedRef<FObservedResourceProvider> Second = MakeShared<FObservedResourceProvider>();
						First->AddTextResource(bRemoveSelf ? TEXT("test://provider-lifetime") : TEXT("test://unrelated-provider"), TEXT("first-value"), FString(TEXT("first")));
						Second->AddTextResource(bRemoveSelf ? TEXT("test://unrelated-provider") : TEXT("test://provider-lifetime"), TEXT("second-value"), FString(TEXT("second")));
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						Module.AddResourceProvider(First);
						Module.AddResourceProvider(Second);
						const int32 SavedPageSize = PaginationPageSize;
						PaginationPageSize = 0;
						ON_SCOPE_EXIT { PaginationPageSize = SavedPageSize; First->OnReadResource = nullptr; Module.RemoveResourceProvider(First); Module.RemoveResourceProvider(Second); };
						FModelContextProtocolServer Server;
						FHttpServerRequest Request;
						PrepareRequest(Server, Request);
						Dispatch(Server, Request, TEXT("resources/list"), MakeShared<FJsonObject>(), EHttpServerResponseCodes::Ok, 0);
						bool bRemovalCalled = false;
						First->OnReadResource = [&Module, &First, &Second, &bRemovalCalled, bRemoveSelf]()
						{
							bRemovalCalled = Module.RemoveResourceProvider(bRemoveSelf ? First : Second);
						};
						const TSharedRef<FJsonObject> FirstParams = MakeShared<FJsonObject>();
						FirstParams->SetStringField(TEXT("uri"), First->Descriptors[0].GetUri());
						Dispatch(Server, Request, TEXT("resources/read"), FirstParams, EHttpServerResponseCodes::Ok, 0);
						TestTrue("A read callback can deregister a provider", bRemovalCalled);
						TestEqual("The first read reaches its current provider", First->ReadCount, 1);
						const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
						Params->SetStringField(TEXT("uri"), TEXT("test://provider-lifetime"));
						Dispatch(Server, Request, TEXT("resources/read"), Params, EHttpServerResponseCodes::BadRequest, Version == EProtocolVersion::Version2026_07_28 ? -32602 : -32002);
						if (bRemoveSelf)
						{
							TestEqual("The first provider does not read after deregistration", First->ReadCount, 1);
						}
						else
						{
							TestEqual("The second provider does not serve the removed URI", Second->ReadCount, 0);
						}
					});
				}
			});


			if (Version != EProtocolVersion::Version2024_11_05)
			{
				Describe("ResourceLinks", [this, Version]()
				{
					struct FLinkedResourceProvider : FMockModelContextProtocolResourceProvider
					{
						virtual bool CanReadResource(const FString& Uri) const override { return Resources.Contains(Uri); }
					};
					for (const FString Scenario : {TEXT("listed"), TEXT("unlisted"), TEXT("removed descriptor"), TEXT("unowned")})
					{
						for (const bool bWithList : {false, true})
						{
							It(FString::Printf(TEXT("handles %s link %s %s"), *Scenario, bWithList ? TEXT("with") : TEXT("without"), Scenario == TEXT("removed descriptor") ? TEXT("list refresh") : TEXT("a prior list")), [this, Version, Scenario, bWithList]()
							{
								const FString Uri = TEXT("test://readable-resource-link");
								const TSharedRef<FLinkedResourceProvider> Provider = MakeShared<FLinkedResourceProvider>();
								Provider->AddTextResource(Uri, TEXT("linked-resource-value"), FString(TEXT("linked-resource")));
								if (Scenario == TEXT("unlisted") || Scenario == TEXT("unowned"))
								{
									Provider->Descriptors.Reset();
								}
								if (Scenario == TEXT("unowned")) { Provider->Resources.Reset(); }
								const TSharedRef<FJsonObject> Link = MakeShared<FJsonObject>();
								Link->SetStringField(TEXT("type"), TEXT("resource_link"));
								Link->SetStringField(TEXT("uri"), Uri);
								Link->SetStringField(TEXT("name"), TEXT("linked-resource"));
								const TSharedRef<FJsonObject> ToolResult = MakeShared<FJsonObject>();
								ToolResult->SetArrayField(TEXT("content"), {MakeShared<FJsonValueObject>(Link)});
								const TSharedRef<FMockModelContextProtocolTool> Tool = MakeShared<FMockModelContextProtocolTool>();
								Tool->Name = TEXT("resource_link_probe");
								Tool->RunFunction = [ToolResult](const TSharedPtr<FJsonObject>&) { return FModelContextProtocolToolResult(ToolResult); };
								IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
								if (!TestTrue("The resource-link tool registers", Module.AddTool(Tool))) { return; }
								Module.AddResourceProvider(Provider);
								const int32 SavedPageSize = PaginationPageSize;
								PaginationPageSize = 0;
								ON_SCOPE_EXIT { PaginationPageSize = SavedPageSize; Module.RemoveTool(Tool); Module.RemoveResourceProvider(Provider); };
								FModelContextProtocolServer Server;
								FHttpServerRequest Request;
								TOptional<EProtocolVersion> SelectedVersion;
								if (Version == EProtocolVersion::Version2026_07_28)
								{
									SelectedVersion = Version;
								}
								else
								{
									const FString SessionId = TEXT("resource-link-session");
									FServerAccessor::AddInitializedSession(Server, SessionId, Version);
									Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
								}
								const auto Dispatch = [this, &Server, &Request, SelectedVersion](const FString& Method, const TSharedRef<FJsonObject>& Params, bool bExpectedSuccess)
								{
									TUniquePtr<FHttpServerResponse> Response;
									int32 CompletionCount = 0;
									TestTrue("The resource-link operation is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("resource-link")), Method, Params, SelectedVersion, [&Response, &CompletionCount](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); ++CompletionCount; }));
									TestEqual("The resource-link operation completes once", CompletionCount, 1);
									if (!TestTrue("The resource-link operation has a response", Response.IsValid())) { return TSharedPtr<FJsonObject>(); }
									TestEqual("The resource-link operation uses the expected status", Response->Code, bExpectedSuccess ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::BadRequest);
									const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
									if (!Envelope.IsValid()) { return TSharedPtr<FJsonObject>(); }
									TestEqual("The resource-link operation retains the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("resource-link")));
									TestEqual("The resource-link operation retains JSON-RPC", Envelope->GetStringField(TEXT("jsonrpc")), FString(TEXT("2.0")));
									TestEqual("The resource-link operation has the expected error state", Envelope->HasField(TEXT("error")), !bExpectedSuccess);
									if (!bExpectedSuccess)
									{
										return TSharedPtr<FJsonObject>();
									}
									const TSharedPtr<FJsonObject>* Result = nullptr;
									return TestTrue("The resource-link operation returns a result", Envelope->TryGetObjectField(TEXT("result"), Result)) ? *Result : TSharedPtr<FJsonObject>();
								};
								const TSharedRef<FJsonObject> ToolParams = MakeShared<FJsonObject>();
								ToolParams->SetStringField(TEXT("name"), Tool->Name);
								ToolParams->SetObjectField(TEXT("arguments"), MakeShared<FJsonObject>());
								const TSharedPtr<FJsonObject> Emitted = Dispatch(TEXT("tools/call"), ToolParams, true);
								TestTrue("The resource-link tool ran", Tool->bRunCalled);
								if (!Emitted.IsValid()) { return; }
								const TArray<TSharedPtr<FJsonValue>>* Content = nullptr;
								if (!TestTrue("The tool response contains content", Emitted->TryGetArrayField(TEXT("content"), Content))) { return; }
								if (!TestEqual("The tool emits one resource link", Content->Num(), 1)) { return; }
								const TSharedPtr<FJsonObject> EmittedLink = (*Content)[0]->AsObject();
								if (!TestTrue("The emitted link is an object", EmittedLink.IsValid())) { return; }
								TestEqual("The tool emits resource-link content", EmittedLink->GetStringField(TEXT("type")), FString(TEXT("resource_link")));
								const FString EmittedUri = EmittedLink->GetStringField(TEXT("uri"));
								TestEqual("The tool emits the provider URI", EmittedUri, Uri);
								const auto List = [this, &Dispatch, &EmittedUri](bool bExpected)
								{
									const TSharedPtr<FJsonObject> Result = Dispatch(TEXT("resources/list"), MakeShared<FJsonObject>(), true);
									if (!Result.IsValid()) { return; }
									const TArray<TSharedPtr<FJsonValue>>* Resources = nullptr;
									if (!TestTrue("The list response contains resources", Result->TryGetArrayField(TEXT("resources"), Resources))) { return; }
									const bool bListed = Resources->ContainsByPredicate([&EmittedUri](const TSharedPtr<FJsonValue>& Value) { return Value.IsValid() && Value->Type == EJson::Object && Value->AsObject()->GetStringField(TEXT("uri")) == EmittedUri; });
									TestEqual("The list reflects descriptor visibility", bListed, bExpected);
								};
								const auto Read = [this, &Dispatch, &EmittedUri, &Provider, Version](bool bExpectedReadable)
								{
									Provider->bReadResourceCalled = false;
									if (!bExpectedReadable && Version != EProtocolVersion::Version2026_07_28)
									{
										AddExpectedError(TEXT("Resource not found"), EAutomationExpectedErrorFlags::Contains, 1);
									}
									const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
									Params->SetStringField(TEXT("uri"), EmittedUri);
									const TSharedPtr<FJsonObject> Result = Dispatch(TEXT("resources/read"), Params, bExpectedReadable);
									TestEqual("The owned link reaches its registered provider", Provider->bReadResourceCalled, bExpectedReadable);
									if (!Result.IsValid()) { return; }
									const TArray<TSharedPtr<FJsonValue>>* Contents = nullptr;
									if (!TestTrue("The linked read returns contents", Result->TryGetArrayField(TEXT("contents"), Contents))) { return; }
									if (!TestEqual("The linked read returns one resource", Contents->Num(), 1)) { return; }
									const TSharedPtr<FJsonObject> Resource = (*Contents)[0]->AsObject();
									if (!TestTrue("The linked resource is an object", Resource.IsValid())) { return; }
									TestEqual("The linked read returns the emitted URI", Resource->GetStringField(TEXT("uri")), EmittedUri);
									TestEqual("The linked read returns provider content", Resource->GetStringField(TEXT("text")), FString(TEXT("linked-resource-value")));
								};
								if (Scenario == TEXT("removed descriptor"))
								{
									List(true);
									Read(true);
									Provider->Descriptors.Reset();
								}
								if (bWithList)
								{
									List(Scenario == TEXT("listed"));
								}
								Read(Scenario != TEXT("unowned"));
								TestEqual("Provider content reflects URI ownership", Provider->Resources.Contains(EmittedUri), Scenario != TEXT("unowned"));
								TestEqual("The producer link remains unchanged", Link->Values.Num(), 3);
								TestEqual("The producer result remains unchanged", ToolResult->Values.Num(), 1);
							});
						}
					}
				});
			}


			Describe("ResourceReadErrors", [this, Version]()
			{
				struct FResourceReadErrorProvider : FMockModelContextProtocolResourceProvider
				{
					FString InternalError;
					mutable int32 ReadCount = 0;

					virtual TValueOrError<FModelContextProtocolResource, FString> ReadResource(const FString& Uri) const override
					{
						++ReadCount;
						if (!InternalError.IsEmpty())
						{
							return MakeError(FString(InternalError));
						}
						return FMockModelContextProtocolResourceProvider::ReadResource(Uri);
					}
				};
				for (const FString Scenario : {TEXT("existing resource"), TEXT("missing resource"), TEXT("internal failure"), TEXT("internal failure with missing-resource message")})
				{
					for (const bool bListFirst : {false, true})
					{
						It(FString::Printf(TEXT("%s %s a prior list"), *Scenario, bListFirst ? TEXT("with") : TEXT("without")), [this, Version, Scenario, bListFirst]()
						{
							const FString Uri = TEXT("test://resource-read-errors");
							const TSharedRef<FResourceReadErrorProvider> Provider = MakeShared<FResourceReadErrorProvider>();
							Provider->AddTextResource(Uri, TEXT("resource-read-value"), FString(TEXT("read-error-resource")));
							IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
							Module.AddResourceProvider(Provider);
							const int32 SavedPageSize = PaginationPageSize;
							PaginationPageSize = 0;
							ON_SCOPE_EXIT { PaginationPageSize = SavedPageSize; Module.RemoveResourceProvider(Provider); };
							FModelContextProtocolServer Server;
							FHttpServerRequest Request;
							TOptional<EProtocolVersion> SelectedVersion;
							if (Version == EProtocolVersion::Version2026_07_28)
							{
								SelectedVersion = Version;
							}
							else
							{
								const FString SessionId = TEXT("resource-read-errors-session");
								FServerAccessor::AddInitializedSession(Server, SessionId, Version);
								Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
							}
							const auto Dispatch = [this, &Server, &Request, SelectedVersion](const FString& Method, const TSharedRef<FJsonObject>& Params, EHttpServerResponseCodes Status)
							{
								TUniquePtr<FHttpServerResponse> Response;
								int32 CompletionCount = 0;
								TestTrue("The read-error operation is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("resource-read-errors")), Method, Params, SelectedVersion, [&Response, &CompletionCount](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); ++CompletionCount; }));
								TestEqual("The read-error operation completes once", CompletionCount, 1);
								if (!TestTrue("The read-error operation has a response", Response.IsValid())) { return TSharedPtr<FJsonObject>(); }
								TestEqual("The read-error operation uses the expected HTTP status", Response->Code, Status);
								const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
								if (Envelope.IsValid())
								{
									TestEqual("The read-error operation retains the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("resource-read-errors")));
									TestEqual("The read-error operation retains JSON-RPC", Envelope->GetStringField(TEXT("jsonrpc")), FString(TEXT("2.0")));
								}
								return Envelope;
							};
							const bool bMissing = Scenario == TEXT("missing resource");
							const bool bFailure = Scenario != TEXT("existing resource");
							if (bMissing)
							{
								TestEqual("The missing fixture removes readable content", Provider->Resources.Remove(Uri), 1);
								Provider->Descriptors.Reset();
								if (Version != EProtocolVersion::Version2026_07_28)
								{
									AddExpectedError(TEXT("Resource not found"), EAutomationExpectedErrorFlags::Contains, 1);
								}
							}
							else if (bFailure)
							{
								Provider->InternalError = Scenario == TEXT("internal failure") ? FString(TEXT("Storage unavailable")) : FString::Printf(TEXT("Resource not found: %s"), *Uri);
								AddExpectedError(TEXT("Error reading resource: ") + Provider->InternalError, EAutomationExpectedErrorFlags::Contains, 1);
							}
							if (bListFirst)
							{
								const TSharedPtr<FJsonObject> Listed = Dispatch(TEXT("resources/list"), MakeShared<FJsonObject>(), EHttpServerResponseCodes::Ok);
								if (!Listed.IsValid()) { return; }
								TestTrue("The provider supplies the initial list", Provider->bListResourcesCalled);
								TestFalse("Listing does not read content", Provider->bReadResourceCalled);
							}
							const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
							Params->SetStringField(TEXT("uri"), Uri);
							const EHttpServerResponseCodes ExpectedStatus = !bFailure ? EHttpServerResponseCodes::Ok : bMissing ? EHttpServerResponseCodes::BadRequest : EHttpServerResponseCodes::ServerError;
							const TSharedPtr<FJsonObject> Envelope = Dispatch(TEXT("resources/read"), Params, ExpectedStatus);
							TestEqual("Only a prior list miss queries the provider twice", Provider->ListResourcesCallCount, bListFirst && bMissing ? 2 : 1);
							TestEqual("Only an advertised resource reaches the current provider", Provider->ReadCount, bMissing ? 0 : 1);
							TestEqual("Only the missing fixture removes its descriptor", Provider->Descriptors.Num(), bMissing ? 0 : 1);
							TestEqual("Only the missing fixture removes its resource", Provider->Resources.Contains(Uri), !bMissing);
							if (!Envelope.IsValid()) { return; }
							if (bFailure)
							{
								TestFalse("A failed read has no result or empty contents", Envelope->HasField(TEXT("result")));
								const TSharedPtr<FJsonObject>* Error = nullptr;
								if (!TestTrue("A failed read has an error object", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
								if (Error == nullptr || !Error->IsValid()) { return; }
								const double ExpectedCode = bMissing ? (Version == EProtocolVersion::Version2026_07_28 ? -32602.0 : -32002.0) : -32603.0;
								TestEqual("The read uses the selected resource error category", (*Error)->GetNumberField(TEXT("code")), ExpectedCode);
							}
							else
							{
								TestFalse("A successful read has no error", Envelope->HasField(TEXT("error")));
								const TSharedPtr<FJsonObject>* Result = nullptr;
								if (!TestTrue("A successful read has a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
								if (Result == nullptr || !Result->IsValid()) { return; }
								const TArray<TSharedPtr<FJsonValue>>* Contents = nullptr;
								if (!TestTrue("A successful read has contents", (*Result)->TryGetArrayField(TEXT("contents"), Contents))) { return; }
								if (Contents == nullptr) { return; }
								if (!TestEqual("A successful read returns one resource", Contents->Num(), 1)) { return; }
								const TSharedPtr<FJsonObject> Resource = (*Contents)[0]->AsObject();
								if (!TestTrue("The returned resource is an object", Resource.IsValid())) { return; }
								TestEqual("The read retains its resource URI", Resource->GetStringField(TEXT("uri")), Uri);
								TestEqual("The read retains its resource content", Resource->GetStringField(TEXT("text")), FString(TEXT("resource-read-value")));
							}
						});
					}
				}
				It("selects the provider that advertises the resource", [this, Version]()
				{
					const FString Uri = TEXT("test://provider-selection");
					const TSharedRef<FResourceReadErrorProvider> First = MakeShared<FResourceReadErrorProvider>();
					const TSharedRef<FResourceReadErrorProvider> Second = MakeShared<FResourceReadErrorProvider>();
					Second->AddTextResource(Uri, TEXT("selected-value"), FString(TEXT("selected-resource")));
					IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
					Module.AddResourceProvider(First);
					Module.AddResourceProvider(Second);
					ON_SCOPE_EXIT { Module.RemoveResourceProvider(First); Module.RemoveResourceProvider(Second); };
					FModelContextProtocolServer Server;
					FHttpServerRequest Request;
					TOptional<EProtocolVersion> SelectedVersion;
					if (Version == EProtocolVersion::Version2026_07_28)
					{
						SelectedVersion = Version;
					}
					else
					{
						const FString SessionId = TEXT("resource-selection-session");
						FServerAccessor::AddInitializedSession(Server, SessionId, Version);
						Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
					}
					const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
					Params->SetStringField(TEXT("uri"), Uri);
					TUniquePtr<FHttpServerResponse> Response;
					TestTrue("The resource read is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("provider-selection")), TEXT("resources/read"), Params, SelectedVersion, [&Response](TUniquePtr<FHttpServerResponse>&& Value) { Response = MoveTemp(Value); }));
					if (!TestTrue("The resource read returns a response", Response.IsValid())) { return; }
					TestEqual("The advertised resource read succeeds", Response->Code, EHttpServerResponseCodes::Ok);
					TestEqual("The unrelated provider is not read", First->ReadCount, 0);
					TestEqual("The advertised provider handles the read once", Second->ReadCount, 1);
				});
			});


			Describe("ResourceNames", [this, Version]()
			{
				struct FResourceNameCase
				{
					const TCHAR* Name;
					const TCHAR* Json;
					bool bValid;
				};
				const FResourceNameCase Cases[] = {
					{TEXT("missing"), TEXT(""), false},
					{TEXT("null"), TEXT("null"), false},
					{TEXT("number"), TEXT("1"), false},
					{TEXT("boolean"), TEXT("true"), false},
					{TEXT("array"), TEXT("[]"), false},
					{TEXT("object"), TEXT("{}"), false},
					{TEXT("empty string"), TEXT("\"\""), true},
					{TEXT("ordinary string"), TEXT("\"resource-name\""), true},
				};
				for (const FResourceNameCase& Case : Cases)
				{
					It(FString::Printf(TEXT("%s descriptor name"), Case.Name), [this, Version, Case]()
					{
						const FString Uri = TEXT("test://resource-name");
						const TSharedRef<FMockModelContextProtocolResourceProvider> Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
						Provider->AddTextResource(Uri, TEXT("resource-value"));
						const TSharedRef<FJsonObject> Producer = Provider->Descriptors[0].GetJsonObject();
						if (Case.Json[0] != '\0')
						{
							TSharedPtr<FJsonObject> Fields;
							if (!TestTrue("The name fixture parses", FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString::Printf(TEXT("{\"name\":%s}"), Case.Json)), Fields))) { return; }
							Producer->SetField(TEXT("name"), Fields->TryGetField(TEXT("name")));
						}
						FString OriginalJson;
						TestTrue("The descriptor serializes", FJsonSerializer::Serialize(Producer, TJsonWriterFactory<>::Create(&OriginalJson)));
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						Module.AddResourceProvider(Provider);
						const int32 SavedPageSize = PaginationPageSize;
						PaginationPageSize = 0;
						ON_SCOPE_EXIT { PaginationPageSize = SavedPageSize; Module.RemoveResourceProvider(Provider); };
						FModelContextProtocolServer Server;
						FHttpServerRequest Request;
						TOptional<EProtocolVersion> SelectedVersion;
						if (Version == EProtocolVersion::Version2026_07_28)
						{
							SelectedVersion = Version;
						}
						else
						{
							const FString SessionId = TEXT("resource-name-session");
							FServerAccessor::AddInitializedSession(Server, SessionId, Version);
							Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
						}
						TUniquePtr<FHttpServerResponse> Response;
						int32 CompletionCount = 0;
						if (!Case.bValid) { AddExpectedError(TEXT("Omitting an invalid MCP resource descriptor"), EAutomationExpectedErrorFlags::Contains, 1); }
						TestTrue("The descriptor list call is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("resource-name")), TEXT("resources/list"), MakeShared<FJsonObject>(), SelectedVersion, [&Response, &CompletionCount](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); ++CompletionCount; }));
						TestEqual("The descriptor list completes once", CompletionCount, 1);
						TestTrue("The registered provider supplies descriptors", Provider->bListResourcesCalled);
						TestFalse("Listing does not read resource contents", Provider->bReadResourceCalled);
						FString CurrentJson;
						TestTrue("The descriptor still serializes", FJsonSerializer::Serialize(Producer, TJsonWriterFactory<>::Create(&CurrentJson)));
						TestEqual("The descriptor remains unchanged", CurrentJson, OriginalJson);
						if (!TestTrue("The descriptor list has a response", Response.IsValid())) { return; }
						TestEqual("The descriptor list succeeds after filtering", Response->Code, EHttpServerResponseCodes::Ok);
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
						if (!Envelope.IsValid()) { return; }
						TestEqual("The descriptor response retains the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("resource-name")));
						TestEqual("The descriptor response retains JSON-RPC", Envelope->GetStringField(TEXT("jsonrpc")), FString(TEXT("2.0")));
						if (Case.bValid)
						{
							TestFalse("A valid descriptor has no error", Envelope->HasField(TEXT("error")));
							const TSharedPtr<FJsonObject>* Result = nullptr;
							if (!TestTrue("The descriptor result exists", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
							const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
							if (!TestTrue("The descriptor array exists", (*Result)->TryGetArrayField(TEXT("resources"), Items))) { return; }
							const TSharedPtr<FJsonValue>* Item = Items->FindByPredicate([&Uri](const TSharedPtr<FJsonValue>& Value) { return Value.IsValid() && Value->AsObject()->GetStringField(TEXT("uri")) == Uri; });
							if (!TestNotNull("The result includes the registered descriptor", Item)) { return; }
							TestTrue("The returned descriptor keeps every producer field", FJsonValue::CompareEqual(*MakeShared<FJsonValueObject>(Producer), **Item));
						}
						else
						{
							TestFalse("Invalid descriptors do not reject the list", Envelope->HasField(TEXT("error")));
							const TSharedPtr<FJsonObject>* Result = nullptr;
							if (!TestTrue("Filtered descriptors have a result", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
							TestTrue("The invalid producer descriptor is absent", (*Result)->GetArrayField(TEXT("resources")).ContainsByPredicate([&Producer](const TSharedPtr<FJsonValue>& Value) { return FJsonValue::CompareEqual(FJsonValueObject(Producer), *Value); }) == false);
						}
					});
				}

				for (const bool bBinary : {false, true})
				{
					It(bBinary ? TEXT("preserves nameless binary contents") : TEXT("preserves nameless text contents"), [this, Version, bBinary]()
					{
						const FString Uri = TEXT("test://nameless-contents");
						const TSharedRef<FMockModelContextProtocolResourceProvider> Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
						if (bBinary)
						{
							Provider->AddBinaryResource(Uri, {0, 1, 255});
						}
						else
						{
							Provider->AddTextResource(Uri, TEXT("nameless-resource-value"));
						}
						const TSharedRef<FJsonObject> Producer = Provider->Resources.FindChecked(Uri).GetJsonObject();
						FString OriginalJson;
						TestTrue("Nameless contents serialize", FJsonSerializer::Serialize(Producer, TJsonWriterFactory<>::Create(&OriginalJson)));
						IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
						Module.AddResourceProvider(Provider);
						ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
						FModelContextProtocolServer Server;
						FHttpServerRequest Request;
						TOptional<EProtocolVersion> SelectedVersion;
						if (Version == EProtocolVersion::Version2026_07_28)
						{
							SelectedVersion = Version;
						}
						else
						{
							const FString SessionId = TEXT("nameless-contents-session");
							FServerAccessor::AddInitializedSession(Server, SessionId, Version);
							Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
						}
						const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
						Params->SetStringField(TEXT("uri"), Uri);
						TUniquePtr<FHttpServerResponse> Response;
						TestTrue("The nameless resource read is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("nameless-contents")), TEXT("resources/read"), Params, SelectedVersion, [&Response](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); }));
						TestTrue("A read without prior listing queries provider resources", Provider->bListResourcesCalled);
						TestTrue("A nameless descriptor does not prevent reading contents", Provider->bReadResourceCalled);
						TestEqual("The provider receives the exact resource URI", Provider->LastReadUri, Uri);
						FString CurrentJson;
						TestTrue("Nameless contents still serialize", FJsonSerializer::Serialize(Producer, TJsonWriterFactory<>::Create(&CurrentJson)));
						TestEqual("The producer contents remain unchanged", CurrentJson, OriginalJson);
						TestFalse("The producer descriptor remains nameless", Provider->Descriptors[0].GetJsonObject()->HasField(TEXT("name")));
						if (!TestTrue("The nameless read has a response", Response.IsValid())) { return; }
						TestEqual("Nameless resource contents remain valid", Response->Code, EHttpServerResponseCodes::Ok);
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
						if (!Envelope.IsValid()) { return; }
						TestEqual("The nameless read retains the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("nameless-contents")));
						TestFalse("Nameless contents produce no error", Envelope->HasField(TEXT("error")));
						const TSharedPtr<FJsonObject>* Result = nullptr;
						if (!TestTrue("The resource contents result exists", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
						const TArray<TSharedPtr<FJsonValue>>* Contents = nullptr;
						if (!TestTrue("The contents array exists", (*Result)->TryGetArrayField(TEXT("contents"), Contents))) { return; }
						if (!TestEqual("One resource was read", Contents->Num(), 1)) { return; }
						TestTrue("The returned contents keep every producer field", FJsonValue::CompareEqual(*MakeShared<FJsonValueObject>(Producer), *(*Contents)[0]));
					});
				}

				It("filters invalid descriptors before selecting pages", [this, Version]()
				{
					IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
					FModelContextProtocolResourceDescriptorList ExistingDescriptors;
					for (const TSharedRef<IModelContextProtocolResourceProvider>& ExistingProvider : Module.GetResourceProviders())
					{
						ExistingProvider->ListResources(ExistingDescriptors);
					}
					const int32 FirstOffset = ExistingDescriptors.Num();
					const TSharedRef<FMockModelContextProtocolResourceProvider> Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
					Provider->AddTextResource(TEXT("test://name-page/first"), TEXT("first"), FString(TEXT("first")));
					Provider->AddTextResource(TEXT("test://name-page/middle"), TEXT("middle"));
					Provider->AddTextResource(TEXT("test://name-page/last"), TEXT("last"), FString(TEXT("last")));
					TArray<FString> OriginalDescriptors;
					for (const FModelContextProtocolResourceDescriptor& Descriptor : Provider->Descriptors)
					{
						FString Json;
						TestTrue("The page descriptor serializes", FJsonSerializer::Serialize(Descriptor.GetJsonObject(), TJsonWriterFactory<>::Create(&Json)));
						OriginalDescriptors.Add(MoveTemp(Json));
					}
					Module.AddResourceProvider(Provider);
					const int32 SavedPageSize = PaginationPageSize;
					PaginationPageSize = 1;
					ON_SCOPE_EXIT { PaginationPageSize = SavedPageSize; Module.RemoveResourceProvider(Provider); };
					FModelContextProtocolServer Server;
					FHttpServerRequest Request;
					TOptional<EProtocolVersion> SelectedVersion;
					if (Version == EProtocolVersion::Version2026_07_28)
					{
						SelectedVersion = Version;
					}
					else
					{
						const FString SessionId = TEXT("resource-name-page-session");
						FServerAccessor::AddInitializedSession(Server, SessionId, Version);
						Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
					}
					const auto CallPage = [this, &Server, &Request, SelectedVersion](const FString& Cursor, EHttpServerResponseCodes ExpectedStatus, int32 ExpectedError)
					{
						const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
						Params->SetStringField(TEXT("cursor"), Cursor);
						TUniquePtr<FHttpServerResponse> Response;
						int32 CompletionCount = 0;
						TestTrue("The page call is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("resource-name-page")), TEXT("resources/list"), Params, SelectedVersion, [&Response, &CompletionCount](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); ++CompletionCount; }));
						TestEqual("The page completes once", CompletionCount, 1);
						if (!TestTrue("The page has a response", Response.IsValid())) { return TSharedPtr<FJsonObject>(); }
						TestEqual("The filtered page sets the HTTP status", Response->Code, ExpectedStatus);
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
						if (!Envelope.IsValid()) { return TSharedPtr<FJsonObject>(); }
						TestEqual("The page retains the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("resource-name-page")));
						if (ExpectedError != 0)
						{
							TestFalse("An invalid page has no partial result", Envelope->HasField(TEXT("result")));
							const TSharedPtr<FJsonObject>* Error = nullptr;
							if (TestTrue("The page error exists", Envelope->TryGetObjectField(TEXT("error"), Error)))
							{
								TestEqual("The page has the expected error", (*Error)->GetNumberField(TEXT("code")), static_cast<double>(ExpectedError));
							}
							return TSharedPtr<FJsonObject>();
						}
						TestFalse("A valid page has no error", Envelope->HasField(TEXT("error")));
						const TSharedPtr<FJsonObject>* Result = nullptr;
						return TestTrue("The page result exists", Envelope->TryGetObjectField(TEXT("result"), Result)) ? *Result : TSharedPtr<FJsonObject>();
					};
					AddExpectedError(TEXT("Omitting an invalid MCP resource descriptor"), EAutomationExpectedErrorFlags::Contains, 6);
					for (int32 Page = 0; Page != 4; ++Page)
					{
						const TSharedPtr<FJsonObject> Result = CallPage(FBase64::Encode(FString::FromInt(FirstOffset + Page)), EHttpServerResponseCodes::Ok, 0);
						if (Result.IsValid())
						{
							const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
							if (!TestTrue("The page contains resources", Result->TryGetArrayField(TEXT("resources"), Items))) { return; }
							if (!TestEqual("The page retains its size", Items->Num(), Page >= 2 ? 0 : 1)) { return; }
							if (Page < 2)
							{
								TestTrue("The page retains the selected producer object", FJsonValue::CompareEqual(*MakeShared<FJsonValueObject>(Provider->Descriptors[Page == 0 ? 0 : 2].GetJsonObject()), *(*Items)[0]));
							}
							TestEqual("The cursor reflects the remaining catalogue", Result->HasField(TEXT("nextCursor")), Page == 0);
							if (Page == 0)
							{
								TestEqual("The cursor advances past the invalid descriptor", Result->GetStringField(TEXT("nextCursor")), FBase64::Encode(FString::FromInt(FirstOffset + 1)));
							}
						}
					}
					AddExpectedError(TEXT("Invalid pagination cursor"), EAutomationExpectedErrorFlags::Contains, 1);
					CallPage(TEXT("not-a-cursor"), EHttpServerResponseCodes::BadRequest, -32602);
					PaginationPageSize = 0;
					CallPage(TEXT(""), EHttpServerResponseCodes::Ok, 0);
					for (int32 Index = 0; Index != Provider->Descriptors.Num(); ++Index)
					{
						FString Json;
						TestTrue("The page descriptor still serializes", FJsonSerializer::Serialize(Provider->Descriptors[Index].GetJsonObject(), TJsonWriterFactory<>::Create(&Json)));
						TestEqual("Page validation leaves each producer unchanged", Json, OriginalDescriptors[Index]);
					}
					Provider->Descriptors[1].GetJsonObject()->SetStringField(TEXT("name"), TEXT("middle"));
					const TSharedPtr<FJsonObject> Repaired = CallPage(TEXT(""), EHttpServerResponseCodes::Ok, 0);
					if (Repaired.IsValid())
					{
						TestEqual("A new list contains the repaired catalogue without retained duplicates", Repaired->GetArrayField(TEXT("resources")).Num(), FirstOffset + 3);
					}
					TestTrue("The page calls query the registered provider", Provider->bListResourcesCalled);
					TestFalse("Page validation does not read resource contents", Provider->bReadResourceCalled);
				});
			});


			Describe("ProviderMetadata", [this, Version]()
			{
				for (const FString Kind : {TEXT("descriptor"), TEXT("text"), TEXT("blob")})
				{
					for (const bool bValid : {false, true})
					{
						It(FString::Printf(TEXT("%s with %s metadata"), *Kind, bValid ? TEXT("valid") : TEXT("invalid")), [this, Version, Kind, bValid]()
						{
							const FString Uri = TEXT("test://typed-provider-metadata");
							const TSharedRef<FMockModelContextProtocolResourceProvider> Provider = MakeShared<FMockModelContextProtocolResourceProvider>();
							if (Kind == TEXT("blob"))
							{
								Provider->AddBinaryResource(Uri, {0}, FString(TEXT("metadata")));
							}
							else
							{
								Provider->AddTextResource(Uri, TEXT("provider-value"), FString(TEXT("metadata")));
							}
							const bool bList = Kind == TEXT("descriptor");
							const TSharedRef<FJsonObject> Producer = bList ? Provider->Descriptors[0].GetJsonObject() : Provider->Resources.FindChecked(Uri).GetJsonObject();
							const TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
							Metadata->SetStringField(bValid ? TEXT("com.example/custom") : TEXT("not a protocol key"), TEXT("provider-value"));
							Producer->SetObjectField(TEXT("_meta"), Metadata);
							FString OriginalJson;
							TestTrue("The provider object serializes", FJsonSerializer::Serialize(Producer, TJsonWriterFactory<>::Create(&OriginalJson)));
							IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
							Module.AddResourceProvider(Provider);
							ON_SCOPE_EXIT { Module.RemoveResourceProvider(Provider); };
							FModelContextProtocolServer Server;
							FHttpServerRequest Request;
							TOptional<EProtocolVersion> SelectedVersion;
							if (Version == EProtocolVersion::Version2026_07_28)
							{
								SelectedVersion = Version;
							}
							else
							{
								const FString SessionId = TEXT("provider-metadata-session");
								FServerAccessor::AddInitializedSession(Server, SessionId, Version);
								Request.Headers.Add(TEXT("Mcp-Session-Id"), {SessionId});
							}
							const TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
							Params->SetStringField(TEXT("uri"), Uri);
							TUniquePtr<FHttpServerResponse> Response;
							const FHttpResultCallback OnComplete = [&Response](TUniquePtr<FHttpServerResponse>&& Result) { Response = MoveTemp(Result); };
							if (bList && !bValid && Version != EProtocolVersion::Version2024_11_05) { AddExpectedError(TEXT("Omitting an invalid MCP resource descriptor"), EAutomationExpectedErrorFlags::Contains, 1); }
							TestTrue("The resource call is handled", FServerAccessor::ProcessJsonRpcCall(Server, Request, MakeShared<FJsonValueString>(TEXT("provider-metadata")), bList ? TEXT("resources/list") : TEXT("resources/read"), Params, SelectedVersion, OnComplete));
							TestTrue("Resource calls query provider descriptors", Provider->bListResourcesCalled);
							TestEqual("Only read calls invoke the provider read", Provider->bReadResourceCalled, !bList);
							FString CurrentJson;
							TestTrue("The provider object still serializes", FJsonSerializer::Serialize(Producer, TJsonWriterFactory<>::Create(&CurrentJson)));
							TestEqual("The provider object remains unchanged", CurrentJson, OriginalJson);
							if (!TestTrue("The resource call returned a response", Response.IsValid())) { return; }
							const bool bDescriptorValid = bValid || Version == EProtocolVersion::Version2024_11_05;
							const bool bAccepted = bList || bDescriptorValid;
							if (!TestEqual("Registered provider metadata uses the selected revision", Response->Code, bAccepted ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::ServerError)) { return; }
							const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
							if (!Envelope.IsValid()) { return; }
							TestEqual("The resource response retains the request ID", Envelope->GetStringField(TEXT("id")), FString(TEXT("provider-metadata")));
							if (bAccepted)
							{
								const TSharedPtr<FJsonObject>* Result = nullptr;
								if (!TestTrue("The resource result exists", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
								const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
								if (!TestTrue("The resource array exists", (*Result)->TryGetArrayField(bList ? TEXT("resources") : TEXT("contents"), Items))) { return; }
								const TSharedPtr<FJsonValue>* Item = Items->FindByPredicate([&Uri](const TSharedPtr<FJsonValue>& Value) { return Value.IsValid() && Value->AsObject()->GetStringField(TEXT("uri")) == Uri; });
								if (bList && !bDescriptorValid)
								{
									TestNull("The invalid descriptor is excluded", Item);
									return;
								}
								TestNotNull("The nonempty result includes the registered resource", Item);
								if (Item == nullptr) { return; }
								FString ActualJson;
								TestTrue("The returned resource serializes", FJsonSerializer::Serialize((*Item)->AsObject().ToSharedRef(), TJsonWriterFactory<>::Create(&ActualJson)));
								TestEqual("The returned resource retains the provider fields", ActualJson, OriginalJson);
							}
							else
							{
								TestFalse("Invalid provider metadata has no result", Envelope->HasField(TEXT("result")));
								const TSharedPtr<FJsonObject>* Error = nullptr;
								if (!TestTrue("The provider error exists", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
								TestEqual("Invalid provider metadata is an internal error", (*Error)->GetNumberField(TEXT("code")), -32603.0);
							}
						});
					}
				}
			});

			It("MetadataKeys", [this, Version]()
			{
				struct FMetadataKeyCase
				{
					const TCHAR* Name;
					const TCHAR* Key;
					bool bValid;
				};
				const FMetadataKeyCase Cases[] = {
					{TEXT("empty name"), TEXT(""), true},
					{TEXT("single letter name"), TEXT("a"), true},
					{TEXT("single digit name"), TEXT("0"), true},
					{TEXT("interior name punctuation"), TEXT("A-_.9"), true},
					{TEXT("empty prefixed name"), TEXT("com.example/"), true},
					{TEXT("single label prefix"), TEXT("a/value"), true},
					{TEXT("interior label hyphen and final digit"), TEXT("a-b9.c2/value"), true},
					{TEXT("uppercase prefix and name"), TEXT("COM.Example/Value"), true},
					{TEXT("June reserved prefix"), TEXT("mcp.dev/custom"), true},
					{TEXT("November reserved prefix"), TEXT("dev.mcp/custom"), true},
					{TEXT("nonreserved third label"), TEXT("com.example.mcp/custom"), true},
					{TEXT("punycode shaped prefix"), TEXT("xn--caf-dma.example/value"), true},
					{TEXT("non ASCII prefix letter"), TEXT("\u00e9.example/value"), false},
					{TEXT("non ASCII prefix digit"), TEXT("example\u0661/value"), false},
					{TEXT("non ASCII name letter"), TEXT("com.example/val\u00e9"), false},
					{TEXT("non ASCII name digit"), TEXT("com.example/value\u0661"), false},
					{TEXT("leading name hyphen"), TEXT("-value"), false},
					{TEXT("trailing name hyphen"), TEXT("value-"), false},
					{TEXT("leading name underscore"), TEXT("_value"), false},
					{TEXT("trailing name dot"), TEXT("value."), false},
					{TEXT("name space"), TEXT("a b"), false},
					{TEXT("name colon"), TEXT("a:b"), false},
					{TEXT("name control character"), TEXT("a\nb"), false},
					{TEXT("empty prefix"), TEXT("/value"), false},
					{TEXT("leading empty label"), TEXT(".com/value"), false},
					{TEXT("trailing empty label"), TEXT("com./value"), false},
					{TEXT("interior empty label"), TEXT("com..example/value"), false},
					{TEXT("leading label digit"), TEXT("1example/value"), false},
					{TEXT("leading label hyphen"), TEXT("-example/value"), false},
					{TEXT("trailing label hyphen"), TEXT("example-/value"), false},
					{TEXT("label underscore"), TEXT("ex_ample/value"), false},
					{TEXT("multiple slashes"), TEXT("com.example/value/extra"), false},
				};
				for (const FMetadataKeyCase& Case : Cases)
				{
					const FString Key = Case.Key;
					const bool bAccepted = Case.bValid || Version == EProtocolVersion::Version2024_11_05;
					Tests::RunTestCase(*this, FString::Printf(TEXT("%s %s"), bAccepted ? TEXT("preserves") : TEXT("rejects"), Case.Name), [this, Version, Key, bAccepted]()
					{
						const TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
						Metadata->SetStringField(Key, TEXT("producer-value"));
						const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
						Input->SetObjectField(TEXT("_meta"), Metadata);
						Input->SetArrayField(TEXT("content"), {});
						const TUniquePtr<FHttpServerResponse> Response = FServerAccessor::CreateResultResponse(MakeShared<FJsonValueString>(TEXT("metadata-key")), MakeShared<FJsonValueObject>(Input), Version, TEXT("tools/call"));
						TestEqual("The producer result remains unchanged", Input->Values.Num(), 2);
						TestEqual("The producer metadata retains its only key", Metadata->Values.Num(), 1);
						TestEqual("The producer value remains unchanged", Metadata->GetStringField(Key), FString(TEXT("producer-value")));
						if (!TestEqual("The HTTP status matches the selected key contract", Response->Code, bAccepted ? EHttpServerResponseCodes::Ok : EHttpServerResponseCodes::ServerError)) { return; }
						const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
						if (!TestTrue("The envelope exists", Envelope.IsValid())) { return; }
						TestEqual("The request ID remains unchanged", Envelope->GetStringField(TEXT("id")), FString(TEXT("metadata-key")));
						const TSharedPtr<FJsonObject>* Object = nullptr;
						if (bAccepted)
						{
							TestFalse("Valid output has no error", Envelope->HasField(TEXT("error")));
							if (!TestTrue("The result exists", Envelope->TryGetObjectField(TEXT("result"), Object))) { return; }
							const TSharedPtr<FJsonObject>* ResultMetadata = nullptr;
							if (!TestTrue("The metadata exists", (*Object)->TryGetObjectField(TEXT("_meta"), ResultMetadata))) { return; }
							TestEqual("The producer metadata value is retained", (*ResultMetadata)->GetStringField(Key), FString(TEXT("producer-value")));
						}
						else
						{
							TestFalse("Invalid output has no result", Envelope->HasField(TEXT("result")));
							TestEqual("The error envelope has no added metadata", Envelope->Values.Num(), 3);
							if (!TestTrue("The error exists", Envelope->TryGetObjectField(TEXT("error"), Object))) { return; }
							TestEqual("Invalid producer metadata is an internal error", (*Object)->GetNumberField(TEXT("code")), -32603.0);
						}
					});
				}

				Tests::RunTestCase(*this, "preserves arbitrary nested user metadata", [this, Version]()
				{
					const TSharedRef<FJsonObject> UserMetadata = MakeShared<FJsonObject>();
					UserMetadata->SetStringField(TEXT("not a protocol key"), TEXT("user-value"));
					const TSharedRef<FJsonObject> UserObject = MakeShared<FJsonObject>();
					UserObject->SetObjectField(TEXT("_meta"), UserMetadata);
					const TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
					Metadata->SetObjectField(TEXT("com.example/custom"), UserObject);
					const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
					Input->SetObjectField(TEXT("_meta"), Metadata);
					Input->SetObjectField(TEXT("structuredContent"), UserObject);
					Input->SetArrayField(TEXT("content"), {});
					const TUniquePtr<FHttpServerResponse> Response = FServerAccessor::CreateResultResponse(MakeShared<FJsonValueNumber>(9), MakeShared<FJsonValueObject>(Input), Version, TEXT("tools/call"));
					if (!TestEqual("Arbitrary nested JSON is accepted", Response->Code, EHttpServerResponseCodes::Ok)) { return; }
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					if (!TestTrue("The envelope exists", Envelope.IsValid())) { return; }
					const TSharedPtr<FJsonObject> Result = Envelope->GetObjectField(TEXT("result"));
					TestEqual("Structured content retains user metadata", Result->GetObjectField(TEXT("structuredContent"))->GetObjectField(TEXT("_meta"))->GetStringField(TEXT("not a protocol key")), FString(TEXT("user-value")));
					TestEqual("Extension data retains user metadata", Result->GetObjectField(TEXT("_meta"))->GetObjectField(TEXT("com.example/custom"))->GetObjectField(TEXT("_meta"))->GetStringField(TEXT("not a protocol key")), FString(TEXT("user-value")));
					TestEqual("The producer metadata retains its only key", Metadata->Values.Num(), 1);
					TestEqual("The producer user object retains its only field", UserObject->Values.Num(), 1);
					TestEqual("The producer user value remains unchanged", UserMetadata->GetStringField(TEXT("not a protocol key")), FString(TEXT("user-value")));
				});
			});

			It("ResultShape", [this, Version]()
			{
				Tests::RunTestCase(*this, "rejects null shared metadata", [this, Version]()
				{
					const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
					Input->SetField(TEXT("_meta"), nullptr);
					Input->SetArrayField(TEXT("content"), {});
					const TUniquePtr<FHttpServerResponse> Response = FServerAccessor::CreateResultResponse(MakeShared<FJsonValueNumber>(19), MakeShared<FJsonValueObject>(Input), Version, TEXT("tools/call"));
					TestEqual("The producer result retains both fields", Input->Values.Num(), 2);
					const FStringView MetadataField = TEXT("_meta");
					const TSharedPtr<FJsonValue>* Metadata = Input->Values.FindByHash(GetTypeHash(MetadataField), MetadataField);
					if (!TestNotNull("The producer retains the metadata entry", Metadata)) { return; }
					TestFalse("The producer metadata pointer remains null", Metadata->IsValid());
					if (!TestEqual("Malformed producer output returns HTTP 500", Response->Code, EHttpServerResponseCodes::ServerError)) { return; }
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					if (!TestTrue("The envelope exists", Envelope.IsValid())) { return; }
					TestFalse("Malformed producer output has no result", Envelope->HasField(TEXT("result")));
					TestEqual("The error envelope has no added metadata", Envelope->Values.Num(), 3);
					TestEqual("The error retains the request ID", Envelope->GetNumberField(TEXT("id")), 19.0);
					const TSharedPtr<FJsonObject>* Error = nullptr;
					if (!TestTrue("The error exists", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
					TestEqual("Malformed producer output is an internal error", (*Error)->GetNumberField(TEXT("code")), -32603.0);
				});

				const TSharedPtr<FJsonValue> Values[] = {MakeShared<FJsonValueNull>(), MakeShared<FJsonValueString>(TEXT("invalid")), MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>())};
				const TCHAR* Names[] = {TEXT("null"), TEXT("string"), TEXT("array")};
				for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(Values)); ++Index)
				{
					for (const bool bMetadata : {false, true})
					{
						const TSharedPtr<FJsonValue> Value = Values[Index];
						Tests::RunTestCase(*this, FString::Printf(TEXT("rejects %s %s"), Names[Index], bMetadata ? TEXT("metadata") : TEXT("result")), [this, Version, Value, bMetadata]()
						{
							TSharedPtr<FJsonValue> Input = Value;
							if (bMetadata)
							{
								const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
								Result->SetField(TEXT("_meta"), Value);
								Result->SetArrayField(TEXT("content"), {});
								Input = MakeShared<FJsonValueObject>(Result);
							}
							const TUniquePtr<FHttpServerResponse> Response = FServerAccessor::CreateResultResponse(MakeShared<FJsonValueNumber>(19), Input, Version, TEXT("tools/call"));
							if (!TestEqual("Malformed producer output returns HTTP 500", Response->Code, EHttpServerResponseCodes::ServerError)) { return; }
							const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
							if (!TestTrue("The envelope exists", Envelope.IsValid())) { return; }
							TestFalse("Malformed producer output has no result", Envelope->HasField(TEXT("result")));
							TestEqual("The error retains the request ID", Envelope->GetNumberField(TEXT("id")), 19.0);
							const TSharedPtr<FJsonObject>* Error = nullptr;
							if (!TestTrue("The error exists", Envelope->TryGetObjectField(TEXT("error"), Error))) { return; }
							TestEqual("Malformed producer output is an internal error", (*Error)->GetNumberField(TEXT("code")), -32603.0);
						});
					}
				}
			});

			for (const FString Method : {TEXT("server/discover"), TEXT("tools/list"), TEXT("resources/list"), TEXT("resources/read"), TEXT("tools/call"), TEXT("ping")})
			{
				It(FString::Printf(TEXT("formats %s at the outer result boundary"), *Method), [this, Version, Method]()
				{
					const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
					Input->SetStringField(TEXT("custom"), TEXT("unchanged"));
					if (Method == TEXT("tools/call"))
					{
						Input->SetArrayField(TEXT("content"), {});
					}
					const int32 OriginalFieldCount = Input->Values.Num();
					const TSharedPtr<FJsonValue> RequestId = MakeShared<FJsonValueString>(TEXT("request"));
					const FString SessionId = TEXT("legacy-session");
					const TUniquePtr<FHttpServerResponse> Response = FServerAccessor::CreateResultResponse(RequestId, MakeShared<FJsonValueObject>(Input), Version, Method, &SessionId);
					TestEqual("The HTTP status is OK", Response->Code, EHttpServerResponseCodes::Ok);
					TestFalse("The response has no streaming flags", EnumHasAnyFlags(Response->Flags, EHttpServerResponseFlags::MultipleWriteStream | EHttpServerResponseFlags::HasAdditionalWrites));
					TestEqual("Only legacy responses return a session header", Response->Headers.Contains(TEXT("Mcp-Session-Id")), Version != EProtocolVersion::Version2026_07_28);
					const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
					if (!TestTrue("The envelope exists", Envelope.IsValid())) { return; }
					TestEqual("The JSON-RPC version is unchanged", Envelope->GetStringField(TEXT("jsonrpc")), FString(TEXT("2.0")));
					TestEqual("The request ID is unchanged", Envelope->GetStringField(TEXT("id")), FString(TEXT("request")));
					TestFalse("No error is returned", Envelope->HasField(TEXT("error")));
					TestFalse("The envelope has no resultType", Envelope->HasField(TEXT("resultType")));
					const TSharedPtr<FJsonObject>* Result = nullptr;
					if (!TestTrue("The result is an object", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
					TestEqual("Custom result fields are unchanged", (*Result)->GetStringField(TEXT("custom")), FString(TEXT("unchanged")));
					if (Version == EProtocolVersion::Version2026_07_28)
					{
						TestEqual("The modern result is complete", (*Result)->GetStringField(TEXT("resultType")), FString(TEXT("complete")));
						const TSharedPtr<FJsonObject>* Metadata = nullptr;
						if (!TestTrue("The modern result has metadata", (*Result)->TryGetObjectField(TEXT("_meta"), Metadata))) { return; }
						const TSharedPtr<FJsonObject>* ServerInfo = nullptr;
						if (!TestTrue("The metadata identifies the server", (*Metadata)->TryGetObjectField(TEXT("io.modelcontextprotocol/serverInfo"), ServerInfo))) { return; }
						TestEqual("The server name is stable", (*ServerInfo)->GetStringField(TEXT("name")), FString(DefaultServerName));
						TestEqual("The implementation version excludes the branch", (*ServerInfo)->GetStringField(TEXT("version")), FEngineVersion::Current().ToString(EVersionComponent::Changelist));
					}
					else
					{
						TestFalse("Legacy results have no added resultType", (*Result)->HasField(TEXT("resultType")));
						TestFalse("Legacy results have no added metadata", (*Result)->HasField(TEXT("_meta")));
					}
					const bool bCacheable = Version == EProtocolVersion::Version2026_07_28 && Method != TEXT("tools/call") && Method != TEXT("ping");
					TestEqual("Cache lifetime is added only to cacheable modern results", (*Result)->HasField(TEXT("ttlMs")), bCacheable);
					TestEqual("Cache scope is added only to cacheable modern results", (*Result)->HasField(TEXT("cacheScope")), bCacheable);
					if (bCacheable)
					{
						TestEqual("The result is immediately stale", (*Result)->GetNumberField(TEXT("ttlMs")), 0.0);
						TestEqual("The cache is private", (*Result)->GetStringField(TEXT("cacheScope")), FString(TEXT("private")));
					}
					TestEqual("Formatting does not add fields to the input", Input->Values.Num(), OriginalFieldCount);
				});
			}

			It("keeps tool failures in the result", [this, Version]()
			{
				TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
				Input->SetBoolField(TEXT("isError"), true);
				Input->SetArrayField(TEXT("content"), {});
				const TUniquePtr<FHttpServerResponse> Response = FServerAccessor::CreateResultResponse(MakeShared<FJsonValueNumber>(42), MakeShared<FJsonValueObject>(Input), Version, TEXT("tools/call"));
				const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
				if (!TestTrue("The envelope exists", Envelope.IsValid())) { return; }
				TestEqual("The numeric ID is unchanged", Envelope->GetNumberField(TEXT("id")), 42.0);
				TestFalse("A tool failure is not a JSON-RPC error", Envelope->HasField(TEXT("error")));
				const TSharedPtr<FJsonObject>* Result = nullptr;
				if (!TestTrue("The tool result exists", Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
				TestTrue("The tool failure is retained", (*Result)->GetBoolField(TEXT("isError")));
				TestEqual("Only modern tool failures have resultType", (*Result)->HasField(TEXT("resultType")), Version == EProtocolVersion::Version2026_07_28);
				TestFalse("Tool failures have no cache lifetime", (*Result)->HasField(TEXT("ttlMs")));
			});
		});
	}

	It("preserves producer metadata when adding instance metadata", [this]()
	{
		using namespace UE::ModelContextProtocol;
		const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		const TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
		Metadata->SetStringField(TEXT("example.com/custom"), TEXT("preserved"));
		Input->SetObjectField(TEXT("_meta"), Metadata);
		for (const FProtocolVersionInfo& Entry : GetProtocolVersions())
		{
			const FString Method = Entry.Selection == EProtocolVersionSelection::Initialization ? TEXT("initialize") : TEXT("server/discover");
			const TUniquePtr<FHttpServerResponse> Response = FServerAccessor::CreateResultResponse(MakeShared<FJsonValueNumber>(1), MakeShared<FJsonValueObject>(Input), Entry.Version, Method);
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			const TSharedPtr<FJsonObject>* Result = nullptr;
			if (!TestTrue("The response has a result", Envelope->TryGetObjectField(TEXT("result"), Result)) || !Result || !Result->IsValid()) { return; }
			const TSharedPtr<FJsonObject>* ResultMetadata = nullptr;
			if (!TestTrue("The result has metadata", (*Result)->TryGetObjectField(TEXT("_meta"), ResultMetadata)) || !ResultMetadata || !ResultMetadata->IsValid()) { return; }
			TestEqual("Producer metadata remains in the response", (*ResultMetadata)->GetStringField(TEXT("example.com/custom")), FString(TEXT("preserved")));
			TestTrue("Instance metadata is added", (*ResultMetadata)->HasTypedField<EJson::Object>(TEXT("com.epicgames.unrealengine/instance")));
			TestEqual("Producer metadata is not modified", Metadata->Values.Num(), 1);
			TestEqual("Producer result is not modified", Input->Values.Num(), 1);
		}
	});

	It("omits unknown Perforce clients and reports explicit client hints", [this]()
	{
		const FString PreviousClient = FPlatformMisc::GetEnvironmentVariable(TEXT("P4CLIENT"));
		ON_SCOPE_EXIT { FPlatformMisc::SetEnvironmentVar(TEXT("P4CLIENT"), *PreviousClient); };
		FString CommandLineClient;
		const bool bHasCommandLineClient = FParse::Value(FCommandLine::Get(), TEXT("P4Client="), CommandLineClient);
		for (const FString& Client : {FString(), FString(TEXT("InstanceMetadataTestClient"))})
		{
			FPlatformMisc::SetEnvironmentVar(TEXT("P4CLIENT"), *Client);
			const TUniquePtr<FHttpServerResponse> Response = FServerAccessor::CreateResultResponse(MakeShared<FJsonValueNumber>(1), MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()), UE::ModelContextProtocol::EProtocolVersion::Version2025_11_25, TEXT("initialize"));
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid()) { return; }
			const TSharedPtr<FJsonObject>* Result = nullptr;
			if (!TestTrue("The response has a result", Envelope->TryGetObjectField(TEXT("result"), Result)) || !Result || !Result->IsValid()) { return; }
			const TSharedPtr<FJsonObject>* Metadata = nullptr;
			if (!TestTrue("The result has metadata", (*Result)->TryGetObjectField(TEXT("_meta"), Metadata)) || !Metadata || !Metadata->IsValid()) { return; }
			const TSharedPtr<FJsonObject>* Instance = nullptr;
			if (!TestTrue("The metadata identifies the instance", (*Metadata)->TryGetObjectField(TEXT("com.epicgames.unrealengine/instance"), Instance)) || !Instance || !Instance->IsValid()) { return; }
			const FString ExpectedClient = bHasCommandLineClient ? CommandLineClient : Client;
			TestEqual("Only known client names are included", (*Instance)->HasField(TEXT("perforceClient")), !ExpectedClient.IsEmpty());
			if (!ExpectedClient.IsEmpty())
			{
				TestEqual("The command line takes precedence over the environment", (*Instance)->GetStringField(TEXT("perforceClient")), ExpectedClient);
			}
		}
	});

	It("preserves ordinary tool structured content beyond the task depth limit", [this]()
	{
		const TSharedRef<FJsonObject> StructuredContent = MakeShared<FJsonObject>();
		TSharedRef<FJsonObject> Leaf = StructuredContent;
		for (int32 Depth = 1; Depth <= MaximumJsonContainerDepth; ++Depth)
		{
			const TSharedRef<FJsonObject> Child = MakeShared<FJsonObject>();
			Leaf->SetObjectField(TEXT("child"), Child);
			Leaf = Child;
		}
		Leaf->SetBoolField(TEXT("reachedLimit"), true);
		const auto Result = MakeShared<FJsonObject>();
		Result->SetArrayField(TEXT("content"), {});
		Result->SetObjectField(TEXT("structuredContent"), StructuredContent);
		for (const EProtocolVersion Version : { EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28 })
		{
			const auto Response = FServerAccessor::CreateResultResponse(MakeShared<FJsonValueNumber>(1), MakeShared<FJsonValueObject>(Result), Version, TEXT("tools/call"));
			const auto Envelope = ParseResponse(*Response);
			if (!Envelope.IsValid())
			{
				AddError(TEXT("The tool reply must parse"));
				return;
			}
			const TSharedPtr<FJsonObject>* WireResult = nullptr;
			if (!Envelope->TryGetObjectField(TEXT("result"), WireResult) || !WireResult || !WireResult->IsValid())
			{
				AddError(TEXT("The tool reply must contain a result"));
				return;
			}
			const auto WireContent = (*WireResult)->TryGetField(TEXT("structuredContent"));
			TestTrue("The result preserves the entire nested value", WireContent && FJsonValue::CompareEqual(FJsonValueObject(StructuredContent), *WireContent));
		}
	});

	It("does not modify shared metadata or nested tool and resource content", [this]()
	{
		const TSharedRef<FJsonObject> Input = MakeShared<FJsonObject>();
		const TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
		const TSharedRef<FJsonObject> Nested = MakeShared<FJsonObject>();
		Nested->SetStringField(TEXT("resultType"), TEXT("tool-owned"));
		Nested->SetStringField(TEXT("uri"), TEXT("test://shared-content"));
		Nested->SetStringField(TEXT("text"), TEXT("shared-resource"));
		const int32 OriginalNestedFieldCount = Nested->Values.Num();
		Metadata->SetObjectField(TEXT("custom"), Nested);
		Metadata->SetStringField(TEXT("io.modelcontextprotocol/serverInfo"), TEXT("inner-server"));
		Input->SetObjectField(TEXT("_meta"), Metadata);
		Input->SetObjectField(TEXT("structuredContent"), Nested);
		Input->SetArrayField(TEXT("content"), {MakeShared<FJsonValueObject>(Nested)});
		Input->SetArrayField(TEXT("contents"), {MakeShared<FJsonValueObject>(Nested)});
		Input->SetStringField(TEXT("resultType"), TEXT("inner-result"));
		Input->SetNumberField(TEXT("ttlMs"), 5000);
		Input->SetStringField(TEXT("cacheScope"), TEXT("public"));
		const TSharedPtr<FJsonValue> InputValue = MakeShared<FJsonValueObject>(Input);
		const TSharedPtr<FJsonValue> RequestId = MakeShared<FJsonValueString>(TEXT("shared"));
		const TUniquePtr<FHttpServerResponse> LegacyBefore = FServerAccessor::CreateResultResponse(RequestId, InputValue, EProtocolVersion::Version2025_11_25, TEXT("resources/read"));
		const TUniquePtr<FHttpServerResponse> Modern = FServerAccessor::CreateResultResponse(RequestId, InputValue, EProtocolVersion::Version2026_07_28, TEXT("resources/read"));
		const TUniquePtr<FHttpServerResponse> LegacyAfter = FServerAccessor::CreateResultResponse(RequestId, InputValue, EProtocolVersion::Version2025_11_25, TEXT("resources/read"));
		TestTrue("A modern response cannot alter a later legacy response", LegacyBefore->Body == LegacyAfter->Body);
		TestEqual("Original metadata remains unchanged", Metadata->GetStringField(TEXT("io.modelcontextprotocol/serverInfo")), FString(TEXT("inner-server")));
		TestEqual("Nested content has no added fields", Nested->Values.Num(), OriginalNestedFieldCount);
		const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Modern);
		if (!TestTrue("The envelope exists", Envelope.IsValid())) { return; }
		const TSharedPtr<FJsonObject> Result = Envelope->GetObjectField(TEXT("result"));
		TestEqual("The outer result is complete", Result->GetStringField(TEXT("resultType")), FString(TEXT("complete")));
		TestEqual("The outer cache lifetime is reset", Result->GetNumberField(TEXT("ttlMs")), 0.0);
		TestEqual("The outer cache scope is private", Result->GetStringField(TEXT("cacheScope")), FString(TEXT("private")));
		TestEqual("Custom metadata remains present", Result->GetObjectField(TEXT("_meta"))->GetObjectField(TEXT("custom"))->GetStringField(TEXT("resultType")), FString(TEXT("tool-owned")));
		TestEqual("Structured content remains unchanged", Result->GetObjectField(TEXT("structuredContent"))->GetStringField(TEXT("resultType")), FString(TEXT("tool-owned")));
		for (const FString Field : {TEXT("content"), TEXT("contents")})
		{
			const TArray<TSharedPtr<FJsonValue>>& Content = Result->GetArrayField(Field);
			if (!TestEqual("Content has one item", Content.Num(), 1)) { return; }
			TestTrue("Nested content retains all shared fields", FJsonValue::CompareEqual(FJsonValueObject(Nested), *Content[0]));
			TestEqual("Nested content retains its own resultType", Content[0]->AsObject()->GetStringField(TEXT("resultType")), FString(TEXT("tool-owned")));
			TestEqual("Nested content has no transport metadata", Content[0]->AsObject()->Values.Num(), OriginalNestedFieldCount);
		}
	});

	It("keeps JSON-RPC errors outside result formatting", [this]()
	{
		const TUniquePtr<FHttpServerResponse> Response = FServerAccessor::CreateErrorResponse(MakeShared<FJsonValueNull>(), -32602, TEXT("Invalid parameters"));
		const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
		if (!TestTrue("The envelope exists", Envelope.IsValid())) { return; }
		TestEqual("The HTTP rejection status is unchanged", Response->Code, EHttpServerResponseCodes::BadRequest);
		const TSharedPtr<FJsonValue> RequestId = Envelope->TryGetField(TEXT("id"));
		if (!TestTrue("The error has a request ID", RequestId.IsValid())) { return; }
		TestTrue("An unknown request ID is null", RequestId->IsNull());
		TestFalse("Errors have no result", Envelope->HasField(TEXT("result")));
		TestEqual("The envelope has only JSON-RPC error fields", Envelope->Values.Num(), 3);
		const TSharedPtr<FJsonObject> Error = Envelope->GetObjectField(TEXT("error"));
		TestEqual("The error code is unchanged", Error->GetNumberField(TEXT("code")), -32602.0);
		TestEqual("The error contains no result metadata", Error->Values.Num(), 2);
	});

	It("rejects malformed modern results without adding result metadata to the error", [this]()
	{
		TArray<TSharedPtr<FJsonValue>> InvalidResults = {nullptr, MakeShared<FJsonValueNull>(), MakeShared<FJsonValueString>(TEXT("invalid")), MakeShared<FJsonValueObject>(TSharedPtr<FJsonObject>())};
		const TSharedRef<FJsonObject> InvalidMetadata = MakeShared<FJsonObject>();
		InvalidMetadata->SetStringField(TEXT("_meta"), TEXT("invalid"));
		InvalidResults.Add(MakeShared<FJsonValueObject>(InvalidMetadata));
		for (const TSharedPtr<FJsonValue>& Input : InvalidResults)
		{
			const TUniquePtr<FHttpServerResponse> Response = FServerAccessor::CreateResultResponse(MakeShared<FJsonValueNumber>(7), Input, EProtocolVersion::Version2026_07_28, TEXT("tools/call"));
			TestEqual("Invalid server output returns HTTP 500", Response->Code, EHttpServerResponseCodes::ServerError);
			const TSharedPtr<FJsonObject> Envelope = ParseResponse(*Response);
			if (!TestTrue("The error envelope exists", Envelope.IsValid())) { return; }
			TestFalse("No result is returned", Envelope->HasField(TEXT("result")));
			TestEqual("The request ID is retained", Envelope->GetNumberField(TEXT("id")), 7.0);
			TestEqual("The error envelope has no metadata", Envelope->Values.Num(), 3);
			const TSharedPtr<FJsonObject> Error = Envelope->GetObjectField(TEXT("error"));
			TestEqual("The error is internal", Error->GetNumberField(TEXT("code")), -32603.0);
			TestEqual("The error has no result fields", Error->Values.Num(), 2);
		}
	});

	It("keeps initialization within the configured protocol maximum", [this]()
	{
		UModelContextProtocolSettings* Settings = GetMutableDefault<UModelContextProtocolSettings>();
		const EProtocolVersion PreviousMaximumProtocolVersion = Settings->MaximumProtocolVersion;
		ON_SCOPE_EXIT { Settings->MaximumProtocolVersion = PreviousMaximumProtocolVersion; };
		for (const EProtocolVersion Maximum : {EProtocolVersion::Version2024_11_05, EProtocolVersion::Version2025_06_18, EProtocolVersion::Version2025_11_25, EProtocolVersion::Version2026_07_28})
		{
			Settings->MaximumProtocolVersion = Maximum;
			FModelContextProtocolServer Server;
			const FCapturedResponse Response = FServerAccessor::RunInitializeAndCaptureResponse(Server);
			TSharedPtr<FJsonObject> Envelope;
			if (!TestTrue(TEXT("configured initialization response parses"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response.Body), Envelope))) { return; }
			const TSharedPtr<FJsonObject>* Result = nullptr;
			if (!TestTrue(TEXT("configured initialization returns a result"), Envelope->TryGetObjectField(TEXT("result"), Result))) { return; }
			const EProtocolVersion Expected = Maximum == EProtocolVersion::Version2026_07_28 ? EProtocolVersion::Version2025_11_25 : Maximum;
			TestEqual(TEXT("initialization follows the configured maximum"), (*Result)->GetStringField(TEXT("protocolVersion")), FString(ToString(Expected)));
		}
	});
}

#endif
