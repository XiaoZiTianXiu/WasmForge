// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FunctionLibraryToolsetTest.h"

#include "CoreMinimal.h"

#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Dom/JsonObject.h"
#include "JsonDomBuilder.h"
#include "IPythonScriptPlugin.h"
#include "PythonScriptTypes.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Templates/SharedPointer.h"
#include "UObject/StrongObjectPtr.h"

#include "ToolsetRegistry/FunctionLibraryToolset.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/JsonValueOrError.h"
#include "ToolsetRegistry/Toolset.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "ToolsetRegistry/ToolsetRegistrySubsystem.h"
#include "AsyncFunctionResult/AsyncFunctionResultFutureHandler.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "Tests/ToolsetRegistryTestSchemaBuilder.h"
#include "Tests/ToolsetRegistryTestFlags.h"
#include "Tests/UntilFutureCommand.h"

#if WITH_DEV_AUTOMATION_TESTS
const FString FakeToolsetName(TEXT("ToolsetRegistryEditor.FakeToolset"));
const FString FakeToolsetInput(TEXT(R"({"inString":"hello"})"));
const FString FakeToolName(TEXT("SimpleTool"));
const FString ReturnValueName(TEXT("returnValue"));
const FString ErrorValueName(TEXT("error"));

class ToolsetRegistryContainer
{
  public:
	ToolsetRegistryContainer(TSubclassOf<UToolsetDefinition> InToolsetClass)
		: ToolsetClass(InToolsetClass)
	{
		UToolsetRegistry::RegisterToolsetClass(ToolsetClass);
	}

	~ToolsetRegistryContainer()
	{
		UToolsetRegistry::UnregisterToolsetClass(ToolsetClass);
	}

	TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> ToolsetHandler()
	{
		TSharedPtr<UE::ToolsetRegistry::FToolset> Handler;
		auto ToolsetRegistrySubsystem = UToolsetRegistrySubsystem::Get(TEXT("Test Register"));
		if (ToolsetRegistrySubsystem.HasValue() && ToolsetClass)
		{
			FString ToolsetName =
				UE::ToolsetRegistry::FFunctionLibraryToolset::GetToolsetClassName(ToolsetClass);
			Handler = ToolsetRegistrySubsystem.GetValue()->ToolsetRegistry.Find(ToolsetName);
		}
		return StaticCastSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset>(Handler);
	}

	TSubclassOf<UToolsetDefinition> ToolsetClass;
};

TSharedPtr<FJsonObject> GetFakeToolsetExpectedSchema()
{
	FJsonDomBuilder::FObject SchemaBuilder = MakeSchemaBuilder(
		FString(FakeToolsetName), FString("1.0"), FString(TEXT("Fake Toolset that does nothing.")));

	FJsonDomBuilder::FArray ToolsArray;
	// Add SimpleTool
	{
		FJsonDomBuilder::FObject InputSchema = MakeSchema();
		FJsonDomBuilder::FObject Properties;

		FString ParamName = TEXT("inString");
		Properties.Set(ParamName, MakeProperty(TEXT("string")));
		AddPropertiesToSchema(InputSchema, Properties);
		AddRequiredListToSchema(InputSchema, TArray<FString>({ParamName}));

		FJsonDomBuilder::FObject OutputSchema = MakeSchema();
		FJsonDomBuilder::FObject OutputProperties;
		OutputProperties.Set(ReturnValueName, MakeProperty(TEXT("string")));
		AddPropertiesToSchema(OutputSchema, OutputProperties);
		AddRequiredListToSchema(OutputSchema, TArray<FString>({ReturnValueName}));

		FJsonDomBuilder::FObject ToolEntry = MakeToolSchemaEntry(
			TEXT("ToolsetRegistryEditor.FakeToolset.SimpleTool"), TEXT("Simple tool that does nothing."),
			InputSchema, OutputSchema);

		AddToolSchema(SchemaBuilder, ToolsArray, ToolEntry);
	}

	// Add SimpleNoReturnTool
	{
		FJsonDomBuilder::FObject InputSchema = MakeSchema();
		FJsonDomBuilder::FObject Properties;

		FString ParamName = TEXT("inString");
		Properties.Set(ParamName, MakeProperty(TEXT("string")));
		AddPropertiesToSchema(InputSchema, Properties);
		AddRequiredListToSchema(InputSchema, TArray<FString>({ParamName}));
		CloseInputSchema(InputSchema);

		FJsonDomBuilder::FObject ToolEntry;
		ToolEntry.Set(TEXT("description"), TEXT("Simple tool that does nothing and returns nothing."));
		ToolEntry.Set(TEXT("name"), TEXT("ToolsetRegistryEditor.FakeToolset.SimpleNoReturnTool"));
		ToolEntry.Set(TEXT("inputSchema"), InputSchema);
		AddAccessModeToToolSchemaEntry(ToolEntry);

		AddToolSchema(SchemaBuilder, ToolsArray, ToolEntry);
	}

	return SchemaBuilder.AsJsonObject();
}

