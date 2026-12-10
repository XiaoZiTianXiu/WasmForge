// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/InterfaceToolsetTest.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Logging/LogVerbosity.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Class.h"
#include "UObject/Object.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"

#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "Tests/ToolsetRegistryTestFlags.h"

// Outside the automation guard because UHT emits the exec thunks and vtable entries for these
// members in every configuration. Compiling the bodies out leaves the references with nothing to
// resolve against wherever WITH_DEV_AUTOMATION_TESTS is 0, such as a cooked Shipping editor.
int32 UInterfaceOnlyToolset::GetInterfaceOnlyValue()
{
	return 42;
}

TWeakObjectPtr<UInstanceDispatchToolset> UInstanceDispatchToolset::TargetOverride;

int32 UInstanceDispatchToolset::Increment()
{
	return ++CallCount;
}

int32 UBadNonStaticToolset::NotStatic()
{
	return 0;
}

int32 UInstanceArgumentToolset::Add(int32 Amount)
{
	CallCount += Amount;
	return CallCount;
}

int32 UInstanceArgumentToolset::GetStaticValue()
{
	return 42;
}

int32 UBadBothDispatchToolset::NotStatic()
{
	return 0;
}

int32 UBadInstanceParamToolset::TakesInstance(int32 Instance)
{
	return Instance;
}

#if WITH_DEV_AUTOMATION_TESTS

// What GetToolsetClassName renders for a class in /Script/ToolsetRegistryEditor: "<Module>.<Class>"
// with UClass::GetName having already dropped the U prefix. Spelled out rather than computed
// because FFunctionLibraryToolset lives in ToolsetRegistry/Private and is unreachable from here.
// A bare pointer so the spec's lambdas can name it without a capture.
static const TCHAR* const InstanceDispatchToolsetName =
	TEXT("ToolsetRegistryEditor.InstanceDispatchToolset");
static const TCHAR* const InstanceArgumentToolsetName =
	TEXT("ToolsetRegistryEditor.InstanceArgumentToolset");

// Returns the inputSchema of the tool whose qualified name ends in ".ToolName" in a toolset
// schema, or null when the schema has no such tool.
static TSharedPtr<FJsonObject> FindToolInputSchema(const FString& ToolsetSchema, const TCHAR* ToolName)
{
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* Tools = nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<TCHAR>::Create(ToolsetSchema), Root) || !Root
		|| !Root->TryGetArrayField(TEXT("tools"), Tools))
	{
		return nullptr;
	}

	const FString NameSuffix = FString(TEXT(".")) + ToolName;
	for (const TSharedPtr<FJsonValue>& Tool : *Tools)
	{
		const TSharedPtr<FJsonObject>* ToolObject = nullptr;
		FString Name;
		const TSharedPtr<FJsonObject>* InputSchema = nullptr;
		if (Tool->TryGetObject(ToolObject) && (*ToolObject)->TryGetStringField(TEXT("name"), Name)
			&& Name.EndsWith(NameSuffix) && (*ToolObject)->TryGetObjectField(TEXT("inputSchema"), InputSchema))
		{
			return *InputSchema;
		}
	}
	return nullptr;
}

// The input of an Add call on Target.
static FString MakeAddInput(const UObject* Target, int32 Amount)
{
	return FString::Printf(TEXT("{\"instance\": {\"refPath\": \"%s\"}, \"Amount\": %d}"),
		*Target->GetPathName(), Amount);
}

BEGIN_DEFINE_SPEC(FToolsetProviderSpec,
	"AIAssistant.ToolsetRegistry.ToolsetProvider",
	ToolsetRegistryTest::Flags)
END_DEFINE_SPEC(FToolsetProviderSpec)

