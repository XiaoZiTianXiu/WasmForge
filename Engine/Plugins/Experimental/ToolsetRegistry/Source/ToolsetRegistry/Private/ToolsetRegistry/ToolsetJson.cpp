// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetJson.h"

#if WITH_EDITOR
#include "Editor.h"
#endif
#include "JsonGlobals.h"
#include "JsonObjectConverter.h"
#include "JsonObjectStructInterface.h"
#include "JsonSchema/JsonSchemaGenerator.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Modules/ModuleManager.h"
#include "Misc/AssertionMacros.h"

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/PropertyAccessors.h"
#include "ToolsetRegistry/RaiseScriptError.h"
#include "ToolsetRegistry/ToolsetJsonConverter.h"
#include "ToolsetRegistry/ToolsetRegistry.h"

namespace
{
	// Use RequiredModules::EnsureLoaded() to lazily load required modules.
	class RequiredModules
	{
	private:
		RequiredModules()
		{
#if WITH_EDITOR
			FModuleManager::Get().LoadModuleChecked(TEXT("JsonUtilitiesEditor"));
#endif
		}

	public:
		static void EnsureLoaded()
		{
			// Construct a singleton to ensure required modules are loaded for methods
			// in this class.
			static RequiredModules Load;
		}
	};

}

namespace UE::ToolsetRegistry::Internal::ToolsetJson
{

EPropertyFlags GetCheckFlags(bool UserVisiblePropertiesOnly)
{
	EPropertyFlags CheckFlags = CPF_None;
	if (UserVisiblePropertiesOnly)
	{
		CheckFlags = CPF_BlueprintVisible | CPF_BlueprintAssignable;
#if WITH_EDITOR
		if (GEditor)
		{
			CheckFlags |= CPF_Edit;
		}
#endif
	}
	return CheckFlags;
}

// This method generates customizes the default JSON schema generation logic in a way that is easier for an
// LLM to use reliably. The primary motivation for this method is converting UObject* and UClass* from
// "string" types to a distinct reference type.
bool CustomJsonSchema(
	const FProperty* Property, const FString& ParameterDefaultString, const TSharedRef<FJsonObject>& OutputSchema)
{
	RequiredModules::EnsureLoaded();

	if (UClass* Class = UAsyncFunctionResult::MatchesProperty(Property))
	{
		FJsonObject::Duplicate(UAsyncFunctionResult::GetValueJsonSchema(Class), OutputSchema);
		return true;
	}

	if (UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get())
	{
		auto Converter = Registry->GetConverterForProperty(Property);
		if (Converter)
		{
			if (ParameterDefaultString.IsEmpty())
			{
				TSharedPtr<FJsonObject> PropertyJson = Converter->PropertyToJsonSchema(Property);
				FJsonObject::Duplicate(PropertyJson, OutputSchema);
			}
			else
			{
				// Leave "default" unset if the converter has no valid default to give.
				if (const TSharedPtr<FJsonValue> Default = Converter->PropertyToDefault(Property, ParameterDefaultString);
					Default.IsValid())
				{
					OutputSchema->SetField(TEXT("default"), Default);
				}
			}
			return true;
		}
	}

	return false;
}

// The values the converters rejected during one import. A rejection does not stop the import, so
// the caller learns about every rejected value before any other failure stops it; Finish then
// fails the import.
struct FConverterRejections
{
	TArray<FText> Reasons;