TSharedPtr<FJsonObject> GetFakeToolsetWithDefaultParamsExpectedSchema()
{
	FJsonDomBuilder::FObject SchemaBuilder = MakeSchemaBuilder(
		FString(TEXT("ToolsetRegistryEditor.FakeToolsetWithDefaultParams")), FString("1.0"),
		FString(TEXT("Fake Toolset that has method with default parameters.")));

	FJsonDomBuilder::FObject InputSchema = MakeSchema();
	FJsonDomBuilder::FObject Properties;

	FString ParamName1 = TEXT("inString");
	FString ParamName2 = TEXT("inValue");

	Properties.Set(ParamName1, MakeProperty(TEXT("string")));
	Properties.Set(ParamName2, MakeProperty(TEXT("integer"), MakeShared<FJsonValueNumber>(42)));
	AddPropertiesToSchema(InputSchema, Properties);
	AddRequiredListToSchema(InputSchema, TArray<FString>({ParamName1}));

	FJsonDomBuilder::FObject OutputSchema = MakeSchema();
	FJsonDomBuilder::FObject OutputProperties;
	OutputProperties.Set(ReturnValueName, MakeProperty(TEXT("string")));
	AddPropertiesToSchema(OutputSchema, OutputProperties);
	AddRequiredListToSchema(OutputSchema, TArray<FString>({ReturnValueName}));

	FJsonDomBuilder::FObject ToolEntry = MakeToolSchemaEntry(
		TEXT("ToolsetRegistryEditor.FakeToolsetWithDefaultParams.ToolWithDefaults"),
		TEXT("Method with some params with default values."),
		InputSchema, OutputSchema);

	FJsonDomBuilder::FArray ToolsArray;
	AddToolSchema(SchemaBuilder, ToolsArray, ToolEntry);

	return SchemaBuilder.AsJsonObject();
}

TSharedPtr<FJsonObject> GetFakeToolsetWithArrayParamsExpectedSchema()
{
	FJsonDomBuilder::FObject SchemaBuilder = MakeSchemaBuilder(
		FString(TEXT("ToolsetRegistryEditor.FakeToolsetWithArrayParams")), FString("1.0"),
		FString(TEXT("Fake Toolset that has method with TArray parameters.")));

	FJsonDomBuilder::FObject InputSchema = MakeSchema();

	FString ParamName1 = TEXT("arrayParamOne");
	FString ParamName2 = TEXT("arrayParamTwo");

	FJsonDomBuilder::FObject InputProperties;
	InputProperties.Set(ParamName1, MakeArrayProperty(TEXT("integer")));
	InputProperties.Set(ParamName2, MakeArrayProperty(TEXT("string")));
	AddPropertiesToSchema(InputSchema, InputProperties);
	AddRequiredListToSchema(InputSchema, TArray<FString>({ParamName1, ParamName2}));

	FJsonDomBuilder::FObject OutputSchema = MakeSchema();
	FJsonDomBuilder::FObject OutputProperties;
	OutputProperties.Set(ReturnValueName, MakeArrayProperty(TEXT("number")));
	AddPropertiesToSchema(OutputSchema, OutputProperties);
	AddRequiredListToSchema(OutputSchema, TArray<FString>({ReturnValueName}));

	FJsonDomBuilder::FObject ToolEntry = MakeToolSchemaEntry(
		TEXT("ToolsetRegistryEditor.FakeToolsetWithArrayParams.ToolWithArrays"),
		TEXT("Method with some params with TArray values."),
		InputSchema, OutputSchema);

	FJsonDomBuilder::FArray ToolsArray;
	AddToolSchema(SchemaBuilder, ToolsArray, ToolEntry);

	return SchemaBuilder.AsJsonObject();
}

TSharedPtr<FJsonObject> GetFakeToolsetWithSetParamsExpectedSchema()
{
	FJsonDomBuilder::FObject SchemaBuilder = MakeSchemaBuilder(
		FString(TEXT("ToolsetRegistryEditor.FakeToolsetWithSetParams")), FString("1.0"),
		FString(TEXT("Fake Toolset that has method with TSet parameters.")));

	FJsonDomBuilder::FObject InputSchema = MakeSchema();

	FString ParamName1 = TEXT("setParamOne");
	FString ParamName2 = TEXT("setParamTwo");

	FJsonDomBuilder::FObject InputProperties;
	InputProperties.Set(ParamName1, MakeSetProperty(TEXT("integer")));
	InputProperties.Set(ParamName2, MakeSetProperty(TEXT("string")));
	AddPropertiesToSchema(InputSchema, InputProperties);
	AddRequiredListToSchema(InputSchema, TArray<FString>({ParamName1, ParamName2}));

	FJsonDomBuilder::FObject OutputSchema = MakeSchema();
	FJsonDomBuilder::FObject OutputProperties;
	OutputProperties.Set(ReturnValueName, MakeSetProperty(TEXT("number")));
	AddPropertiesToSchema(OutputSchema, OutputProperties);
	AddRequiredListToSchema(OutputSchema, TArray<FString>({ReturnValueName}));

	FJsonDomBuilder::FObject ToolEntry = MakeToolSchemaEntry(
		TEXT("ToolsetRegistryEditor.FakeToolsetWithSetParams.ToolWithSets"),
		TEXT("Method with some params with TSet values."),
		InputSchema, OutputSchema);

	FJsonDomBuilder::FArray ToolsArray;
	AddToolSchema(SchemaBuilder, ToolsArray, ToolEntry);

	return SchemaBuilder.AsJsonObject();
}

