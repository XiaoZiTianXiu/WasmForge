// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ToolsetRegistry.h"

#if WITH_EDITOR

#include "CoreGlobals.h"
#include "Delegates/IDelegateInstance.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Kismet2/BlueprintImpl.h"
#include "Misc/AutomationTest.h"
#include "Tasks/Task.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/StrongObjectPtr.h"

#include "ToolsetRegistryTestFlags.h"
#include "ToolsetRegistryTestFactory.h"
#include "ToolsetRegistry/DelegateHandle.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "ToolsetRegistry/Toolset.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "FakeToolset.h"
#include "FakeConverter.h"
#include "ScopedSpatialConverterAxisOverride.h"
#include "ToolsetRegistryTestPermissionProvider.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::ToolsetRegistry
{
	BEGIN_DEFINE_SPEC(
		FToolsetDescriptorSpec,
		"AIAssistant.ToolsetRegistry.ToolsetDescriptor",
		ToolsetRegistryTest::Flags)
	END_DEFINE_SPEC(FToolsetDescriptorSpec)

	void FToolsetDescriptorSpec::Define()
	{
		Describe(TEXT("FromString"), [this]
		{
			It(TEXT("splits a valid name into its toolset and tool names"), [this]
			{
				TValueOrError<FToolDescriptor, FString> Descriptor =
					FToolDescriptor::FromString(TEXT("ToolsetName.ToolName"));
				TestTrue(TEXT("FromString_Valid"), Descriptor.HasValue());
				FToolDescriptor* Value = Descriptor.TryGetValue();
				if (TestNotNull(TEXT("FromString_Valid_FoundValue"), Value))
				{
					TestEqual(TEXT("FromString_Valid_ToolsetName"),
						Value->ToolsetName, TEXT("ToolsetName"));
					TestEqual(TEXT("FromString_Valid_ToolName"), Value->ToolName, TEXT("ToolName"));
				}
			});

			It(TEXT("rejects a name without a dot"), [this]
			{
				TValueOrError<FToolDescriptor, FString> Descriptor =
					FToolDescriptor::FromString(TEXT("InvalidToolNameWithoutDot"));
				TestTrue(TEXT("FromString_Invalid_MissingDot"), Descriptor.HasError());
				TestEqual(
					TEXT("FromString_Invalid_MissingDot_String"),
					Descriptor.GetError(),
					TEXT("Invalid tool name format. Expected format: ")
					TEXT("ToolsetName.ToolName, got InvalidToolNameWithoutDot"));
			});

			It(TEXT("rejects a name with an empty toolset name"), [this]
			{
				TValueOrError<FToolDescriptor, FString> Descriptor =
					FToolDescriptor::FromString(TEXT(".ToolNameWithoutToolset"));
				TestTrue(TEXT("FromString_Invalid_MissingToolsetName"), Descriptor.HasError());
				TestEqual(
					TEXT("FromString_Invalid_MissingToolsetName_String"),
					Descriptor.GetError(),
					TEXT("Invalid tool name format. Expected format: ")
					TEXT("ToolsetName.ToolName, got .ToolNameWithoutToolset"));
			});

			It(TEXT("rejects a name with an empty tool name"), [this]
			{
				TValueOrError<FToolDescriptor, FString> Descriptor =
					FToolDescriptor::FromString(TEXT("ToolsetWithoutToolname."));
				TestTrue(TEXT("FromString_Invalid_MissingToolName"), Descriptor.HasError());
				TestEqual(
					TEXT("FromString_Invalid_MissingToolName_String"),
					Descriptor.GetError(),
					TEXT("Invalid tool name format. Expected format: ")
					TEXT("ToolsetName.ToolName, got ToolsetWithoutToolname."));
			});

			It(TEXT("splits a name with several dots at the last one"), [this]
			{
				TValueOrError<FToolDescriptor, FString> Descriptor =
					FToolDescriptor::FromString(TEXT("Complex.Toolset.Name.ToolName"));
				TestTrue(TEXT("FromString_Valid_MultipleDots"), Descriptor.HasValue());
				FToolDescriptor* Value = Descriptor.TryGetValue();
				if (!Value)
				{
					return;
				}
				TestEqual(
					TEXT("FromString_Valid_MultipleDots_ToolsetName"),
					Descriptor.TryGetValue()->ToolsetName,
					TEXT("Complex.Toolset.Name"));
				TestEqual(
					TEXT("FromString_Valid_MultipleDots_ToolName"),
					Descriptor.TryGetValue()->ToolName,
					TEXT("ToolName"));
			});
		});
	}

	BEGIN_DEFINE_SPEC(
		FToolsetRegistrySpec,
		"AIAssistant.ToolsetRegistry.ToolsetRegistry",
		ToolsetRegistryTest::Flags)
	END_DEFINE_SPEC(FToolsetRegistrySpec)

	void FToolsetRegistrySpec::Define()
	{
		It(TEXT("keeps each registry's membership independent of other registries"), [this]
		{
			TSharedRef<FToolsetRegistry> FirstRegistry = FToolsetRegistry::Create();
			TSharedRef<FToolsetRegistry> SecondRegistry = FToolsetRegistry::Create();
			TSharedPtr<FToolset> SharedToolset = MakeShared<FFakeToolset>(TEXT("Shared"));
			TSharedPtr<FToolset> FirstToolset = MakeShared<FFakeToolset>(TEXT("HostSpecific"));
			TSharedPtr<FToolset> SecondToolset = MakeShared<FFakeToolset>(TEXT("HostSpecific"));
			TestTrue(TEXT("First shared registration"),
				FirstRegistry->RegisterToolset(SharedToolset));
			TestTrue(TEXT("Second shared registration"),
				SecondRegistry->RegisterToolset(SharedToolset));
			TestTrue(TEXT("First host-specific registration"),
				FirstRegistry->RegisterToolset(FirstToolset));
			TestTrue(TEXT("Second host-specific registration"),
				SecondRegistry->RegisterToolset(SecondToolset));
			TestEqual(TEXT("First shared toolset"),
				FirstRegistry->Find(TEXT("Shared")), SharedToolset);
			TestEqual(TEXT("Second shared toolset"),
				SecondRegistry->Find(TEXT("Shared")), SharedToolset);
			TestEqual(TEXT("First host-specific toolset"),
				FirstRegistry->Find(TEXT("HostSpecific")), FirstToolset);
			TestEqual(TEXT("Second host-specific toolset"),
				SecondRegistry->Find(TEXT("HostSpecific")), SecondToolset);
		});

		Describe(TEXT("Registration"), [this]
		{
			It(TEXT("accepts a valid toolset"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();

				TSharedPtr<FToolset> ValidToolsetHandler = MakeShared<FFakeToolset>(TEXT("Fake"));
				TestTrue(
					TEXT("RegisterToolsetHandler_Valid"),
					Registry->RegisterToolset(ValidToolsetHandler));
			});

			It(TEXT("rejects a toolset that is already registered"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FToolset> ValidToolsetHandler = MakeShared<FFakeToolset>(TEXT("Fake"));
				Registry->RegisterToolset(ValidToolsetHandler);

				AddExpectedError(TEXT("Toolset 'Fake' already registered.*"),
					EAutomationExpectedMessageFlags::Contains, 1, true);
				TestFalse(
					TEXT("RegisterToolsetHandler_Duplicate"),
					Registry->RegisterToolset(ValidToolsetHandler));
			});
		});

		Describe(TEXT("Unregistration"), [this]
		{
			It(TEXT("accepts a registered toolset"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FToolset> ValidToolsetHandler = MakeShared<FFakeToolset>(TEXT("Fake"));
				Registry->RegisterToolset(ValidToolsetHandler);

				TestTrue(
					TEXT("UnregisterToolsetHandler_Valid"),
					Registry->UnregisterToolset(ValidToolsetHandler));
			});

			It(TEXT("rejects a toolset that was never registered"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				Registry->RegisterToolset(MakeShared<FFakeToolset>(TEXT("Fake")));

				TSharedPtr<FToolset> UnregisteredToolsetHandler =
					MakeShared<FFakeToolset>(TEXT("AnotherFake"));
				AddExpectedError(TEXT("Toolset 'AnotherFake' not registered"));
				TestFalse(
					TEXT("UnregisterToolsetHandler_NotRegistered"),
					Registry->UnregisterToolset(UnregisteredToolsetHandler));
			});

			It(TEXT("rejects a toolset that was already unregistered"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FToolset> ValidToolsetHandler = MakeShared<FFakeToolset>(TEXT("Fake"));
				Registry->RegisterToolset(ValidToolsetHandler);
				Registry->UnregisterToolset(ValidToolsetHandler);

				AddExpectedError(TEXT("Toolset 'Fake' not registered"));
				TestFalse(
					TEXT("UnregisterToolsetHandler_AlreadyUnregistered"),
					Registry->UnregisterToolset(ValidToolsetHandler));
			});
		});

		Describe(TEXT("Find"), [this]
		{
			It(TEXT("returns each registered toolset by name"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FToolset> Fake = MakeShared<FFakeToolset>(TEXT("Fake"));
				TSharedPtr<FToolset> AnotherFake = MakeShared<FFakeToolset>(TEXT("AnotherFake"));
				Registry->RegisterToolset(Fake);
				Registry->RegisterToolset(AnotherFake);

				TSharedPtr<FToolset> FoundToolsetHandler = Registry->Find(TEXT("Fake"));
				TestTrue(
					TEXT("FindToolsetHandler_Registered_NotNull"), FoundToolsetHandler.IsValid());
				if (!FoundToolsetHandler)
				{
					return;
				}
				TestEqual(TEXT("FindToolsetHandler_Registered_Correct"), FoundToolsetHandler, Fake);

				FoundToolsetHandler = Registry->Find(TEXT("AnotherFake"));
				TestTrue(TEXT("FindToolsetHandler_AnotherRegistered_NotNull"),
					FoundToolsetHandler.IsValid());
				if (!FoundToolsetHandler)
				{
					return;
				}
				TestEqual(
					TEXT("FindToolsetHandler_AnotherRegistered_Correct"),
					FoundToolsetHandler, AnotherFake);
			});

			It(TEXT("logs an error for an unregistered toolset when asked to"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FToolset> Fake = MakeShared<FFakeToolset>(TEXT("Fake"));
				Registry->RegisterToolset(Fake);

				AddExpectedError(TEXT("Toolset 'NonExistentToolset' not found"));
				TSharedPtr<FToolset> FoundToolsetHandler =
					Registry->Find(TEXT("NonExistentToolset"), true);
				TestFalse(TEXT("FindToolsetHandler_Unregistered"), FoundToolsetHandler.IsValid());
			});

			It(TEXT("reports the closest registered toolsets for an unregistered toolset"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FToolset> Fake = MakeShared<FFakeToolset>(TEXT("Fake"));
				Registry->RegisterToolset(Fake);

				FString ErrorMessage;
				TSharedPtr<FToolset> FoundToolsetHandler =
					Registry->Find(TEXT("NonExistentToolset"), false, &ErrorMessage);
				TestFalse(
					TEXT("FindToolsetHandler_UnregisteredWithErrorMessage_Found"),
					FoundToolsetHandler.IsValid());
				TestEqual(
					TEXT("FindToolsetHandler_UnregisteredWithErrorMessage_ErrorMessage"),
					ErrorMessage,
					TEXT("Toolset 'NonExistentToolset' not found. ")
					TEXT("Closest registered toolsets: Fake"));
			});
		});

		Describe(TEXT("ForEachToolset"), [this]
		{
			It(TEXT("visits every registered toolset"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FToolset> Fake = MakeShared<FFakeToolset>(TEXT("Fake"));
				TSharedPtr<FToolset> AnotherFake = MakeShared<FFakeToolset>(TEXT("AnotherFake"));
				Registry->RegisterToolset(Fake);
				Registry->RegisterToolset(AnotherFake);

				TArray<FString> VisitedNames;
				Registry->ForEachToolset([&VisitedNames](const FString& Name, const FToolset&)
					{
						VisitedNames.Add(Name);
					});

				FString VisitedNamesString = FString::Join(VisitedNames, TEXT(", "));
				for (const auto& Toolset : TArray<TSharedPtr<FToolset>>({ Fake, AnotherFake }))
				{
					TestTrue(
						FString::Printf(
							TEXT("VisitedNames (%s) contains %s"), *VisitedNamesString,
							*Toolset->GetToolsetName()),
						VisitedNames.Contains(Toolset->GetToolsetName()));
				}
			});
		});

		Describe(TEXT("ExecuteTool"), [this]
		{
			It(TEXT("returns the tool's result"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();

				TSharedPtr<FToolset> ValidToolsetHandler = MakeShared<FFakeToolset>(TEXT("Fake"));
				TestTrue(
					TEXT("RegisterToolsetHandler_Valid"),
					Registry->RegisterToolset(ValidToolsetHandler));

				FString InputArguments(TEXT(R"({\"input\": \"value\"})"));

				Registry->ExecuteTool(TEXT("Fake.SomeTool"), InputArguments)
					.Next([this](TValueOrError<FString, FString> Result)
						{
							TestTrue(TEXT("ExecuteTool_SuccessValue"), Result.HasValue());
							TestEqual(
								TEXT("ExecuteTool_ResultJson"),
								Result.StealValue(),
								FFakeToolset::SUCCESSFUL_RESULT);
						})
					.Wait();
			});

			It(TEXT("reports an unknown tool in a registered toolset"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();

				TSharedPtr<FToolset> ValidToolsetHandler = MakeShared<FFakeToolset>(TEXT("Fake"));
				TestTrue(
					TEXT("RegisterToolsetHandler_Valid"),
					Registry->RegisterToolset(ValidToolsetHandler));

				Registry->ExecuteTool(TEXT("Fake.SomeNonexistantTool"), FString())
					.Next([this](TValueOrError<FString, FString> Result)
						{
							TestTrue(TEXT("NonexistantToolset_HasError"), Result.HasError());
							TestEqual(
								TEXT("ExecuteTool_InvalidTool_Message"),
								*Result.GetError(),
								TEXT("Tool not found"));
						})
					.Wait();
			});

			It(TEXT("reports an unregistered toolset and the closest matches"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();

				TSharedPtr<FToolset> ValidToolsetHandler = MakeShared<FFakeToolset>(TEXT("Fake"));
				TestTrue(
					TEXT("RegisterToolsetHandler_Valid"),
					Registry->RegisterToolset(ValidToolsetHandler));

				AddExpectedError(TEXT("Toolset 'InvalidTool' not found"));
				Registry->ExecuteTool(TEXT("InvalidTool.SolveHaltingProblem"), FString())
					.Next([this](TValueOrError<FString, FString> Result)
						{
							TestTrue(TEXT("ExecuteTool_InvalidToolset_HasError"),
								Result.HasError());
							TestEqual(
								TEXT("ExecuteTool_InvalidToolset_Message"),
								*Result.GetError(),
								TEXT("Toolset 'InvalidTool' not found. ")
								TEXT("Closest registered toolsets: Fake"));
						})
					.Wait();
			});

			It(TEXT("rejects a tool name without a toolset qualifier"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();

				TSharedPtr<FToolset> ValidToolsetHandler = MakeShared<FFakeToolset>(TEXT("Fake"));
				TestTrue(
					TEXT("RegisterToolsetHandler_Valid"),
					Registry->RegisterToolset(ValidToolsetHandler));

				AddExpectedError(
					TEXT("Invalid tool name format. Expected format: ToolsetName.ToolName.*"),
					EAutomationExpectedMessageFlags::Contains, 1, true);
				Registry->ExecuteTool(TEXT("ToolCallThatDoesNotHaveADot"), FString())
					.Next([this](TValueOrError<FString, FString> Result)
						{
							TestTrue(
								TEXT("ExecuteTool_InvalidToolName_HasError"), Result.HasError());
							TestEqual(
								TEXT("ExecuteTool_InvalidToolName_ResultJson"),
								*Result.GetError(),
								TEXT("Invalid tool name format. ")
								TEXT("Expected format: ToolsetName.ToolName"));
						})
					.Wait();
			});
		});

		Describe(TEXT("GetToolsetJsonSchemas"), [this]
		{
			It(TEXT("returns no schemas when no toolset is registered"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TestEqual(TEXT("SchemaCount"), Registry->GetToolsetJsonSchemas().Num(), 0);
				TestEqual(
					TEXT("AsJsonArray"),
					ToJsonArrayString(Registry->GetToolsetJsonSchemas()),
					TEXT("[]"));
			});

			It(TEXT("returns the schema of a single registered toolset"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FToolset> ToolsetHandler = MakeShared<FFakeToolset>(TEXT("Fake"));
				TestTrue(
					TEXT("RegisterToolsetHandler_Valid"),
					Registry->RegisterToolset(ToolsetHandler));

				const TArray<FToolsetJsonSchema> Schemas = Registry->GetToolsetJsonSchemas();
				if (!TestEqual(TEXT("SchemaCount"), Schemas.Num(), 1))
				{
					return;
				}
				TestEqual(TEXT("ToolNames"), Schemas[0].ListToolNames(), {TEXT("Fake.SomeTool")});
				TestEqual(
					TEXT("AsJsonArray"),
					ToJsonArrayString(Schemas),
					FString(TEXT(R"json([{"name":"Fake","tools":)json")
						TEXT(R"json([{"name":"Fake.SomeTool"}]}])json")));
			});

			It(TEXT("declares every tool of every registered toolset"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FFakeToolset> ToolsetHandler1 = MakeShared<FFakeToolset>(TEXT("Fake"));
				TestTrue(
					TEXT("RegisterToolsetHandler1_Valid"),
					Registry->RegisterToolset(ToolsetHandler1));
				ToolsetHandler1->AddFakeToolCall(
					TEXT("AnotherTool"),
					MakeFulfilledPromise<TValueOrError<FString, FString>>(
						MakeValue(FFakeToolset::SUCCESSFUL_RESULT)));
				TSharedPtr<FFakeToolset> ToolsetHandler2 =
					MakeShared<FFakeToolset>(TEXT("AnotherFake"));
				TestTrue(
					TEXT("RegisterToolsetHandler2_Valid"),
					Registry->RegisterToolset(ToolsetHandler2));
				ToolsetHandler2->AddFakeToolCall(
					TEXT("AnotherTool"),
					MakeFulfilledPromise<TValueOrError<FString, FString>>(
						MakeValue(FFakeToolset::SUCCESSFUL_RESULT)));

				const TArray<FToolsetJsonSchema> Schemas = Registry->GetToolsetJsonSchemas();
				TestEqual(TEXT("SchemaCount"), Schemas.Num(), 2);

				TArray<FString> ToolNames;
				for (const FToolsetJsonSchema& Schema : Schemas)
				{
					ToolNames.Append(Schema.ListToolNames());
				}
				for (const FString& Expected : {
						TEXT("Fake.SomeTool"), TEXT("Fake.AnotherTool"),
						TEXT("AnotherFake.SomeTool"), TEXT("AnotherFake.AnotherTool")})
				{
					TestTrue(
						FString::Printf(TEXT("Declares %s"), *Expected),
						ToolNames.Contains(Expected));
				}
			});
		});
	}

	// Whether background CPU throttling is currently suppressed, i.e. whether any
	// ShouldDisableCPUThrottlingDelegates votes to disable it. This is the override
	// UEditorEngine::ShouldThrottleCPUUsage honors; we query it directly because
	// ShouldThrottleCPUUsage is itself forced to false during automation (GIsAutomationTesting),
	// which would mask the behavior under test. Requires GEditor.
	static bool IsBackgroundCPUThrottlingSuppressed()
	{
		for (auto It = GEditor->ShouldDisableCPUThrottlingDelegates.CreateConstIterator(); It; ++It)
		{
			if (It->IsBound() && It->Execute())
			{
				return true;
			}
		}
		return false;
	}

	// Snapshot of the handles registered in the editor's throttle-disable delegate list, used to
	// confirm a tool execution leaves the list exactly as it found it (no leak). Requires GEditor.
	static TArray<FDelegateHandle> SnapshotThrottleDelegateHandles()
	{
		TArray<FDelegateHandle> Handles;
		for (auto It = GEditor->ShouldDisableCPUThrottlingDelegates.CreateConstIterator(); It; ++It)
		{
			Handles.Add(It->GetHandle());
		}
		return Handles;
	}

	// Minimal toolset whose tool records, from inside its own execution, whether background CPU
	// throttling is currently suppressed. Lets a test observe the effect the way a real tool would.
	class FCPUThrottleProbeToolset : public FToolset
	{
	public:
		// Set when the probe tool runs; unset until then.
		TOptional<bool> bThrottlingSuppressedDuringExecution;

		FString GetToolsetName() const override { return TEXT("CPUThrottleProbe"); }
		FString GetToolsetVersion() const override { return TEXT("1.0"); }
		FString GetToolsetDescription() const override
		{
			return TEXT("Records the CPU throttle state observed while a tool executes.");
		}

	protected:
		TFuture<TValueOrError<FString, FString>> ExecuteToolInternal(
			const FString& ToolName, const FString& JsonInput, FToolCallContext Context) override
		{
			bThrottlingSuppressedDuringExecution = IsBackgroundCPUThrottlingSuppressed();
			return MakeFulfilledPromise<TValueOrError<FString, FString>>(
				MakeValue(FString(TEXT("{}")))).GetFuture();
		}

		FToolsetJsonSchema GetJsonSchemaInternal() const override
		{
			TSharedRef<FJsonObject> Tool = MakeShared<FJsonObject>();
			Tool->SetStringField(TEXT("name"), GetToolsetName() + TEXT(".Probe"));

			TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
			Schema->SetStringField(TEXT("name"), GetToolsetName());
			Schema->SetArrayField(TEXT("tools"), {MakeShared<FJsonValueObject>(Tool)});
			return FToolsetJsonSchema(Schema);
		}
	};

	// Minimal toolset whose tool records, from inside its own execution, whether
	// GIsRunningUnattendedScript is currently set. Lets a test observe the effect the way a real
	// tool would.
	class FUnattendedScriptProbeToolset : public FToolset
	{
	public:
		// Set when the probe tool runs; unset until then.
		TOptional<bool> bUnattendedScriptDuringExecution;

		FString GetToolsetName() const override { return TEXT("UnattendedScriptProbe"); }
		FString GetToolsetVersion() const override { return TEXT("1.0"); }
		FString GetToolsetDescription() const override
		{
			return TEXT("Records GIsRunningUnattendedScript as observed while a tool executes.");
		}

	protected:
		TFuture<TValueOrError<FString, FString>> ExecuteToolInternal(
			const FString& ToolName, const FString& JsonInput, FToolCallContext Context) override
		{
			bUnattendedScriptDuringExecution = GIsRunningUnattendedScript;
			return MakeFulfilledPromise<TValueOrError<FString, FString>>(
				MakeValue(FString(TEXT("{}")))).GetFuture();
		}

		FToolsetJsonSchema GetJsonSchemaInternal() const override
		{
			TSharedRef<FJsonObject> Tool = MakeShared<FJsonObject>();
			Tool->SetStringField(TEXT("name"), GetToolsetName() + TEXT(".Probe"));

			TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
			Schema->SetStringField(TEXT("name"), GetToolsetName());
			Schema->SetArrayField(TEXT("tools"), {MakeShared<FJsonValueObject>(Tool)});
			return FToolsetJsonSchema(Schema);
		}
	};

	BEGIN_DEFINE_SPEC(
		FToolsetRegistryCancellationSpec,
		"AIAssistant.ToolsetRegistry.ToolsetRegistry.Cancellation",
		ToolsetRegistryTest::Flags)
	END_DEFINE_SPEC(FToolsetRegistryCancellationSpec)

	void FToolsetRegistryCancellationSpec::Define()
	{
		It(TEXT("hands the caller's token to the toolset, still live"), [this]
		{
			// The token has to arrive unresolved and stay tied to the caller's source: a copy
			// snapshotted at dispatch would read false forever, and the whole point is that a
			// stop pressed *after* dispatch is observable.
			TSharedPtr<FToolsetRegistry> Registry =
				FToolsetRegistryTestFactory::CreateForTesting();
			TSharedPtr<FFakeToolset> Toolset = MakeShared<FFakeToolset>(TEXT("Fake"));
			if (!TestTrue(TEXT("the fake toolset registered"), Registry->RegisterToolset(Toolset)))
			{
				return;
			}
			// Held and completed below: TPromise asserts on destruction if never fulfilled.
			TSharedPtr<TPromise<TValueOrError<FString, FString>>> ToolResult =
				Toolset->AddFakeToolCall(TEXT("Tool"));

			const FToolCancellationSource Source = MakeShared<UE::Tasks::FCancellationToken>();
			FToolCallContext Context;
			Context.CancellationToken = Source;
			Registry->ExecuteTool(TEXT("Fake.Tool"), FString(), Context);

			if (TestTrue(TEXT("the toolset received a token"),
				Toolset->LastToolCallContext.CancellationToken.IsValid()))
			{
				TestFalse(TEXT("not canceled at dispatch"),
					Toolset->LastToolCallContext.CancellationToken->IsCanceled());
				Source->Cancel();
				TestTrue(TEXT("canceling the caller's source is observed through it"),
					Toolset->LastToolCallContext.CancellationToken->IsCanceled());
			}
			ToolResult->EmplaceValue(MakeValue(FString(TEXT("{}"))));
		});

		It(TEXT("hands the toolset no token when the caller supplies none"), [this]
		{
			// The default: a call nobody can stop must not look cancellable to the toolset.
			TSharedPtr<FToolsetRegistry> Registry =
				FToolsetRegistryTestFactory::CreateForTesting();
			TSharedPtr<FFakeToolset> Toolset = MakeShared<FFakeToolset>(TEXT("Fake"));
			if (!TestTrue(TEXT("the fake toolset registered"), Registry->RegisterToolset(Toolset)))
			{
				return;
			}
			// Held and completed below: TPromise asserts on destruction if never fulfilled.
			TSharedPtr<TPromise<TValueOrError<FString, FString>>> ToolResult =
				Toolset->AddFakeToolCall(TEXT("Tool"));

			TFuture<TValueOrError<FString, FString>> ToolCall =
				Registry->ExecuteTool(TEXT("Fake.Tool"), FString());
			TestFalse(TEXT("no token forwarded"), Toolset->LastToolCallContext.CancellationToken.IsValid());
			ToolResult->EmplaceValue(MakeValue(FString(TEXT("{}"))));
			// An invalid token is also the state of a toolset dispatch never reached, so the
			// assertion above only means something alongside this: a call that didn't arrive
			// resolves to an error rather than to the tool's own value.
			TestTrue(TEXT("dispatch reached the toolset"), ToolCall.Get().HasValue());
		});

		It(TEXT("inherits the parent call's token when dispatched as a sub-call"), [this]
		{
			// A script tool that runs tools of its own passes its own result as ParentCall, which
			// is what puts the whole tree - the script and everything it runs - under the one
			// source the host already holds.
			//
			// UToolsetRegistry::ExecuteTool is a static over the module-owned registry, so unlike
			// the specs above this one registers into that registry and unregisters at the end.
			FToolsetRegistry* Registry = FToolsetRegistry::Get();
			if (!TestNotNull(TEXT("the module-owned registry is available"), Registry))
			{
				return;
			}
			TSharedPtr<FFakeToolset> Toolset = MakeShared<FFakeToolset>(TEXT("ParentCallFake"));
			if (!TestTrue(TEXT("the fake toolset registered"), Registry->RegisterToolset(Toolset)))
			{
				return;
			}
			// Registration applied whatever name filters the host session configured, which would
			// disable the fake and answer the call with a not-found error instead of reaching the
			// toolset. This spec is about token plumbing, so drop them.
			Toolset->SetNameFilters({}, {});
			// Held and completed below: TPromise asserts on destruction if never fulfilled.
			TSharedPtr<TPromise<TValueOrError<FString, FString>>> ToolResult =
				Toolset->AddFakeToolCall(TEXT("Tool"));

			TStrongObjectPtr<UAsyncFunctionResultString> ParentCall(
				NewObject<UAsyncFunctionResultString>());
			const FToolCancellationSource Source = MakeShared<UE::Tasks::FCancellationToken>();
			FToolCallContext ParentContext;
			ParentContext.CancellationToken = Source;
			ParentCall->SetToolCallContext(ParentContext);

			UAsyncFunctionResultString* SubCall = UToolsetRegistry::ExecuteTool(
				TEXT("ParentCallFake"), TEXT("Tool"), TEXT("{}"), ParentCall.Get());
			if (TestNotNull(TEXT("the sub-call returned a result"), SubCall))
			{
				TestFalse(TEXT("not canceled while the parent is live"), SubCall->IsCanceled());
				// The token reached the toolset as well as the returned handle, so the running
				// tool and its caller observe the same cancellation.
				TestTrue(TEXT("the toolset received the parent's token"),
					Toolset->LastToolCallContext.CancellationToken.IsValid());

				Source->Cancel();
				TestTrue(TEXT("canceling the parent's source stops the sub-call too"),
					SubCall->IsCanceled());
			}

			ToolResult->EmplaceValue(MakeValue(FString(TEXT("{}"))));
			Registry->UnregisterToolset(Toolset);
		});

		It(TEXT("leaves a standalone call with no token to inherit"), [this]
		{
			// This entry point never mints a source of its own, so a call with no parent is
			// simply not cancellable rather than quietly answering to something else.
			FToolsetRegistry* Registry = FToolsetRegistry::Get();
			if (!TestNotNull(TEXT("the module-owned registry is available"), Registry))
			{
				return;
			}
			TSharedPtr<FFakeToolset> Toolset = MakeShared<FFakeToolset>(TEXT("StandaloneFake"));
			if (!TestTrue(TEXT("the fake toolset registered"), Registry->RegisterToolset(Toolset)))
			{
				return;
			}
			// Registration applied whatever name filters the host session configured, which would
			// disable the fake and answer the call with a not-found error instead of reaching the
			// toolset. This spec is about token plumbing, so drop them.
			Toolset->SetNameFilters({}, {});
			// Held and completed below: TPromise asserts on destruction if never fulfilled.
			TSharedPtr<TPromise<TValueOrError<FString, FString>>> ToolResult =
				Toolset->AddFakeToolCall(TEXT("Tool"));

			UAsyncFunctionResultString* Standalone = UToolsetRegistry::ExecuteTool(
				TEXT("StandaloneFake"), TEXT("Tool"), TEXT("{}"), nullptr);
			// Completed ahead of the assertions rather than after them: none of them need the call
			// still pending, and a handle carrying the tool's own value is what witnesses that
			// dispatch arrived. Without it the negative assertions read the same whether no token
			// was forwarded or the toolset was never reached at all.
			ToolResult->EmplaceValue(MakeValue(FString(TEXT("{}"))));
			if (TestNotNull(TEXT("the call returned a result"), Standalone))
			{
				TestTrue(TEXT("the call completed"), Standalone->bIsComplete);
				// An error here means dispatch answered without ever reaching the toolset, which
				// would make the negative assertions below vacuous. Completion alone doesn't say
				// that: a not-found error completes the result too.
				TestEqual(TEXT("dispatch reached the toolset"), Standalone->Error, FString());
				TestFalse(TEXT("no token installed on the handle"),
					Standalone->GetCancellationToken().IsValid());
				TestFalse(TEXT("and so it never reports cancellation"), Standalone->IsCanceled());
				TestFalse(TEXT("nor was one forwarded to the toolset"),
					Toolset->LastToolCallContext.CancellationToken.IsValid());
			}

			Registry->UnregisterToolset(Toolset);
		});
	}

	BEGIN_DEFINE_SPEC(
		FToolsetRegistryCPUThrottleSpec,
		"AIAssistant.ToolsetRegistry.ToolsetRegistry.CPUThrottle",
		ToolsetRegistryTest::Flags)
	END_DEFINE_SPEC(FToolsetRegistryCPUThrottleSpec)

	void FToolsetRegistryCPUThrottleSpec::Define()
	{
		Describe("Executing a tool through the registry", [this]()
		{
			It("disables background CPU throttling while the tool is executing", [this]()
			{
				if (!GEditor)
				{
					AddInfo(TEXT("Test skipped: No GEditor available."));
					return;
				}

				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FCPUThrottleProbeToolset> Probe = MakeShared<FCPUThrottleProbeToolset>();
				Registry->RegisterToolset(Probe);

				// The probe records, from inside its own execution, whether throttling is suppressed.
				Registry->ExecuteTool(TEXT("CPUThrottleProbe.Probe"), FString())
					.Next([](TValueOrError<FString, FString>) {})
					.Wait();

				if (TestTrue(
					TEXT("Probe captured the throttle state"),
					Probe->bThrottlingSuppressedDuringExecution.IsSet()))
				{
					TestTrue(
						TEXT("Throttling is disabled while the tool executes"),
						Probe->bThrottlingSuppressedDuringExecution.GetValue());
				}
			});

			It("adds a throttle-disable delegate while the tool is in flight and removes it on "
				"completion", [this]()
			{
				if (!GEditor)
				{
					AddInfo(TEXT("Test skipped: No GEditor available."));
					return;
				}

				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FFakeToolset> Fake = MakeShared<FFakeToolset>(TEXT("Fake"));
				Registry->RegisterToolset(Fake);

				// A tool whose completion we control, to hold it "in flight" while we observe.
				TSharedPtr<TPromise<TValueOrError<FString, FString>>> Promise =
					Fake->AddFakeToolCall(TEXT("Deferred"));

				// Snapshot the existing delegates so we measure our own contribution as a delta. This
				// is what proves the registry actually adds a delegate -- and it stays valid even when
				// other overrides are already active (e.g. run over MCP, where the test-runner tool is
				// itself in flight, so a plain "is throttling suppressed?" check would pass regardless).
				const TArray<FDelegateHandle> Before = SnapshotThrottleDelegateHandles();

				// Executing the tool must add exactly one throttle-disable delegate.
				TFuture<TValueOrError<FString, FString>> Future =
					Registry->ExecuteTool(TEXT("Fake.Deferred"), FString());
				TestEqual(
					TEXT("One throttle-disable delegate added while the tool is in flight"),
					SnapshotThrottleDelegateHandles().Num(), Before.Num() + 1);

				// Completing the tool must remove exactly that delegate, leaving the list as it was.
				Promise->SetValue(MakeValue(FFakeToolset::SUCCESSFUL_RESULT));
				Future.Wait();
				const TArray<FDelegateHandle> After = SnapshotThrottleDelegateHandles();
				TestEqual(
					TEXT("Throttle delegate count restored after completion"),
					After.Num(), Before.Num());
				for (const FDelegateHandle& Handle : Before)
				{
					TestTrue(TEXT("Pre-existing throttle delegate retained"), After.Contains(Handle));
				}
			});
		});
	}

	BEGIN_DEFINE_SPEC(
		FToolsetRegistryUnattendedScriptSpec,
		"AIAssistant.ToolsetRegistry.ToolsetRegistry.UnattendedScript",
		ToolsetRegistryTest::Flags)
	END_DEFINE_SPEC(FToolsetRegistryUnattendedScriptSpec)

	void FToolsetRegistryUnattendedScriptSpec::Define()
	{
		Describe("Executing a tool through the registry", [this]()
		{
			It("sets GIsRunningUnattendedScript to suppress modal dialogs while the tool executes, "
				"restoring the previous value on completion", [this]()
			{
				const bool OriginalValue = GIsRunningUnattendedScript;

				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FUnattendedScriptProbeToolset> Probe =
					MakeShared<FUnattendedScriptProbeToolset>();
				Registry->RegisterToolset(Probe);

				// The probe records, from inside its own execution, whether the flag is set.
				Registry->ExecuteTool(TEXT("UnattendedScriptProbe.Probe"), FString())
					.Next([](TValueOrError<FString, FString>) {})
					.Wait();

				if (TestTrue(
					TEXT("Probe captured GIsRunningUnattendedScript"),
					Probe->bUnattendedScriptDuringExecution.IsSet()))
				{
					TestTrue(
						TEXT("GIsRunningUnattendedScript is set while the tool executes"),
						Probe->bUnattendedScriptDuringExecution.GetValue());
				}
				TestEqual(
					TEXT("GIsRunningUnattendedScript restored after completion"),
					GIsRunningUnattendedScript, OriginalValue);
			});

			It("keeps GIsRunningUnattendedScript set across two overlapping in-flight calls, only "
				"restoring it once both complete", [this]()
			{
				const bool OriginalValue = GIsRunningUnattendedScript;

				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FFakeToolset> Fake = MakeShared<FFakeToolset>(TEXT("Fake"));
				Registry->RegisterToolset(Fake);

				// Two tools held "in flight" under manual control so they can be completed out of
				// order -- the scenario a single cached-bool restore (e.g. TGuardValue) gets wrong.
				TSharedPtr<TPromise<TValueOrError<FString, FString>>> PromiseA =
					Fake->AddFakeToolCall(TEXT("DeferredA"));
				TSharedPtr<TPromise<TValueOrError<FString, FString>>> PromiseB =
					Fake->AddFakeToolCall(TEXT("DeferredB"));

				TFuture<TValueOrError<FString, FString>> FutureA =
					Registry->ExecuteTool(TEXT("Fake.DeferredA"), FString());
				TFuture<TValueOrError<FString, FString>> FutureB =
					Registry->ExecuteTool(TEXT("Fake.DeferredB"), FString());
				TestTrue(
					TEXT("GIsRunningUnattendedScript set once both calls are in flight"),
					GIsRunningUnattendedScript);

				// Complete the first call started; a non-ref-counted implementation would clear the
				// flag here as soon as any one call finishes, instead of waiting for the last one.
				PromiseA->SetValue(MakeValue(FFakeToolset::SUCCESSFUL_RESULT));
				FutureA.Wait();
				TestTrue(
					TEXT("GIsRunningUnattendedScript stays set while the other call is still in "
						"flight"),
					GIsRunningUnattendedScript);

				PromiseB->SetValue(MakeValue(FFakeToolset::SUCCESSFUL_RESULT));
				FutureB.Wait();
				TestEqual(
					TEXT("GIsRunningUnattendedScript restored once both calls complete"),
					GIsRunningUnattendedScript, OriginalValue);
			});

			It("restores a pre-existing true value rather than clearing it to false", [this]()
			{
				// Some other system (e.g. -RUNNINGUNATTENDEDSCRIPT, a commandlet) may have already
				// set this before any registry call runs. Completing a call must restore that
				// pre-existing state, not hardcode it back to false.
				TGuardValue<bool> ForcePreexistingTrue(GIsRunningUnattendedScript, true);

				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FUnattendedScriptProbeToolset> Probe =
					MakeShared<FUnattendedScriptProbeToolset>();
				Registry->RegisterToolset(Probe);

				Registry->ExecuteTool(TEXT("UnattendedScriptProbe.Probe"), FString())
					.Next([](TValueOrError<FString, FString>) {})
					.Wait();

				TestTrue(
					TEXT("GIsRunningUnattendedScript remains set after completion, rather than "
						"being cleared"),
					GIsRunningUnattendedScript);
			});
		});
	}

	BEGIN_DEFINE_SPEC(
		FToolsetConverterSpec,
		"AIAssistant.ToolsetRegistry.ToolsetConverter",
		ToolsetRegistryTest::Flags)
	END_DEFINE_SPEC(FToolsetConverterSpec)

	void FToolsetConverterSpec::Define()
	{
		Describe(TEXT("Registration"), [this]
		{
			It(TEXT("accepts a valid converter"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();

				TSharedPtr<FFakeConverter> ValidConverter = MakeShared<FFakeConverter>();
				TestTrue(
					TEXT("RegisterConverter_Valid"),
					Registry->RegisterConverter(ValidConverter));
			});
		});

		Describe(TEXT("Unregistration"), [this]
		{
			It(TEXT("accepts a registered converter"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TSharedPtr<FFakeConverter> ValidConverter = MakeShared<FFakeConverter>();
				Registry->RegisterConverter(ValidConverter);

				TestTrue(
					TEXT("UnregisterConverter_Valid"),
					Registry->UnregisterConverter(ValidConverter));
			});
		});

		Describe(TEXT("GetConverter"), [this]
		{
			It(TEXT("returns the converter that handles a property"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();

				TSharedPtr<FToolsetJsonConverter> ValidConverter = MakeShared<FFakeConverter>();
				Registry->RegisterConverter(ValidConverter);

				UStruct* Struct = FFakeConverterTest::StaticStruct();
				FProperty* Prop = Struct->FindPropertyByName("TestFloat");

				TestEqual(
					TEXT("GetConverter_Success"),
					Registry->GetConverterForProperty(Prop), ValidConverter);
			});

			It(TEXT("returns null for a property no converter handles"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();

				TSharedPtr<FToolsetJsonConverter> ValidConverter = MakeShared<FFakeConverter>();
				Registry->RegisterConverter(ValidConverter);

				UStruct* Struct = FFakeConverterTest::StaticStruct();
				FProperty* Prop = Struct->FindPropertyByName("TestString");

				TestEqual(
					TEXT("GetConverter_Failed"),
					Registry->GetConverterForProperty(Prop), TSharedPtr<FToolsetJsonConverter>());
			});
		});
	}

	BEGIN_DEFINE_SPEC(
		FToolsetPermissionProviderSpec,
		"AIAssistant.ToolsetRegistry.ToolsetPermissionProvider",
		ToolsetRegistryTest::Flags)
	END_DEFINE_SPEC(FToolsetPermissionProviderSpec)

	void FToolsetPermissionProviderSpec::Define()
	{
		Describe(TEXT("Registration"), [this]
		{
			It(TEXT("accepts a provider"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> Provider(NewObject<UToolsetRegistryTestPermissionProvider>());

				TestTrue(
					TEXT("RegisterToolsetPermissionProvider_Valid"),
					Registry->RegisterToolsetPermissionProvider(Provider.Get()));
				TestEqual(
					TEXT("GetToolsetPermissionProviders_Count"),
					Registry->GetToolsetPermissionProviders().Num(), 1);
			});

			It(TEXT("ignores a provider that is already registered"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> Provider(NewObject<UToolsetRegistryTestPermissionProvider>());
				Registry->RegisterToolsetPermissionProvider(Provider.Get());

				// Registering the same instance a second time is a no-op: no duplicate entry, and
				// the caller is told nothing changed.
				TestFalse(
					TEXT("RegisterToolsetPermissionProvider_Duplicate"),
					Registry->RegisterToolsetPermissionProvider(Provider.Get()));
				TestEqual(
					TEXT("GetToolsetPermissionProviders_Count"),
					Registry->GetToolsetPermissionProviders().Num(), 1);
			});

			It(TEXT("keeps every registered provider"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> First(
					NewObject<UToolsetRegistryTestPermissionProvider>());
				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> Second(
					NewObject<UToolsetRegistryTestPermissionProvider>());

				Registry->RegisterToolsetPermissionProvider(First.Get());
				Registry->RegisterToolsetPermissionProvider(Second.Get());

				const TArray<TScriptInterface<IToolsetPermissionProvider>> Providers =
					Registry->GetToolsetPermissionProviders();
				TestEqual(TEXT("GetToolsetPermissionProviders_Count"), Providers.Num(), 2);
				TestTrue(TEXT("GetToolsetPermissionProviders_HasFirst"),
					Providers.Contains(TScriptInterface<IToolsetPermissionProvider>(First.Get())));
				TestTrue(TEXT("GetToolsetPermissionProviders_HasSecond"),
					Providers.Contains(TScriptInterface<IToolsetPermissionProvider>(Second.Get())));
			});

			It(TEXT("accepts a provider again after it is unregistered"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> Provider(NewObject<UToolsetRegistryTestPermissionProvider>());
				Registry->RegisterToolsetPermissionProvider(Provider.Get());
				Registry->UnregisterToolsetPermissionProvider(Provider.Get());

				// Unregistering doesn't poison the instance: it can be registered again.
				TestTrue(
					TEXT("RegisterToolsetPermissionProvider_AfterUnregister"),
					Registry->RegisterToolsetPermissionProvider(Provider.Get()));
				TestEqual(
					TEXT("GetToolsetPermissionProviders_Count"),
					Registry->GetToolsetPermissionProviders().Num(), 1);
			});

			It(TEXT("drops a garbage-collected provider and accepts its replacement"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();

				// Deliberately unrooted: nothing holds this past the collection below.
				Registry->RegisterToolsetPermissionProvider(
					NewObject<UToolsetRegistryTestPermissionProvider>());
				TestEqual(
					TEXT("GetToolsetPermissionProviders_CountBeforeCollection"),
					Registry->GetToolsetPermissionProviders().Num(), 1);

				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

				TestEqual(
					TEXT("GetToolsetPermissionProviders_CountAfterCollection"),
					Registry->GetToolsetPermissionProviders().Num(), 0);

				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> Replacement(
					NewObject<UToolsetRegistryTestPermissionProvider>());
				TestTrue(
					TEXT("RegisterToolsetPermissionProvider_AfterCollection"),
					Registry->RegisterToolsetPermissionProvider(Replacement.Get()));
				TestEqual(
					TEXT("GetToolsetPermissionProviders_CountAfterReplacement"),
					Registry->GetToolsetPermissionProviders().Num(), 1);
			});
		});

		Describe(TEXT("Unregistration"), [this]
		{
			It(TEXT("removes only the given provider"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> First(
					NewObject<UToolsetRegistryTestPermissionProvider>());
				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> Second(
					NewObject<UToolsetRegistryTestPermissionProvider>());
				Registry->RegisterToolsetPermissionProvider(First.Get());
				Registry->RegisterToolsetPermissionProvider(Second.Get());

				TestTrue(
					TEXT("UnregisterToolsetPermissionProvider_Valid"),
					Registry->UnregisterToolsetPermissionProvider(First.Get()));

				const TArray<TScriptInterface<IToolsetPermissionProvider>> Providers =
					Registry->GetToolsetPermissionProviders();
				TestEqual(TEXT("GetToolsetPermissionProviders_Count"), Providers.Num(), 1);
				TestTrue(TEXT("GetToolsetPermissionProviders_StillHasSecond"),
					Providers.Contains(TScriptInterface<IToolsetPermissionProvider>(Second.Get())));
			});

			It(TEXT("rejects a provider that was never registered"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> Registered(
					NewObject<UToolsetRegistryTestPermissionProvider>());
				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> NeverRegistered(
					NewObject<UToolsetRegistryTestPermissionProvider>());
				Registry->RegisterToolsetPermissionProvider(Registered.Get());

				TestFalse(
					TEXT("UnregisterToolsetPermissionProvider_Unknown"),
					Registry->UnregisterToolsetPermissionProvider(NeverRegistered.Get()));
				TestEqual(
					TEXT("GetToolsetPermissionProviders_Count"),
					Registry->GetToolsetPermissionProviders().Num(), 1);
			});
		});

		Describe(TEXT("Values"), [this]
		{
			It(TEXT("returns the registered provider's roles and restriction"), [this]
			{
				TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> Provider(NewObject<UToolsetRegistryTestPermissionProvider>());
				Provider->Roles = { TEXT("Foo"), TEXT("Bar") };
				Provider->bRestricted = true;
				Registry->RegisterToolsetPermissionProvider(Provider.Get());

				const TArray<TScriptInterface<IToolsetPermissionProvider>> Providers =
					Registry->GetToolsetPermissionProviders();
				if (!TestEqual(TEXT("GetToolsetPermissionProviders_Count"), Providers.Num(), 1))
				{
					return;
				}

				const TScriptInterface<IToolsetPermissionProvider>& FetchedInterface = Providers[0];
				const TArray<FString> FetchedRoles = FetchedInterface->GetGrantedRoles();

				TestTrue(TEXT("IsRestricted_RoundTrip"), FetchedInterface->IsRestricted());
				TestEqual(TEXT("GetGrantedRoles_RoundTrip_Count"), FetchedRoles.Num(), 2);
				TestTrue(TEXT("GetGrantedRoles_RoundTrip_HasFoo"),
					FetchedRoles.Contains(TEXT("Foo")));
				TestTrue(TEXT("GetGrantedRoles_RoundTrip_HasBar"),
					FetchedRoles.Contains(TEXT("Bar")));
			});
		});
	}

	// A fake whose schema can vanish entirely, so the registry sees a toolset with no tool to advertise.
	class FVanishingSchemaFakeToolset : public FFakeToolset
	{
	public:
		using FFakeToolset::FFakeToolset;

		bool bHasSchema = true;

	protected:
		FToolsetJsonSchema GetJsonSchemaInternal() const override
		{
			return bHasSchema ? FFakeToolset::GetJsonSchemaInternal() : FToolsetJsonSchema();
		}
	};

	BEGIN_DEFINE_SPEC(
		FToolsetRegistryFilterSpec,
		"AIAssistant.ToolsetRegistry.ToolsetRegistry.Filters",
		ToolsetRegistryTest::Flags)
		TSharedPtr<FToolsetRegistry> Registry;
		TSharedPtr<FFakeToolset> Fake;
		TSharedPtr<FFakeToolset> Other;

		void ExpectToolSucceeds(const FString& FullToolName)
		{
			Registry->ExecuteTool(FullToolName, FString())
				.Next([this, FullToolName](TValueOrError<FString, FString> Result)
				{
					TestTrue(FString::Printf(TEXT("%s HasValue"), *FullToolName), Result.HasValue());
				})
				.Wait();
		}

		void ExpectToolFails(const FString& FullToolName)
		{
			Registry->ExecuteTool(FullToolName, FString())
				.Next([this, FullToolName](TValueOrError<FString, FString> Result)
				{
					TestTrue(FString::Printf(TEXT("%s HasError"), *FullToolName), Result.HasError());
				})
				.Wait();
		}
	END_DEFINE_SPEC(FToolsetRegistryFilterSpec)

	void FToolsetRegistryFilterSpec::Define()
	{
		BeforeEach([this]()
		{
			Registry = FToolsetRegistryTestFactory::CreateForTesting();
			Fake = MakeShared<FFakeToolset>(TEXT("Fake"));
			Other = MakeShared<FFakeToolset>(TEXT("Other"));
			Registry->RegisterToolset(Fake);
			Registry->RegisterToolset(Other);
		});

		Describe("Nothing to advertise", [this]()
		{
			It("disables a toolset whose schema lists no tool, and re-enables it when tools are back", [this]()
			{
				TSharedPtr<FVanishingSchemaFakeToolset> Vanishing = MakeShared<FVanishingSchemaFakeToolset>(TEXT("Vanishing"));
				// Fulfilled up front: the tool is never executed, and an unfulfilled promise asserts on destruction.
				Vanishing->AddFakeToolCall(
					TEXT("Probe"),
					MakeFulfilledPromise<TValueOrError<FString, FString>>(MakeValue(FFakeToolset::SUCCESSFUL_RESULT)));
				Vanishing->bHasSchema = false;
				TestTrue(TEXT("RegisterToolset"), Registry->RegisterToolset(Vanishing));
				TestFalse(TEXT("EmptySchema_IsEnabled"), Vanishing->IsEnabled());
				TestFalse(TEXT("EmptySchema_Find"), Registry->Find(TEXT("Vanishing"), /*LogErrors=*/false).IsValid());

				// A provider reporting a change is what makes the registry look again.
				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> Provider(NewObject<UToolsetRegistryTestPermissionProvider>());
				TestTrue(TEXT("RegisterToolsetPermissionProvider"), Registry->RegisterToolsetPermissionProvider(Provider.Get()));

				Vanishing->bHasSchema = true;
				Provider->OnPermissionsChanged.Broadcast();
				TestTrue(TEXT("SchemaBack_IsEnabled"), Vanishing->IsEnabled());
				TestTrue(TEXT("SchemaBack_Find"), Registry->Find(TEXT("Vanishing"), /*LogErrors=*/false).IsValid());

				Vanishing->bHasSchema = false;
				Provider->OnPermissionsChanged.Broadcast();
				TestFalse(TEXT("SchemaGone_IsEnabled"), Vanishing->IsEnabled());
			});

			It("re-filters when a permission provider registers or unregisters", [this]()
			{
				TSharedPtr<FVanishingSchemaFakeToolset> Vanishing = MakeShared<FVanishingSchemaFakeToolset>(TEXT("Vanishing"));
				Vanishing->AddFakeToolCall(
					TEXT("Probe"),
					MakeFulfilledPromise<TValueOrError<FString, FString>>(MakeValue(FFakeToolset::SUCCESSFUL_RESULT)));
				TestTrue(TEXT("RegisterToolset"), Registry->RegisterToolset(Vanishing));
				TestTrue(TEXT("Initial_IsEnabled"), Vanishing->IsEnabled());

				// The schema vanishes while no filter pass runs: the toolset is stale-enabled.
				Vanishing->bHasSchema = false;
				TestTrue(TEXT("StaleEnabled_BeforeProvider"), Vanishing->IsEnabled());

				// Registering a provider is itself a filter pass.
				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> Provider(NewObject<UToolsetRegistryTestPermissionProvider>());
				TestTrue(TEXT("RegisterToolsetPermissionProvider"), Registry->RegisterToolsetPermissionProvider(Provider.Get()));
				TestFalse(TEXT("ProviderRegistered_IsDisabled"), Vanishing->IsEnabled());

				// So is unregistering one.
				Vanishing->bHasSchema = true;
				TestTrue(TEXT("UnregisterToolsetPermissionProvider"), Registry->UnregisterToolsetPermissionProvider(Provider.Get()));
				TestTrue(TEXT("ProviderUnregistered_IsEnabled"), Vanishing->IsEnabled());
			});
		});

		Describe("BlockList", [this]()
		{
			for (const FString& Pattern : TArray<FString>{TEXT("Fake"), TEXT("/^Fake$/")})
			{
				Describe(Pattern, [this, Pattern]()
				{
					BeforeEach([this, Pattern]()
					{
						Registry->AddBlockedName(Pattern);
					});

					It("GetBlockedNames contains the blocked pattern", [this, Pattern]()
					{
						const TArray<FString>& BlockedNames = Registry->GetBlockedNames();
						TestTrue(
							FString::Printf(TEXT("GetBlockedNames (%s) contains %s"),
								*FString::Join(BlockedNames, TEXT(", ")), *Pattern),
							BlockedNames.Contains(Pattern));
					});

					Describe("Remove", [this, Pattern]()
					{
						BeforeEach([this, Pattern]()
						{
							Registry->RemoveBlockedName(Pattern);
						});

						It("GetBlockedNames no longer contains the removed pattern",
							[this, Pattern]()
						{
							TestFalse(
								FString::Printf(TEXT("GetBlockedNames_NotContains_%s"), *Pattern),
								Registry->GetBlockedNames().Contains(Pattern));
						});

						It("Find works again after block is removed", [this]()
						{
							TestTrue(TEXT("Find_Unblocked"), Registry->Find(TEXT("Fake")).IsValid());
						});
					});
				});
			}
		});

		Describe("BlockList - per tool", [this]()
		{
			BeforeEach([this]()
			{
				Fake->AddFakeToolCall(
					TEXT("OtherTool"),
					MakeFulfilledPromise<TValueOrError<FString, FString>>(
						MakeValue(FFakeToolset::SUCCESSFUL_RESULT)));
				Registry->AddBlockedName(TEXT("Fake.SomeTool"));
			});

			It("Find still works when only a tool is blocked", [this]()
			{
				TestTrue(TEXT("Find_ToolBlocked_Valid"), Registry->Find(TEXT("Fake")).IsValid());
			});

			It("ExecuteTool returns error for blocked tool and succeeds for unblocked tool", [this]()
			{
				ExpectToolFails(TEXT("Fake.SomeTool"));
				ExpectToolSucceeds(TEXT("Fake.OtherTool"));
			});
		});

		Describe("AllowList - per tool", [this]()
		{
			BeforeEach([this]()
			{
				Fake->AddFakeToolCall(
					TEXT("OtherTool"),
					MakeFulfilledPromise<TValueOrError<FString, FString>>(
						MakeValue(FFakeToolset::SUCCESSFUL_RESULT)));
				Registry->AddAllowedName(TEXT("/^Fake$/"));
				Registry->AddAllowedName(TEXT("Fake.SomeTool"));
			});

			It("Find still works when only a tool is allowed", [this]()
			{
				TestTrue(TEXT("Find_ToolAllowed_Valid"), Registry->Find(TEXT("Fake")).IsValid());
			});

			It("ExecuteTool succeeds for allowed tool and returns error for non-allowed tool",
				[this]()
			{
				ExpectToolSucceeds(TEXT("Fake.SomeTool"));
				ExpectToolFails(TEXT("Fake.OtherTool"));
			});
		});

		Describe("AllowList", [this]()
		{
			for (const FString& Pattern : TArray<FString>{TEXT("Fake"), TEXT("/^Fake$/")})
			{
				Describe(Pattern, [this, Pattern]()
				{
					BeforeEach([this, Pattern]()
					{
						Registry->AddAllowedName(Pattern);
					});

					It("GetAllowedNames contains the allowed pattern", [this, Pattern]()
					{
						const TArray<FString>& AllowedNames = Registry->GetAllowedNames();
						TestTrue(
							FString::Printf(TEXT("GetAllowedNames (%s) contains %s"),
								*FString::Join(AllowedNames, TEXT(", ")), *Pattern),
							AllowedNames.Contains(Pattern));
					});

					Describe("Remove", [this, Pattern]()
					{
						BeforeEach([this, Pattern]()
						{
							Registry->RemoveAllowedName(Pattern);
						});

						It("GetAllowedNames no longer contains the removed pattern",
							[this, Pattern]()
						{
							TestFalse(
								FString::Printf(TEXT("GetAllowedNames_NotContains_%s"), *Pattern),
								Registry->GetAllowedNames().Contains(Pattern));
						});

						It("All toolsets re-enabled when allow list is cleared", [this]()
						{
							TestTrue(TEXT("Find_Fake_Reenabled"), Registry->Find(TEXT("Fake")).IsValid());
							TestTrue(TEXT("Find_Other_Reenabled"), Registry->Find(TEXT("Other")).IsValid());
						});
					});
				});
			}
		});
	}

	BEGIN_DEFINE_SPEC(
		FToolsetRegistryOnToolsetRegisteredCallbackSpec,
		"AIAssistant.ToolsetRegistry.ToolsetRegistry.OnToolsetRegisteredCallback",
		ToolsetRegistryTest::Flags)
		TSharedPtr<FToolsetRegistry> Registry;
	END_DEFINE_SPEC(FToolsetRegistryOnToolsetRegisteredCallbackSpec)

		void FToolsetRegistryOnToolsetRegisteredCallbackSpec::Define()
	{
		BeforeEach([this]()
		{
			Registry = FToolsetRegistryTestFactory::CreateForTesting();
		});

		AfterEach([this]()
		{
			Registry.Reset();
		});

		Describe("RegisterOnToolsetRegisteredCallback", [this]()
		{
			It("calls registered callbacks when a toolset is registered", [this]()
			{
				int32 CallCount = 0;
				auto RaiiHandle = FDelegateHandleRaii::Create(
					Registry->OnToolsetRegistered(),
					Registry->OnToolsetRegistered().AddLambda([&]() { ++CallCount; }));

				TestEqual(TEXT("CallCount_Initial"), CallCount, 0);

				(void)Registry->RegisterToolset(MakeShared<FFakeToolset>(TEXT("Fake")));

				TestEqual(TEXT("CallCount_AfterRegisterToolset"), CallCount, 1);
			});

			It("calls registered callbacks when a toolset is unregistered", [this]()
			{
				int32 CallCount = 0;
				auto RaiiHandle = FDelegateHandleRaii::Create(
					Registry->OnToolsetRegistered(),
					Registry->OnToolsetRegistered().AddLambda([&]() { ++CallCount; }));

				TSharedPtr<FToolset> Toolset =
					MakeShared<FFakeToolset>(TEXT("Fake"));
				(void)Registry->RegisterToolset(Toolset);
				TestEqual(TEXT("CallCount_AfterRegisterToolset"), CallCount, 1);

				(void)Registry->UnregisterToolset(Toolset);
				TestEqual(TEXT("CallCount_AfterUnregisterToolset"), CallCount, 2);
			});

			It("calls registered callbacks when a registered permission provider reports a change, and stops once it unregisters", [this]()
			{
				int32 CallCount = 0;
				auto RaiiHandle = FDelegateHandleRaii::Create(
					Registry->OnToolsetRegistered(),
					Registry->OnToolsetRegistered().AddLambda([&]() { ++CallCount; }));

				TStrongObjectPtr<UToolsetRegistryTestPermissionProvider> Provider(NewObject<UToolsetRegistryTestPermissionProvider>());
				(void)Registry->RegisterToolsetPermissionProvider(Provider.Get());
				TestEqual(TEXT("CallCount_AfterProviderRegistered"), CallCount, 1);
				Provider->OnPermissionsChanged.Broadcast();
				TestEqual(TEXT("CallCount_AfterProviderBroadcast"), CallCount, 2);

				(void)Registry->UnregisterToolsetPermissionProvider(Provider.Get());
				TestEqual(TEXT("CallCount_AfterProviderUnregistered"), CallCount, 3);
				Provider->OnPermissionsChanged.Broadcast();
				TestEqual(TEXT("CallCount_AfterUnregisteredProviderBroadcast"), CallCount, 3);
			});
		});
	}

	BEGIN_DEFINE_SPEC(
		FToolsetRegistryGatherInstructionsSpec,
		"AIAssistant.ToolsetRegistry.ToolsetRegistry.GatherInstructions",
		ToolsetRegistryTest::Flags)
		TSharedPtr<FToolsetRegistry> Registry;
	END_DEFINE_SPEC(FToolsetRegistryGatherInstructionsSpec)

	void FToolsetRegistryGatherInstructionsSpec::Define()
	{
		BeforeEach([this]()
		{
			Registry = FToolsetRegistryTestFactory::CreateForTesting();
		});

		AfterEach([this]()
		{
			Registry.Reset();
		});

		It("adds no instruction when the axis display is not LUF", [this]()
		{
			Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);

			TestEqual(TEXT("Instructions"), Registry->GatherInstructions().Num(), 0);
		});

		It("tells the model that tool calls convert when LUF conversion is on", [this]()
		{
			Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::LeftUpForward);

			const TArray<FString> Instructions = Registry->GatherInstructions();
			if (TestEqual(TEXT("Instructions"), Instructions.Num(), 1))
			{
				TestTrue(TEXT("Conversion instruction"), Instructions[0].Contains(TEXT("tool calls already handle the conversion")));
			}
		});

		It("tells the model to translate by hand when LUF conversion is off", [this]()
		{
			Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::LeftUpForward, /*bInSpatialConversionEnabled=*/false);

			const TArray<FString> Instructions = Registry->GatherInstructions();
			if (TestEqual(TEXT("Instructions"), Instructions.Num(), 1))
			{
				TestTrue(TEXT("Manual translation instruction"), Instructions[0].Contains(TEXT("tool calls do not convert")));
			}
		});

		It("includes the instructions of a bound listener", [this]()
		{
			Tests::FScopedSpatialConverterAxisOverride Override(EAxisList::XYZ);
			FDelegateHandle Handle = Registry->OnGatherInstructions().AddLambda([](TArray<FString>& OutInstructions)
			{
				OutInstructions.Add(TEXT("Listener instruction"));
			});
			auto RaiiHandle = FDelegateHandleRaii::Create(Registry->OnGatherInstructions(), MoveTemp(Handle));

			const TArray<FString> Instructions = Registry->GatherInstructions();
			if (TestEqual(TEXT("Instructions"), Instructions.Num(), 1))
			{
				TestEqual(TEXT("Listener instruction"), Instructions[0], FString(TEXT("Listener instruction")));
			}
		});
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
#endif // WITH_EDITOR