	// Fails an import that had any rejection: returns false, and OutFailReason lists every
	// rejection's reason, ahead of any other failure's.
	bool Finish(bool bImported, FText* OutFailReason) const
	{
		if (Reasons.IsEmpty())
		{
			return bImported;
		}
		if (OutFailReason)
		{
			TArray<FText> AllReasons = Reasons;
			if (!bImported && !OutFailReason->IsEmpty())
			{
				AllReasons.Add(*OutFailReason);
			}
			*OutFailReason = FText::Join(FText::AsCultureInvariant(TEXT("\n")), AllReasons);
		}
		return false;
	}
};

// Customizes the default JSON data import logic to match the custom schema and data export
// logic in this file, by running the registered converter for Property, if any. Returns false
// for a value the converter does not handle, so the default import runs for it. A rejection
// returns true, so the default import does not run (for an instanced object property it would
// quietly create a default instance), and is recorded in OutRejections, which fails the import
// once it has run. bRaiseRejections raises a rejection's reason as a script error as well, for
// callers that do not ask for the failure reason.
bool CustomImport(
	const TSharedPtr<FJsonValue>& JsonValue, FProperty* Property, void* Value,
	UObject* Outer, EJsonObjectImportFlags ImportFlags, bool bRaiseRejections,
	TArray<FJsonImportDiagnostic>* OutDiagnostics, FConverterRejections& OutRejections)
{
	ensureAlways(JsonValue.IsValid());
	RequiredModules::EnsureLoaded();

	if (UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get())
	{
		auto Converter = Registry->GetConverterForProperty(Property);
		if (Converter)
		{
			TArray<FJsonImportDiagnostic> ConverterDiagnostics;
			FToolsetJsonImportContext Context;
			Context.Outer = Outer;
			Context.OutDiagnostics = &ConverterDiagnostics;
			Context.ImportFlags = ImportFlags;
			const FToolsetJsonImportResult ImportResult = Converter->JsonDataToProperty(JsonValue, Property, Value, Context);
			if (OutDiagnostics)
			{
				for (FJsonImportDiagnostic& Diagnostic : ConverterDiagnostics)
				{
					// Converters don't receive the engine's path breadcrumb, so the segments between
					// the property prefix and this relative path may be elided; mark that honestly.
					Diagnostic.Path = Diagnostic.Path.IsEmpty()
						? FString(TEXT("(...)"))
						: FString(TEXT("(...).")) + Diagnostic.Path;
					OutDiagnostics->Add(MoveTemp(Diagnostic));
				}
			}

			switch (ImportResult.Outcome)
			{
			case EToolsetJsonImportOutcome::Imported:
				return true;
			case EToolsetJsonImportOutcome::Rejected:
				// An empty reason means the converter raised its own script error.
				if (ImportResult.Reason.IsEmpty())
				{
					OutRejections.Reasons.Add(FText::AsCultureInvariant(FString::Printf(
						TEXT("Unable to import the JSON value into property %s"), *Property->GetAuthoredName())));
				}
				else
				{
					if (bRaiseRejections)
					{
						UE::ToolsetRegistry::RaiseScriptError(ImportResult.Reason);
					}
					OutRejections.Reasons.Add(FText::AsCultureInvariant(ImportResult.Reason));
				}
				return true;
			case EToolsetJsonImportOutcome::Unhandled:
				return false;
			}
		}
	}
	return false;
}

// The import callback shared by JsonDataToProperty and JsonDataToStruct; it records rejections in
// OutRejections, which must outlive the import.
FJsonObjectConverter::CustomImportCallback MakeImportCallback(
	UObject* Outer, EJsonObjectImportFlags ImportFlags, bool bRaiseRejections,
	TArray<FJsonImportDiagnostic>* OutDiagnostics, FConverterRejections& OutRejections)
{
	FJsonObjectConverter::CustomImportCallback ImportCallback;
	// TODO: this will always pass our Outer as the Outer for the CustomImport, even when technically
	// this should switch to an instanced subobject when recursing inside objects.
	// This would require updating the actual FJsonObjectConverter::CustomImportCallback to have the
	// current Outer as a parameter, which it could populate as it recurses.
	ImportCallback.BindLambda(
		[Outer, ImportFlags, bRaiseRejections, OutDiagnostics, &OutRejections](
			const TSharedPtr<FJsonValue>& JsonValue, FProperty* Property, void* Value)
		{
			return CustomImport(JsonValue, Property, Value, Outer, ImportFlags, bRaiseRejections, OutDiagnostics, OutRejections);
		});
	return ImportCallback;
}

// This method customizes the default JSON data export behavior to align with the
// custom schema generated by CustomJsonSchema().
TSharedPtr<FJsonValue> CustomExport(FProperty* Property, const void* Value)
{
	RequiredModules::EnsureLoaded();

	if (auto Result = PropertyValueAsObject<UAsyncFunctionResult>(Property, Value);
		Result.IsSet())
	{
		return *Result ? (*Result)->GetValueAsJson() : nullptr;
	}

	if (UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get())
	{
		auto Converter = Registry->GetConverterForProperty(Property);
		if (Converter)
		{
			return Converter->PropertyToJsonData(Property, Value);
		}
	}
	
	return nullptr;
}

bool HasCustomImporter(TNotNull<const FProperty*> Property)
{
	RequiredModules::EnsureLoaded();
	UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
	return Registry != nullptr &&
		Registry->GetConverterForProperty(Property) != nullptr;
}

TSharedPtr<FJsonObject> PropertyToJsonSchema(TNotNull<const FProperty*> Property)
{
	RequiredModules::EnsureLoaded();
	FJsonSchemaPropertyFilter::CustomCallback CustomCallback;
	CustomCallback.BindStatic(CustomJsonSchema);
	FJsonSchemaPropertyFilter PropertyFilter;
	PropertyFilter.CustomCb = &CustomCallback;
	PropertyFilter.ImportFlags = EJsonObjectImportFlags::StrictForImmutableStructs;
	return FJsonSchemaGenerator::FPropertyToJsonSchemaObject(Property, PropertyFilter);
}

TSharedPtr<FJsonValue> PropertyToJsonData(
	TNotNull<FProperty*> Property, TNotNull<const void*> Value, const TSharedPtr<FJsonObject>& Schema)
{
	RequiredModules::EnsureLoaded();
	FJsonObjectConverter::CustomExportCallback CustomExportCallback;
	CustomExportCallback.BindStatic(CustomExport);
	// Skip only deprecated properties, as the schema does. With no skip flags, FJsonObjectConverter
	// also skips transient ones, which the schema declares and import accepts.
	const EPropertyFlags SkipFlags = CPF_Deprecated;
	return RestoreSchemaKeyCase(
		FJsonObjectConverter::UPropertyToJsonValue(Property, Value, CPF_None, SkipFlags, &CustomExportCallback), Schema);
}

bool JsonDataToProperty(
	const TSharedPtr<FJsonValue>& JsonValue, TNotNull<FProperty*> Property, TNotNull<void*> OutValue,
	UObject* Outer, TArray<FJsonImportDiagnostic>* OutDiagnostics, EJsonObjectImportFlags ImportFlags, FText* OutFailReason)
{
	RequiredModules::EnsureLoaded();
	// FJsonObjectConverter logs a generic "Unable to import" error on LogJson when any property
	// fails to convert. The caller gets the specific reason, through OutFailReason or a script
	// error, so the generic log noise just clutters output.
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogJson, ELogVerbosity::Fatal);
	FConverterRejections Rejections;
	const FJsonObjectConverter::CustomImportCallback ImportCallback =
		MakeImportCallback(Outer, ImportFlags, OutFailReason == nullptr, OutDiagnostics, Rejections);
	const bool bImported = FJsonObjectConverter::JsonValueToUProperty(
		JsonValue, Property, OutValue, 0, 0, false, OutFailReason, &ImportCallback, OutDiagnostics, ImportFlags);
	return Rejections.Finish(bImported, OutFailReason);
}