void FToolsetProviderSpec::Define()
{
	Describe(TEXT("RegisterToolsetClass"), [this]
		{
			It(TEXT("refuses to register a class that does not implement the interface."), [this]()
				{
					AddExpectedError(TEXT("does not implement IToolsetProvider"),
						EAutomationExpectedErrorFlags::Contains, 1);
					UToolsetRegistry::RegisterToolsetClass(UObject::StaticClass());
					TestFalse("NotRegistered",
						UToolsetRegistry::IsToolsetRegistered(TEXT("CoreUObject.Object")));
				});
		});

	Describe(TEXT("An interface-only toolset"), [this]()
		{
			AfterEach([this]()
				{
					UToolsetRegistry::UnregisterToolsetClass(UInterfaceOnlyToolset::StaticClass());
				});

			It(TEXT("registers."), [this]()
				{
					UToolsetRegistry::RegisterToolsetClass(UInterfaceOnlyToolset::StaticClass());
					TestTrue("Registered",
						UToolsetRegistry::IsToolsetClassRegistered(UInterfaceOnlyToolset::StaticClass()));
				});

			It(TEXT("reports the version from its interface override."), [this]()
				{
					UToolsetRegistry::RegisterToolsetClass(UInterfaceOnlyToolset::StaticClass());
					const FString Schema =
						UToolsetRegistry::GetToolsetJsonSchema(UInterfaceOnlyToolset::StaticClass());
					TestTrue("VersionInSchema", Schema.Contains(TEXT("\"9.9\"")));
				});

			It(TEXT("exposes its AICallable tool in the schema."), [this]()
				{
					UToolsetRegistry::RegisterToolsetClass(UInterfaceOnlyToolset::StaticClass());
					const FString Schema =
						UToolsetRegistry::GetToolsetJsonSchema(UInterfaceOnlyToolset::StaticClass());
					TestTrue("ToolInSchema", Schema.Contains(TEXT("GetInterfaceOnlyValue")));
				});

			It(TEXT("is admitted by ImplementsInterface where IsChildOf would miss it."), [this]()
				{
					// ManifestBakerTest covers ModuleManifestBaker.cpp's sweep, and UnrealConsoleStartup.cpp
					// is startup code with no test seam, so this does not exercise either. It pins the one
					// thing the predicate swap in both of them depends on: ImplementsInterface admits an
					// interface-only class that IsChildOf would have missed, while still admitting the
					// classic UToolsetDefinition base so existing toolsets are not dropped by the swap.
					TestTrue("NewPredicateAdmitsInterfaceOnly",
						UInterfaceOnlyToolset::StaticClass()->ImplementsInterface(
							UToolsetProvider::StaticClass()));
					TestFalse("OldPredicateWouldHaveMissedIt",
						UInterfaceOnlyToolset::StaticClass()->IsChildOf(UToolsetDefinition::StaticClass()));
					TestTrue("NewPredicateStillAdmitsClassicBase",
						UToolsetDefinition::StaticClass()->ImplementsInterface(
							UToolsetProvider::StaticClass()));
				});
		});

	Describe(TEXT("An instance-dispatch toolset"), [this]()
		{
			It(TEXT("runs its tool on the resolved instance, not the CDO."), [this]()
				{
					TStrongObjectPtr<UInstanceDispatchToolset> Target(
						NewObject<UInstanceDispatchToolset>());
					UInstanceDispatchToolset::TargetOverride = Target.Get();
					ON_SCOPE_EXIT
					{
						UToolsetRegistry::UnregisterToolsetClass(
							UInstanceDispatchToolset::StaticClass());
						UInstanceDispatchToolset::TargetOverride = nullptr;
					};

					UToolsetRegistry::RegisterToolsetClass(UInstanceDispatchToolset::StaticClass());
					TestTrue("Registered", UToolsetRegistry::IsToolsetClassRegistered(
						UInstanceDispatchToolset::StaticClass()));

					// Two calls, so the assertion distinguishes "reached the instance" from
					// "reached a fresh object each time".
					UAsyncFunctionResultString* First = UToolsetRegistry::ExecuteTool(
						InstanceDispatchToolsetName, TEXT("Increment"), TEXT("{}"));
					UAsyncFunctionResultString* Second = UToolsetRegistry::ExecuteTool(
						InstanceDispatchToolsetName, TEXT("Increment"), TEXT("{}"));

					// Increment returns int32, not a UAsyncFunctionResult, so the whole path
					// resolves inline. Asserting that here turns a regression to an async path
					// into a clear failure rather than a confusing count of 0.
					TestTrue("FirstCompletedInline", First->bIsComplete);
					TestTrue("SecondCompletedInline", Second->bIsComplete);
					TestEqual(TEXT("FirstSucceeded"), First->Error, FString());
					TestEqual(TEXT("SecondSucceeded"), Second->Error, FString());

					TestEqual("InstanceMutated", Target->CallCount, 2);
					TestEqual("CdoUntouched",
						GetDefault<UInstanceDispatchToolset>()->CallCount, 0);
				});

			It(TEXT("rebinds to an instance that only appears after registration."), [this]()
				{
					// A subsystem that is not up yet when the toolset registers. Nothing notifies
					// the registry when it arrives, so the first call has to notice the identity
					// change and rebuild its tool calls.
					UInstanceDispatchToolset::TargetOverride = nullptr;
					ON_SCOPE_EXIT
					{
						UToolsetRegistry::UnregisterToolsetClass(
							UInstanceDispatchToolset::StaticClass());
						UInstanceDispatchToolset::TargetOverride = nullptr;
					};

					UToolsetRegistry::RegisterToolsetClass(UInstanceDispatchToolset::StaticClass());
					TestTrue("Registered", UToolsetRegistry::IsToolsetClassRegistered(
						UInstanceDispatchToolset::StaticClass()));

					TStrongObjectPtr<UInstanceDispatchToolset> Target(
						NewObject<UInstanceDispatchToolset>());
					UInstanceDispatchToolset::TargetOverride = Target.Get();

					UAsyncFunctionResultString* Result = UToolsetRegistry::ExecuteTool(
						InstanceDispatchToolsetName, TEXT("Increment"), TEXT("{}"));

					TestEqual(TEXT("Succeeded"), Result->Error, FString());
					TestEqual("LateInstanceMutated", Target->CallCount, 1);
				});

			It(TEXT("fails the call with a diagnostic when the target is unresolved."), [this]()
				{
					UInstanceDispatchToolset::TargetOverride = nullptr;
					ON_SCOPE_EXIT
					{
						UToolsetRegistry::UnregisterToolsetClass(
							UInstanceDispatchToolset::StaticClass());
					};

					UToolsetRegistry::RegisterToolsetClass(UInstanceDispatchToolset::StaticClass());
					UAsyncFunctionResultString* Result = UToolsetRegistry::ExecuteTool(
						InstanceDispatchToolsetName, TEXT("Increment"), TEXT("{}"));

					TestTrue("Errored", !Result->Error.IsEmpty());
					TestTrue("NamesTheClass",
						Result->Error.Contains(TEXT("InstanceDispatchToolset")));
				});
		});

	Describe(TEXT("The bake rule for non-static tools"), [this]()
		{
			It(TEXT("rejects a non-static tool that did not opt into instance dispatch."), [this]()
				{
					AddExpectedError(TEXT("does not opt into instance dispatch"),
						EAutomationExpectedErrorFlags::Contains, 1);
					AddExpectedMessage(TEXT("invalid tool list"), ELogVerbosity::Warning,
						EAutomationExpectedMessageFlags::Contains, 1);
					UToolsetRegistry::RegisterToolsetClass(UBadNonStaticToolset::StaticClass());
					TestFalse("NotRegistered", UToolsetRegistry::IsToolsetClassRegistered(
						UBadNonStaticToolset::StaticClass()));
				});

			It(TEXT("rejects a non-static tool on a class that opts into both dispatch modes."), [this]()
				{
					AddExpectedError(TEXT("both UsesInstanceDispatch and UsesInstanceArgument"),
						EAutomationExpectedErrorFlags::Contains, 1);
					AddExpectedMessage(TEXT("invalid tool list"), ELogVerbosity::Warning,
						EAutomationExpectedMessageFlags::Contains, 1);
					UToolsetRegistry::RegisterToolsetClass(UBadBothDispatchToolset::StaticClass());
					TestFalse("NotRegistered", UToolsetRegistry::IsToolsetClassRegistered(
						UBadBothDispatchToolset::StaticClass()));
				});

			It(TEXT("rejects a tool with a parameter named like the instance argument."), [this]()
				{
					AddExpectedError(TEXT("which UsesInstanceArgument reserves"),
						EAutomationExpectedErrorFlags::Contains, 1);
					AddExpectedMessage(TEXT("invalid tool list"), ELogVerbosity::Warning,
						EAutomationExpectedMessageFlags::Contains, 1);
					UToolsetRegistry::RegisterToolsetClass(UBadInstanceParamToolset::StaticClass());
					TestFalse("NotRegistered", UToolsetRegistry::IsToolsetClassRegistered(
						UBadInstanceParamToolset::StaticClass()));
				});
		});

	Describe(TEXT("An instance-argument toolset"), [this]()
		{
			BeforeEach([this]()
				{
					UToolsetRegistry::RegisterToolsetClass(UInstanceArgumentToolset::StaticClass());
				});

			AfterEach([this]()
				{
					UToolsetRegistry::UnregisterToolsetClass(UInstanceArgumentToolset::StaticClass());
				});

			It(TEXT("gives its non-static tool a required instance argument, listed first."), [this]()
				{
					const TSharedPtr<FJsonObject> InputSchema = FindToolInputSchema(
						UToolsetRegistry::GetToolsetJsonSchema(UInstanceArgumentToolset::StaticClass()), TEXT("Add"));
					if (!TestNotNull(TEXT("AddInputSchema"), InputSchema.Get()))
					{
						return;
					}

					const TSharedPtr<FJsonObject>* Properties = nullptr;
					if (!TestTrue(TEXT("HasProperties"), InputSchema->TryGetObjectField(TEXT("properties"), Properties)))
					{
						return;
					}
					TArray<FString> PropertyNames;
					for (const auto& Pair : (*Properties)->Values)
					{
						PropertyNames.Add(*Pair.Key);
					}
					TestEqual(TEXT("PropertyNames"), FString::Join(PropertyNames, TEXT(",")), FString(TEXT("instance,Amount")));

					const TSharedPtr<FJsonObject>* InstanceSchema = nullptr;
					FString InstanceTitle;
					TestTrue(TEXT("InstanceIsAnObject"), (*Properties)->TryGetObjectField(TEXT("instance"), InstanceSchema));
					TestTrue(TEXT("InstanceNamesItsClass"), InstanceSchema && (*InstanceSchema)->TryGetStringField(TEXT("title"), InstanceTitle)
						&& InstanceTitle == UInstanceArgumentToolset::StaticClass()->GetPathName());

					TArray<FString> Required;
					InputSchema->TryGetStringArrayField(TEXT("required"), Required);
					TestTrue(TEXT("InstanceIsRequired"), Required.Contains(TEXT("instance")));
				});

			It(TEXT("gives its static tool no instance argument."), [this]()
				{
					const TSharedPtr<FJsonObject> InputSchema = FindToolInputSchema(
						UToolsetRegistry::GetToolsetJsonSchema(UInstanceArgumentToolset::StaticClass()), TEXT("GetStaticValue"));
					if (!TestNotNull(TEXT("GetStaticValueInputSchema"), InputSchema.Get()))
					{
						return;
					}

					// A tool without parameters may have no "properties" at all, which also means no instance argument.
					const TSharedPtr<FJsonObject>* Properties = nullptr;
					const bool bHasInstanceProperty = InputSchema->TryGetObjectField(TEXT("properties"), Properties)
						&& (*Properties)->HasField(TEXT("instance"));
					TestFalse(TEXT("NoInstanceProperty"), bHasInstanceProperty);

					TArray<FString> Required;
					InputSchema->TryGetStringArrayField(TEXT("required"), Required);
					TestFalse(TEXT("InstanceNotRequired"), Required.Contains(TEXT("instance")));
				});

			It(TEXT("runs its non-static tool on the object each call names."), [this]()
				{
					TStrongObjectPtr<UInstanceArgumentToolset> First(NewObject<UInstanceArgumentToolset>());
					TStrongObjectPtr<UInstanceArgumentToolset> Second(NewObject<UInstanceArgumentToolset>());

					UAsyncFunctionResultString* FirstResult = UToolsetRegistry::ExecuteTool(
						InstanceArgumentToolsetName, TEXT("Add"), MakeAddInput(First.Get(), 7));
					UAsyncFunctionResultString* SecondResult = UToolsetRegistry::ExecuteTool(
						InstanceArgumentToolsetName, TEXT("Add"), MakeAddInput(Second.Get(), 3));

					TestEqual(TEXT("FirstSucceeded"), FirstResult->Error, FString());
					TestEqual(TEXT("SecondSucceeded"), SecondResult->Error, FString());
					TestTrue(TEXT("FirstReturnsItsCount"), FirstResult->Value.Contains(TEXT("7")));
					TestEqual(TEXT("FirstMutated"), First->CallCount, 7);
					TestEqual(TEXT("SecondMutated"), Second->CallCount, 3);
					TestEqual(TEXT("CdoUntouched"), GetDefault<UInstanceArgumentToolset>()->CallCount, 0);
				});

			It(TEXT("accepts the instance as a bare object path."), [this]()
				{
					TStrongObjectPtr<UInstanceArgumentToolset> Target(NewObject<UInstanceArgumentToolset>());
					const FString Input = FString::Printf(TEXT("{\"instance\": \"%s\", \"Amount\": 5}"), *Target->GetPathName());

					UAsyncFunctionResultString* Result = UToolsetRegistry::ExecuteTool(
						InstanceArgumentToolsetName, TEXT("Add"), Input);

					TestEqual(TEXT("Succeeded"), Result->Error, FString());
					TestEqual(TEXT("Mutated"), Target->CallCount, 5);
				});

			It(TEXT("runs its static tool without an instance."), [this]()
				{
					UAsyncFunctionResultString* Result = UToolsetRegistry::ExecuteTool(
						InstanceArgumentToolsetName, TEXT("GetStaticValue"), TEXT("{}"));

					TestEqual(TEXT("Succeeded"), Result->Error, FString());
					TestTrue(TEXT("ReturnsTheValue"), Result->Value.Contains(TEXT("42")));
				});

			It(TEXT("fails a call that does not give an instance."), [this]()
				{
					UAsyncFunctionResultString* Result = UToolsetRegistry::ExecuteTool(
						InstanceArgumentToolsetName, TEXT("Add"), TEXT("{\"Amount\": 1}"));

					TestTrue(TEXT("Errored"), Result->Error.Contains(TEXT("instance")));
				});

			It(TEXT("fails a call whose instance is not of the toolset class."), [this]()
				{
					const FString Input = FString::Printf(TEXT("{\"instance\": {\"refPath\": \"%s\"}, \"Amount\": 1}"),
						*GetTransientPackage()->GetPathName());

					UAsyncFunctionResultString* Result = UToolsetRegistry::ExecuteTool(
						InstanceArgumentToolsetName, TEXT("Add"), Input);

					TestTrue(TEXT("Errored"), Result->Error.Contains(TEXT("is not a valid InstanceArgumentToolset")));
				});

			It(TEXT("fails a call whose instance is the class default object."), [this]()
				{
					UAsyncFunctionResultString* Result = UToolsetRegistry::ExecuteTool(
						InstanceArgumentToolsetName, TEXT("Add"), MakeAddInput(GetDefault<UInstanceArgumentToolset>(), 1));

					TestTrue(TEXT("Errored"), Result->Error.Contains(TEXT("is not a valid InstanceArgumentToolset")));
					TestEqual(TEXT("CdoUntouched"), GetDefault<UInstanceArgumentToolset>()->CallCount, 0);
				});

			It(TEXT("fails a call whose instance has been destroyed."), [this]()
				{
					UInstanceArgumentToolset* Target = NewObject<UInstanceArgumentToolset>();
					const FString Input = MakeAddInput(Target, 1);
					Target->MarkAsGarbage();

					UAsyncFunctionResultString* Result = UToolsetRegistry::ExecuteTool(
						InstanceArgumentToolsetName, TEXT("Add"), Input);

					TestFalse(TEXT("Errored"), Result->Error.IsEmpty());
					TestEqual(TEXT("NotMutated"), Target->CallCount, 0);
				});
		});

	Describe(TEXT("The class picker filter on the registry's toolset-class parameters"), [this]()
		{
			It(TEXT("is carried by the parameter and names a live interface."), [this]()
				{
					// UK2Node_CallFunction::GetPinMetaData takes function-level metadata only when
					// its value equals the pin name, so MustImplement in a UFUNCTION meta block
					// never reaches SGraphPinClass and the picker offers every UObject subclass.
					// Reading it off the parameter property is reading what the pin reads.
					static const TCHAR* const ClassParamFunctions[] = {
						TEXT("RegisterToolsetClass"),
						TEXT("UnregisterToolsetClass"),
						TEXT("IsToolsetClassRegistered"),
						TEXT("GetToolsetJsonSchema") };

					for (const TCHAR* const FunctionName : ClassParamFunctions)
					{
						UFunction* Function =
							UToolsetRegistry::StaticClass()->FindFunctionByName(FName(FunctionName));
						if (!TestNotNull(FunctionName, Function))
						{
							continue;
						}

						FProperty* Param = Function->FindPropertyByName(TEXT("InToolsetClass"));
						if (!TestNotNull(
							*FString::Printf(TEXT("%s.InToolsetClass"), FunctionName), Param))
						{
							continue;
						}

						const FString Filter = Param->GetMetaData(TEXT("MustImplement"));
						TestEqual(*FString::Printf(TEXT("%s filter"), FunctionName), Filter,
							FString(TEXT("/Script/ToolsetCore.ToolsetProvider")));

						// A path that stopped resolving would leave the picker just as unfiltered,
						// and just as quietly.
						TestTrue(*FString::Printf(TEXT("%s resolves"), FunctionName),
							UClass::TryFindTypeSlow<UClass>(Filter) ==
								UToolsetProvider::StaticClass());
					}
				});
		});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