TSharedPtr<FJsonObject> GetFakeToolsetWithMapParamsExpectedSchema()
{
	FJsonDomBuilder::FObject SchemaBuilder = MakeSchemaBuilder(
		FString(TEXT("ToolsetRegistryEditor.FakeToolsetWithMapParams")), FString("1.0"),
		FString(TEXT("Fake Toolset that has method with TMap parameters.")));

	FJsonDomBuilder::FObject InputSchema = MakeSchema();

	FString ParamName1 = TEXT("mapParamOne");
	FString ParamName2 = TEXT("mapParamTwo");

	FJsonDomBuilder::FObject InputProperties;
	InputProperties.Set(ParamName1, MakeMapProperty(TEXT("integer")));
	InputProperties.Set(ParamName2, MakeMapProperty(TEXT("string")));
	AddPropertiesToSchema(InputSchema, InputProperties);
	AddRequiredListToSchema(InputSchema, TArray<FString>({ParamName1, ParamName2}));

	FJsonDomBuilder::FObject OutputSchema = MakeSchema();
	FJsonDomBuilder::FObject OutputProperties;
	OutputProperties.Set(ReturnValueName, MakeMapProperty(TEXT("number")));
	AddPropertiesToSchema(OutputSchema, OutputProperties);
	AddRequiredListToSchema(OutputSchema, TArray<FString>({ReturnValueName}));

	FJsonDomBuilder::FObject ToolEntry = MakeToolSchemaEntry(
		TEXT("ToolsetRegistryEditor.FakeToolsetWithMapParams.ToolWithMaps"),
		TEXT("Method with some params with TMap values."),
		InputSchema, OutputSchema);

	FJsonDomBuilder::FArray ToolsArray;
	AddToolSchema(SchemaBuilder, ToolsArray, ToolEntry);

	return SchemaBuilder.AsJsonObject();
}

// Execute a tool in the context of a test case.
void UToolsetRegistryExecuteTool(
	FAutomationTestBase& Test, const FString& ToolsetName, const FString& ToolName,
	const FString& JsonInput, TFunction<void(UE::ToolsetRegistry::FJsonValueOrError&&)>&& OnResult)
{
	Test.AddCommand(
		UE::ToolsetRegistry::Internal::FUntilFutureCommand::Create<
			UE::ToolsetRegistry::FJsonValueOrError>(
				UAsyncFunctionResultFutureHandler::Create(
					UToolsetRegistry::ExecuteTool(
						ToolsetName, ToolName, JsonInput))->GetValueAsJson()
					.Next(
						[](TValueOrError<TSharedPtr<FJsonValue>, FString>&& Result) ->
							UE::ToolsetRegistry::FJsonValueOrError
						{
							return UE::ToolsetRegistry::FJsonValueOrError::FromGenericValueOrError(
								MoveTemp(Result));
						}),
				MoveTemp(OnResult)));
}

namespace
{
	const FString HidingToolsetName(TEXT("ToolsetRegistryEditor.FakeToolsetWithHiddenTools"));
	const FString HiddenToolName(TEXT("HiddenTool"));
	const FString VisibleToolName(TEXT("VisibleTool"));

	// Schema entries are named "Toolset.Tool".
	FString QualifiedToolName(const FString& ToolName)
	{
		return HidingToolsetName + TEXT(".") + ToolName;
	}

	// Registers a provider for the scope's lifetime, so FFunctionLibraryToolset::GetToolsToHide
	// actually calls into the definition under test instead of finding zero providers to ask. Holds
	// the provider strongly for that lifetime, since the registry's reference is weak.
	class FScopedFakePermissionProvider
	{
	public:
		explicit FScopedFakePermissionProvider(TArray<FString> Roles = {})
			: Provider(NewObject<UToolsetRegistryEditorTestPermissionProvider>())
		{
			Provider->Roles = MoveTemp(Roles);
			UE::ToolsetRegistry::FToolsetRegistry::Get()->RegisterToolsetPermissionProvider(Provider.Get());
		}

		~FScopedFakePermissionProvider()
		{
			UE::ToolsetRegistry::FToolsetRegistry::Get()->UnregisterToolsetPermissionProvider(Provider.Get());
		}

		void BroadcastPermissionsChanged() const
		{
			Provider->OnPermissionsChanged.Broadcast();
		}

	private:
		TStrongObjectPtr<UToolsetRegistryEditorTestPermissionProvider> Provider;
	};
}

BEGIN_DEFINE_SPEC(
	FFunctionLibraryToolsetSpec,
	"AIAssistant.ToolsetRegistry.FunctionLibraryToolset",
	ToolsetRegistryTest::Flags)
END_DEFINE_SPEC(FFunctionLibraryToolsetSpec)