TSharedPtr<FJsonObject> StructToJsonSchema(
	TNotNull<const UStruct*> StructDefinition, bool UserVisiblePropertiesOnly,
	const TSet<FString>& InSkipAuthoredNames)
{
	RequiredModules::EnsureLoaded();
	FJsonSchemaPropertyFilter::CustomCallback CustomCallback;
	CustomCallback.BindStatic(CustomJsonSchema);
	FJsonSchemaPropertyFilter PropertyFilter;
	PropertyFilter.CustomCb = &CustomCallback;
	PropertyFilter.ImportFlags = EJsonObjectImportFlags::StrictForImmutableStructs;
	PropertyFilter.CheckFlags = GetCheckFlags(UserVisiblePropertiesOnly);
	PropertyFilter.SkipFlags = CPF_Deprecated;
	PropertyFilter.SkipPropertyMemberPaths = InSkipAuthoredNames;
	return FJsonSchemaGenerator::UStructToJsonSchemaObject(StructDefinition, PropertyFilter);
}

TSharedPtr<FJsonObject> StructToJsonData(
	TNotNull<const UStruct*> StructDefinition, TNotNull<const void*> Struct, bool UserVisiblePropertiesOnly)
{
	RequiredModules::EnsureLoaded();
	FJsonObjectConverter::CustomExportCallback CustomExportCallback;
	CustomExportCallback.BindStatic(CustomExport);
	TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
	EPropertyFlags CheckFlags = GetCheckFlags(UserVisiblePropertiesOnly);
	EPropertyFlags SkipFlags = CPF_Deprecated;
	if (FJsonObjectConverter::UStructToJsonObject(
		StructDefinition, Struct, JsonObject.ToSharedRef(), CheckFlags, SkipFlags, &CustomExportCallback))
	{
		return JsonObject;
	}
	return nullptr;
}

bool JsonDataToStruct(
	const TSharedRef<FJsonObject>& JsonObject, TNotNull<const UStruct*> StructDefinition, TNotNull<void*> OutStruct,
	TArray<FJsonImportDiagnostic>* OutDiagnostics, UObject* Outer, EJsonObjectImportFlags ImportFlags, FText* OutFailReason)
{
	RequiredModules::EnsureLoaded();
	// See note in JsonDataToProperty.
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogJson, ELogVerbosity::Fatal);
	FConverterRejections Rejections;
	const FJsonObjectConverter::CustomImportCallback ImportCallback =
		MakeImportCallback(Outer, ImportFlags, OutFailReason == nullptr, OutDiagnostics, Rejections);
	const bool bImported = FJsonObjectConverter::JsonObjectToUStruct(
		JsonObject, StructDefinition, OutStruct, 0, 0, false, OutFailReason, &ImportCallback, OutDiagnostics, ImportFlags);
	return Rejections.Finish(bImported, OutFailReason);
}

}  // namespace UE::ToolsetRegistry::Internal::ToolsetJson