void FFunctionLibraryToolsetSpec::Define()
{
	Describe(TEXT("Registration"), [this]
	{
		It(TEXT("rejects a null toolset class"), [this]
		{
			AddExpectedError(
				TEXT("Cannot register null toolset class"),
				EAutomationExpectedErrorFlags::Contains);
			ToolsetRegistryContainer Container(nullptr);
			TestTrue(TEXT("Null toolset class"), Container.ToolsetClass == nullptr);

			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			TestTrue(TEXT("Null toolset wrapper"), Toolset == nullptr);
		});

		It(TEXT("unregisters and re-registers a toolset class"), [this]
		{
			UClass* ToolsetClass = UFakeToolset::StaticClass();

			TestFalse(TEXT("Toolset unregistered before registering itself."),
					  UToolsetRegistry::IsToolsetClassRegistered(ToolsetClass));

			// Scope for registration of ToolsetClass.
			{
				ToolsetRegistryContainer Container(ToolsetClass);
				TestTrue(TEXT("Toolset registered after registering itself."),
						 UToolsetRegistry::IsToolsetClassRegistered(ToolsetClass));

				UToolsetRegistry::UnregisterToolsetClass(ToolsetClass);
				TestFalse(TEXT("Toolset unregistered after unregistering itself."),
						  UToolsetRegistry::IsToolsetClassRegistered(ToolsetClass));

				UToolsetRegistry::RegisterToolsetClass(ToolsetClass);
				TestTrue(TEXT("Toolset registered after re-registering itself."),
						 UToolsetRegistry::IsToolsetClassRegistered(ToolsetClass));
			}
		});

		It(TEXT("rejects a toolset class with no tools"), [this]
		{
			UClass* ToolsetClass = UFakeToolsetWithNoTools::StaticClass();
			AddExpectedError(TEXT("invalid tool list"));
			ToolsetRegistryContainer Container(ToolsetClass);
			TestFalse(TEXT("Toolset with no tools is not registered."),
					  UToolsetRegistry::IsToolsetClassRegistered(ToolsetClass));
		});
	});

	Describe(TEXT("Metadata"), [this]
	{
		It(TEXT("returns the toolset's name, version, and description"), [this]
		{
			ToolsetRegistryContainer Container(UFakeToolset::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			TestEqual(TEXT("Toolset returns its own name"),
					  Toolset->GetToolsetName(), FakeToolsetName);
			TestEqual(TEXT("Toolset returns default non-overridden version"),
					  Toolset->GetToolsetVersion(), FString(TEXT("1.0")));
			TestEqual(TEXT("Toolset returns description from class definition"),
					  Toolset->GetToolsetDescription(),
					  FString(TEXT("Fake Toolset that does nothing.")));
		});

		It(TEXT("returns an overridden version"), [this]
		{
			ToolsetRegistryContainer Container(UFakeToolsetWithVersionOverride::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			TestEqual(TEXT("Toolset returns overridden version"),
				Toolset->GetToolsetVersion(), FString(TEXT("1.5")));
		});
	});

	Describe(TEXT("GetSchema"), [this]
	{
		It(TEXT("returns the expected schema for a basic toolset"), [this]
		{
			ToolsetRegistryContainer Container(UFakeToolset::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			TSharedPtr<FJsonObject> ExpectedSchema = GetFakeToolsetExpectedSchema();

			FString ExpectedSchemaJson =
				UE::ToolsetRegistry::Internal::JsonToString(ExpectedSchema.ToSharedRef());
			FString OutputSchemaJson = Toolset->GetJsonSchema().ToJsonString();
			TestEqual(TEXT("Toolset schema matches expected"),
				OutputSchemaJson, ExpectedSchemaJson);
		});

		It(TEXT("includes default parameter values"), [this]
		{
			ToolsetRegistryContainer Container(UFakeToolsetWithDefaultParams::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			TSharedPtr<FJsonObject> ExpectedSchema =
				GetFakeToolsetWithDefaultParamsExpectedSchema();

			FString ExpectedSchemaJson =
				UE::ToolsetRegistry::Internal::JsonToString(ExpectedSchema.ToSharedRef());
			FString OutputSchemaJson = Toolset->GetJsonSchema().ToJsonString();
			TestEqual(TEXT("Toolset schema matches expected"),
				OutputSchemaJson, ExpectedSchemaJson);
		});

		It(TEXT("describes TArray parameters"), [this]
		{
			ToolsetRegistryContainer Container(UFakeToolsetWithArrayParams::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			TSharedPtr<FJsonObject> ExpectedSchema = GetFakeToolsetWithArrayParamsExpectedSchema();

			FString ExpectedSchemaJson =
				UE::ToolsetRegistry::Internal::JsonToString(ExpectedSchema.ToSharedRef());
			FString OutputSchemaJson = Toolset->GetJsonSchema().ToJsonString();
			TestEqual(TEXT("Toolset schema matches expected"),
				OutputSchemaJson, ExpectedSchemaJson);
		});

		It(TEXT("describes TMap parameters"), [this]
		{
			ToolsetRegistryContainer Container(UFakeToolsetWithMapParams::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			TSharedPtr<FJsonObject> ExpectedSchema = GetFakeToolsetWithMapParamsExpectedSchema();

			FString ExpectedSchemaJson =
				UE::ToolsetRegistry::Internal::JsonToString(ExpectedSchema.ToSharedRef());
			FString OutputSchemaJson = Toolset->GetJsonSchema().ToJsonString();
			TestEqual(TEXT("Toolset schema matches expected"),
				OutputSchemaJson, ExpectedSchemaJson);
		});

		It(TEXT("describes TSet parameters"), [this]
		{
			ToolsetRegistryContainer Container(UFakeToolsetWithSetParams::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			TSharedPtr<FJsonObject> ExpectedSchema = GetFakeToolsetWithSetParamsExpectedSchema();

			FString ExpectedSchemaJson =
				UE::ToolsetRegistry::Internal::JsonToString(ExpectedSchema.ToSharedRef());
			FString OutputSchemaJson = Toolset->GetJsonSchema().ToJsonString();
			TestEqual(TEXT("Toolset schema matches expected"),
				OutputSchemaJson, ExpectedSchemaJson);
		});
	});

	Describe(TEXT("Hiding"), [this]
	{
		// Tools a definition withholds are absent from the schema *and* uncallable. Hiding is
		// resolved inside FFunctionLibraryToolset, upstream of the registry's block/allow patterns,
		// so these tests cover both halves rather than assuming the schema alone gates execution.

		It(TEXT("omits a withheld tool from the schema"), [this]
		{
			FScopedFakePermissionProvider ProviderGuard;
			UFakeToolsetWithHiddenTools::ToolsToHide = {FName(*HiddenToolName)};
			ON_SCOPE_EXIT { UFakeToolsetWithHiddenTools::ToolsToHide.Reset(); };

			ToolsetRegistryContainer Container(UFakeToolsetWithHiddenTools::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			const TArray<FString> ToolNames = Toolset->GetJsonSchema().ListToolNames();
			TestFalse(TEXT("Schema omits the withheld tool"),
				ToolNames.Contains(QualifiedToolName(HiddenToolName)));
			TestTrue(TEXT("Schema keeps the sibling tool"),
				ToolNames.Contains(QualifiedToolName(VisibleToolName)));
		});

		It(TEXT("refuses to execute a withheld tool"), [this]
		{
			FScopedFakePermissionProvider ProviderGuard;
			UFakeToolsetWithHiddenTools::ToolsToHide = {FName(*HiddenToolName)};
			ON_SCOPE_EXIT { UFakeToolsetWithHiddenTools::ToolsToHide.Reset(); };

			ToolsetRegistryContainer Container(UFakeToolsetWithHiddenTools::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			// Absent from the schema is not enough - dispatch is a separate map, so a withheld tool
			// would still run unless execution is gated too.
			AddCommand(
				UE::ToolsetRegistry::Internal::FUntilFutureCommand::Create<
						TValueOrError<FString, FString>>(
					Toolset->ExecuteTool(HiddenToolName, FakeToolsetInput),
					[this](TValueOrError<FString, FString>&& Result) -> void
					{
						TestTrue(TEXT("Withheld tool is not executable"), Result.HasError());
					}));
		});

		It(TEXT("still executes a tool that is not withheld"), [this]
		{
			FScopedFakePermissionProvider ProviderGuard;
			UFakeToolsetWithHiddenTools::ToolsToHide = {FName(*HiddenToolName)};
			ON_SCOPE_EXIT { UFakeToolsetWithHiddenTools::ToolsToHide.Reset(); };

			ToolsetRegistryContainer Container(UFakeToolsetWithHiddenTools::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			AddCommand(
				UE::ToolsetRegistry::Internal::FUntilFutureCommand::Create<
						TValueOrError<FString, FString>>(
					Toolset->ExecuteTool(VisibleToolName, FakeToolsetInput),
					[this](TValueOrError<FString, FString>&& Result) -> void
					{
						if (TestTrue(TEXT("Sibling tool still runs"), Result.HasValue()))
						{
							TestEqual(TEXT("Sibling returns its output"),
								Result.GetValue(), TEXT(R"({"returnValue":"hello"})"));
						}
					}));
		});

		It(TEXT("reflects a change to the withheld set without re-registering"), [this]
		{
			// The withheld set is read from the definition on demand, so a change must be reflected
			// without re-registering - there's no cache to go stale.
			FScopedFakePermissionProvider ProviderGuard;
			UFakeToolsetWithHiddenTools::ToolsToHide.Reset();
			ON_SCOPE_EXIT { UFakeToolsetWithHiddenTools::ToolsToHide.Reset(); };

			ToolsetRegistryContainer Container(UFakeToolsetWithHiddenTools::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			TestTrue(TEXT("Nothing withheld: tool is listed"),
				Toolset->GetJsonSchema().ListToolNames().Contains(
					QualifiedToolName(HiddenToolName)));

			UFakeToolsetWithHiddenTools::ToolsToHide = {FName(*HiddenToolName)};
			TestFalse(TEXT("After withholding: tool is gone"),
				Toolset->GetJsonSchema().ListToolNames().Contains(
					QualifiedToolName(HiddenToolName)));

			UFakeToolsetWithHiddenTools::ToolsToHide.Reset();
			TestTrue(TEXT("After releasing: tool is listed again"),
				Toolset->GetJsonSchema().ListToolNames().Contains(
					QualifiedToolName(HiddenToolName)));
		});

		It(TEXT("withholds the union of every provider's tools"), [this]
		{
			// Two providers registered at once, each hiding a different tool plus one they both
			// hide. Covers FFunctionLibraryToolset asking every registered provider and unioning
			// the answers (with the overlap deduplicated), rather than assuming a single provider.
			FScopedFakePermissionProvider ProviderA({TEXT("HidesToolA")});
			FScopedFakePermissionProvider ProviderB({TEXT("HidesToolB")});

			const FString ToolsetName(
				TEXT("ToolsetRegistryEditor.FakeToolsetWithProviderAwareHiddenTools"));
			auto Qualified = [&ToolsetName](const TCHAR* ToolName)
			{
				return ToolsetName + TEXT(".") + ToolName;
			};

			ToolsetRegistryContainer Container(
				UFakeToolsetWithProviderAwareHiddenTools::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			const TArray<FString> ToolNames = Toolset->GetJsonSchema().ListToolNames();
			TestFalse(TEXT("ToolA withheld by ProviderA"),
				ToolNames.Contains(Qualified(TEXT("ToolA"))));
			TestFalse(TEXT("ToolB withheld by ProviderB"),
				ToolNames.Contains(Qualified(TEXT("ToolB"))));
			TestFalse(TEXT("SharedTool withheld by both"),
				ToolNames.Contains(Qualified(TEXT("SharedTool"))));
			TestTrue(TEXT("AlwaysVisibleTool withheld by neither"),
				ToolNames.Contains(Qualified(TEXT("AlwaysVisibleTool"))));
		});

		It(TEXT("disables a toolset that withholds itself until it stops withholding"), [this]
		{
			// A definition that withholds itself is treated as withholding every tool it has: the
			// schema lists none and none can be executed. The toolset stays registered, and the
			// registry disables it on its next filter pass and re-enables it once the definition
			// stops withholding.
			FScopedFakePermissionProvider ProviderGuard;
			UFakeToolsetThatHidesItself::bHidden = false;
			ON_SCOPE_EXIT { UFakeToolsetThatHidesItself::bHidden = false; };

			const FString OnlyToolName(TEXT("OnlyTool"));
			const FString QualifiedOnlyToolName(
				TEXT("ToolsetRegistryEditor.FakeToolsetThatHidesItself.OnlyTool"));

			ToolsetRegistryContainer Container(UFakeToolsetThatHidesItself::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			TestTrue(TEXT("Nothing withheld: tool is listed"),
				Toolset->GetJsonSchema().ListToolNames().Contains(QualifiedOnlyToolName));

			UFakeToolsetThatHidesItself::bHidden = true;
			TestTrue(TEXT("Withheld, registry not yet told: toolset is still enabled"),
				Toolset->IsEnabled());
			TestTrue(TEXT("Withheld: schema lists no tools"),
				Toolset->GetJsonSchema().ListToolNames().IsEmpty());
			ProviderGuard.BroadcastPermissionsChanged();
			TestFalse(TEXT("Withheld, registry told: toolset is disabled"), Toolset->IsEnabled());
			TestTrue(TEXT("Withheld, registry told: schema is empty"),
				Toolset->GetJsonSchema().IsEmpty());
			AddCommand(
				UE::ToolsetRegistry::Internal::FUntilFutureCommand::Create<
						TValueOrError<FString, FString>>(
					Toolset->ExecuteTool(OnlyToolName, FakeToolsetInput),
					[this](TValueOrError<FString, FString>&& Result) -> void
					{
						TestTrue(TEXT("Withheld: tool is not executable"), Result.HasError());
					}));

			UFakeToolsetThatHidesItself::bHidden = false;
			ProviderGuard.BroadcastPermissionsChanged();
			TestTrue(TEXT("After releasing: toolset is enabled again"), Toolset->IsEnabled());
			TestTrue(TEXT("After releasing: tool is listed again"),
				Toolset->GetJsonSchema().ListToolNames().Contains(QualifiedOnlyToolName));
		});
	});

	Describe(TEXT("ExecuteTool"), [this]
	{
		It(TEXT("calls the tool's function and returns its output"), [this]
		{
			ToolsetRegistryContainer Container(UFakeToolset::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			AddCommand(
				UE::ToolsetRegistry::Internal::FUntilFutureCommand::Create<
						TValueOrError<FString, FString>>(
					Toolset->ExecuteTool(FakeToolName, FakeToolsetInput),
					[this](TValueOrError<FString, FString>&& Result) -> void
					{
						if (TestTrue(TEXT("Tool has value"), Result.HasValue()))
						{
							TestEqual(TEXT("Tool execution returns expected output"),
								Result.GetValue(),
								TEXT(R"({"returnValue":"hello"})"));
						}
					}));
		});

		It(TEXT("returns an error for an unknown toolset name"), [this]
		{
			AddExpectedError(TEXT("not found"), EAutomationExpectedErrorFlags::Contains);
			UToolsetRegistryExecuteTool(
				*this, TEXT("ToolsetRegistryEditor.FakeToolsetInvalid"),
				FakeToolName, FakeToolsetInput,
				[this](UE::ToolsetRegistry::FJsonValueOrError&& Result) -> void
				{
					TestTrue(
						TEXT("Tool execution with invalid toolset name returns error"),
						Result.HasError());
				});
		});

		It(TEXT("returns an error for an unknown tool name"), [this]
		{
			ToolsetRegistryContainer Container(UFakeToolset::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			UToolsetRegistryExecuteTool(
				*this, FakeToolsetName, TEXT("SimpleToolInvalid"), FakeToolsetInput,
				[this](UE::ToolsetRegistry::FJsonValueOrError&& Result) -> void
				{
					TestTrue(
						TEXT("Tool execution with invalid tool name returns error"),
						Result.HasError());
				});
		});

		It(TEXT("returns an error for an unregistered toolset"), [this]
		{
			// Ensure it is unregistered
			UToolsetRegistry::UnregisterToolsetClass(UFakeToolset::StaticClass());

			AddExpectedError(TEXT("not found"), EAutomationExpectedErrorFlags::Contains);
			UToolsetRegistryExecuteTool(
				*this, FakeToolsetName, FakeToolName, FakeToolsetInput,
				[this](UE::ToolsetRegistry::FJsonValueOrError&& Result) -> void
				{
					TestTrue(
						TEXT("Tool execution with unregistered toolset returns error"),
						Result.HasError());
				});
		});

		It(TEXT("returns a null return value for a tool that returns nothing"), [this]
		{
			ToolsetRegistryContainer Container(UFakeToolset::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			UToolsetRegistryExecuteTool(
				*this, FakeToolsetName, TEXT("SimpleNoReturnTool"), FakeToolsetInput,
				[this](UE::ToolsetRegistry::FJsonValueOrError&& Result) -> void
				{
					if (!TestFalse(
						TEXT("Tool execution with no return value runs without error"),
						Result.HasError()))
					{
						return;
					}
					TestEqual(
						TEXT("Tool execution returns expected output"),
						Result.GetValue()->AsString(),
						TEXT(R"({"returnValue":null})"));
				});
		});

		It(TEXT("fills in a parameter's default value"), [this]
		{
			ToolsetRegistryContainer Container(UFakeToolsetWithDefaultParams::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			UToolsetRegistryExecuteTool(
				*this,
				TEXT("ToolsetRegistryEditor.FakeToolsetWithDefaultParams"),
				TEXT("ToolWithDefaults"),
				FakeToolsetInput,
				[this](UE::ToolsetRegistry::FJsonValueOrError&& Result) -> void
				{
					if (!TestFalse(
							TEXT("Tool execution with default param returns without error"),
							Result.HasError()))
					{
						return;
					}
					TestEqual(
						TEXT("Tool execution returns expected output"),
						Result.GetValue()->AsString(),
						TEXT(R"({"returnValue":"hello: 42"})"));
				});
		});

		It(TEXT("returns an error for input that does not match the schema"), [this]
		{
			ToolsetRegistryContainer Container(UFakeToolset::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			FString Input = TEXT(R"({"not_expected":"bad_value"})");

			UToolsetRegistryExecuteTool(
				*this,
				FakeToolsetName, FakeToolName, Input,
				[this](UE::ToolsetRegistry::FJsonValueOrError&& Result) -> void
				{
					TestTrue(
						TEXT("Tool execution with invalid param returns with error"),
						Result.HasError());
				});
		});

		It(TEXT("returns the error a C++ tool raises"), [this]
		{
			ToolsetRegistryContainer Container(UFakeErrorProneToolset::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			UToolsetRegistryExecuteTool(
				*this,
				Toolset->GetToolsetName(), TEXT("BuggyTool"), TEXT(""),
				[this](UE::ToolsetRegistry::FJsonValueOrError&& Result) -> void
				{
					if (!TestTrue(
							TEXT("Tool execution with invalid param returns with error"),
							Result.HasError()))
					{
						return;
					}
					TestEqual(
						TEXT("Tool execution with buggy tool returns correct raised exception"),
						Result.GetError(), UFakeErrorProneToolset::ErrorMessage);
				});
		});

		It(TEXT("returns an error for an invalid object parameter"), [this]
		{
			ToolsetRegistryContainer Container(UFakeToolsetWithObjectParams::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			UToolsetRegistryExecuteTool(
				*this,
				Toolset->GetToolsetName(),
				TEXT("TestObjectParam"),
				TEXT(R"({"testObject": {"refPath": "/Invalid/Path/DoesNotExist"}})"),
				[this](UE::ToolsetRegistry::FJsonValueOrError&& Result) -> void
				{
					if (!TestTrue(
							TEXT("Tool call with invalid object param has error"),
							Result.HasError()))
					{
						return;
					}
					TestTrue(
						TEXT("Tool call with invalid object param error"),
						Result.GetError().Contains(TEXT("is not a valid")));
				});
		});

		It(TEXT("returns the exception a Python tool raises"), [this]
		{
			if (!IPythonScriptPlugin::Get()->IsPythonAvailable())
			{
				AddInfo(TEXT("Skipping because Python is unavailable"));
				return;
			}

			FPythonCommandEx PythonCommand = FPythonCommandEx();
			PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteStatement;
			PythonCommand.Command = TEXT(
				"from toolset_registry.tests.demo_toolset import ErrorProneToolset; "
				"import unreal; unreal.ToolsetRegistry.register_toolset_class(ErrorProneToolset)");
			if (!TestTrue(TEXT("Register ErrorProneToolset"),
					IPythonScriptPlugin::Get()->ExecPythonCommandEx(PythonCommand)))
			{
				return;
			}

			UToolsetRegistryExecuteTool(
				*this,
				TEXT("toolset_registry.tests.demo_toolset.ErrorProneToolset"), TEXT("bad_tool"),
				TEXT(R"({"msg":"Hi"})"),
				[this](UE::ToolsetRegistry::FJsonValueOrError&& Result) -> void
				{
					if (TestTrue(TEXT("Tool error was returned"), Result.HasError()))
					{
						TestEqual(
							TEXT("Error is expected exception message"), Result.GetError(),
							TEXT("Bad tool bad"));
					}
					FPythonCommandEx PythonCommand = FPythonCommandEx();
					PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteStatement;
					PythonCommand.Command = TEXT(
						"from toolset_registry.tests.demo_toolset import ErrorProneToolset; "
						"import unreal; "
						"unreal.ToolsetRegistry.unregister_toolset_class(ErrorProneToolset)");
					TestTrue(
						"Unregister ErrorProneToolset",
						IPythonScriptPlugin::Get()->ExecPythonCommandEx(PythonCommand));
				});
		});
	});

	Describe(TEXT("GetToolNames"), [this]
	{
		It(TEXT("ignores untagged functions and rejects invalid tagged ones"), [this]
		{
			AddExpectedError(
				TEXT("is not static on a class that does not opt into instance dispatch"),
				EAutomationExpectedMessageFlags::Contains);
			ToolsetRegistryContainer Container(UFakeToolsetWithInvalidUFunctions::StaticClass());
			TSharedPtr<UE::ToolsetRegistry::FFunctionLibraryToolset> Toolset =
				Container.ToolsetHandler();
			if (!TestTrue(TEXT("Valid toolset handler returned"), Toolset.IsValid()))
			{
				return;
			}

			TArray<FString> ToolNames = Toolset->GetToolNames();

			if (!TestEqual(TEXT("Only one valid tool should be included"), ToolNames.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("Only \"SimplePrivateTool\" should be valid tool"),
				ToolNames[0], FString("SimplePrivateTool"));
		});
	});

	Describe(TEXT("GetToolsetClassName"), [this]
	{
		It(TEXT("qualifies the class name with the rightmost package name"), [this]
		{
			UClass* ToolsetClass = UFakeToolset::StaticClass();
			FString ToolsetName =
				UE::ToolsetRegistry::FFunctionLibraryToolset::GetToolsetClassName(ToolsetClass);
			FString PackageName = ToolsetClass->GetOuter()->GetName();
			FString PathName = ToolsetClass->GetPathName();
			FString ClassName = ToolsetClass->GetName();
			TestNotEqual(TEXT("Toolset name should not be Class name"), ToolsetName, ClassName);
			TestNotEqual(TEXT("Toolset name should not be same as Path name"),
				ToolsetName, PathName);
			TestTrue(TEXT("Toolset name should include Class name"),
				ToolsetName.Contains(ClassName));
			int32 DotIndex;
			TestTrue(TEXT("Toolset name should include a namespace qualifier"),
				ToolsetName.FindLastChar('.', DotIndex));
			FString ToolsetNamespace = ToolsetName.Left(DotIndex);
			FString ToolsetNameClass = ToolsetName.RightChop(DotIndex + 1);
			TestEqual(TEXT("Toolset name should have class name last"),
				ToolsetNameClass, ClassName);
			int32 SlashIndex;
			TestTrue(TEXT("Toolset package should be slash-separated"),
				PackageName.FindLastChar('/', SlashIndex));
			FString PackageLast = PackageName.RightChop(SlashIndex + 1);
			TestEqual(TEXT("Toolset name namespace should be rightmost package part"),
				ToolsetNamespace, PackageLast);
		});

		It(TEXT("returns an empty name for a null class"), [this]
		{
			FString ToolsetName =
				UE::ToolsetRegistry::FFunctionLibraryToolset::GetToolsetClassName(nullptr);
			TestTrue(TEXT("Toolset name for null UClass should be empty"), ToolsetName.IsEmpty());
		});
	});
}

DEFINE_SPEC(FToolsetRegistryToolsetTestGetAllSchemas,
			"AIAssistant.ToolsetRegistry.FunctionLibraryToolset.GetAllSchemas", ToolsetRegistryTest::Flags)

void FToolsetRegistryToolsetTestGetAllSchemas::Define()
{
	Describe("UToolsetRegistry::GetAllToolsetJsonSchemas", [this]()
	{
		It("should return exactly ToJsonArrayString of FToolsetRegistry::GetToolsetJsonSchemas", [this]()
		{
			auto ToolsetRegistrySubsystem = UToolsetRegistrySubsystem::Get();
			if (!ToolsetRegistrySubsystem.HasValue())
			{
				AddError(TEXT("Toolset Registry subsystem unavailable"));
				return;
			}
			FString AllSchemas = UE::ToolsetRegistry::ToJsonArrayString(
				ToolsetRegistrySubsystem.GetValue()->ToolsetRegistry.GetToolsetJsonSchemas());
			TestEqual(TEXT("Schemas text output"), AllSchemas,
					  UToolsetRegistry::GetAllToolsetJsonSchemas());
		});
	});
}

#endif	// WITH_DEV_AUTOMATION_TESTS

