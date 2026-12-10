// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ManifestBaker.h"

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Algo/Sort.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"
#include "UObject/Class.h"
#include "UObject/FieldIterator.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetRegistry/FunctionLibraryToolset.h"
#include "ToolsetRegistry/JsonSchema.h"
#include "ToolsetRegistry/Module.h"
#include "ToolsetRegistry/ToolAccessMode.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "ToolsetRegistry/ToolsetJson.h"
#include "ToolsetRegistry/ToolsetJsonSchema.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

#if WITH_METADATA
namespace UE::ToolsetRegistry
{
namespace
{
	// StructToJsonSchema names the tool "<ClassName>.<FunctionName>", which is one segment short of
	// the registry key. Requalify it with the toolset name so agent-facing names match that key.
	void QualifyToolName(FJsonObject& SchemaObject, const UFunction* Function)
	{
		const FString QualifiedToolsetName =
			FFunctionLibraryToolset::GetToolsetClassName(Function->GetOwnerClass());

		FString OriginalName;
		int32 LastDot;
		if (!QualifiedToolsetName.IsEmpty() &&
			SchemaObject.TryGetStringField(TEXT("name"), OriginalName) &&
			OriginalName.FindLastChar(TCHAR('.'), LastDot))
		{
			SchemaObject.SetStringField(TEXT("name"),
				QualifiedToolsetName + TEXT(".") + OriginalName.RightChop(LastDot + 1));
		}
	}

	// Adds the required "instance" argument naming the object the tool runs on. It goes first so the
	// agent reads it as the receiver rather than as one more parameter.
	void AddInstanceArgument(FJsonObject& SchemaObject, TNotNull<const UClass*> OwnerClass)
	{
		TSharedPtr<FJsonObject> InputSchema;
		if (const TSharedPtr<FJsonObject>* ExistingInputSchema;
			SchemaObject.TryGetObjectField(TEXT("inputSchema"), ExistingInputSchema))
		{
			InputSchema = *ExistingInputSchema;
		}
		else
		{
			InputSchema = MakeShared<FJsonObject>();
			InputSchema->SetStringField(TEXT("type"), TEXT("object"));
			SchemaObject.SetObjectField(TEXT("inputSchema"), InputSchema);
		}

		const TSharedRef<FJsonObject> InstanceSchema =
			Internal::CreateReferenceJsonSchema(OwnerClass, /*bIsClass=*/false, /*bRefPathRequired=*/true);
		InstanceSchema->SetStringField(TEXT("description"),
			FString::Printf(TEXT("The %s to run this tool on."), *OwnerClass->GetName()));

		const TSharedRef<FJsonObject> Properties = MakeShared<FJsonObject>();
		Properties->SetObjectField(InstanceArgumentName, InstanceSchema);
		if (const TSharedPtr<FJsonObject>* ExistingProperties;
			InputSchema->TryGetObjectField(TEXT("properties"), ExistingProperties))
		{
			for (const auto& Pair : (*ExistingProperties)->Values)
			{
				Properties->SetField(*Pair.Key, Pair.Value);
			}
		}
		InputSchema->SetObjectField(TEXT("properties"), Properties);

		TArray<TSharedPtr<FJsonValue>> Required;
		Required.Add(MakeShared<FJsonValueString>(InstanceArgumentName));
		if (const TArray<TSharedPtr<FJsonValue>>* ExistingRequired;
			InputSchema->TryGetArrayField(TEXT("required"), ExistingRequired))
		{
			Required.Append(*ExistingRequired);
		}
		InputSchema->SetArrayField(TEXT("required"), Required);
	}

	// Match FObjectFunctionToolCall's validation of top-level argument names.
	void CloseInputSchema(FJsonObject& SchemaObject)
	{
		if (const TSharedPtr<FJsonObject>* InputSchema;
			SchemaObject.TryGetObjectField(TEXT("inputSchema"), InputSchema))
		{
			(*InputSchema)->SetBoolField(TEXT("additionalProperties"), false);
		}
	}

	bool IsAnyOf(const FString& Keyword, TConstArrayView<const TCHAR*> Candidates)
	{
		return Candidates.ContainsByPredicate([&Keyword](const TCHAR* Candidate)
		{
			return Keyword.Equals(Candidate, ESearchCase::CaseSensitive);
		});
	}

	// Parameter and return schemas are written on their own, then nested under inputSchema /
	// outputSchema, which moves every location a schema can name or point at ("$ref": "#/...",
	// "$id", "$anchor", "$defs", "definitions"). Tool schemas don't support those: describe values
	// inline. Of the $-keywords, only "$comment" is allowed.
	bool IsUnsupportedSchemaKeyword(const FString& Keyword)
	{
		return Keyword.Equals(TEXT("definitions"), ESearchCase::CaseSensitive)
			|| (Keyword.StartsWith(TEXT("$"), ESearchCase::CaseSensitive)
				&& !Keyword.Equals(TEXT("$comment"), ESearchCase::CaseSensitive));
	}

	// Walks only the positions that hold subschemas, so property names and the values under
	// "default", "enum", "const" or "examples" are never read as keywords. An unsupported keyword is
	// reported once and its value is not walked: the $refs inside a "definitions" block go with it.
	void FindUnsupportedSchemaKeywords(const FJsonObject& Schema, const FString& Path, TArray<FString>& OutPaths)
	{
		static const TCHAR* const SubschemaKeywords[] = {
			TEXT("items"), TEXT("additionalItems"), TEXT("prefixItems"), TEXT("contains"),
			TEXT("additionalProperties"), TEXT("propertyNames"), TEXT("unevaluatedItems"),
			TEXT("unevaluatedProperties"), TEXT("not"), TEXT("if"), TEXT("then"), TEXT("else"),
			TEXT("allOf"), TEXT("anyOf"), TEXT("oneOf"), TEXT("contentSchema")};
		static const TCHAR* const SubschemaMapKeywords[] = {
			TEXT("properties"), TEXT("patternProperties"), TEXT("dependentSchemas"), TEXT("dependencies")};

		for (const auto& Field : Schema.Values)
		{
			const FString Keyword(*Field.Key);
			const FString FieldPath = Path + TEXT(".") + Keyword;
			if (IsUnsupportedSchemaKeyword(Keyword))
			{
				OutPaths.Add(FieldPath);
				continue;
			}
			if (!Field.Value.IsValid())
			{
				continue;
			}

			const TSharedPtr<FJsonObject>* Subschema = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Subschemas = nullptr;
			if (IsAnyOf(Keyword, SubschemaKeywords))
			{
				if (Field.Value->TryGetObject(Subschema))
				{
					FindUnsupportedSchemaKeywords(**Subschema, FieldPath, OutPaths);
				}
				else if (Field.Value->TryGetArray(Subschemas))
				{
					for (int32 Index = 0; Index < Subschemas->Num(); ++Index)
					{
						if ((*Subschemas)[Index].IsValid() && (*Subschemas)[Index]->TryGetObject(Subschema))
						{
							FindUnsupportedSchemaKeywords(**Subschema, FString::Printf(TEXT("%s[%d]"), *FieldPath, Index), OutPaths);
						}
					}
				}
			}
			else if (IsAnyOf(Keyword, SubschemaMapKeywords) && Field.Value->TryGetObject(Subschema))
			{
				for (const auto& Entry : (*Subschema)->Values)
				{
					const TSharedPtr<FJsonObject>* EntrySchema = nullptr;
					if (Entry.Value.IsValid() && Entry.Value->TryGetObject(EntrySchema))
					{
						FindUnsupportedSchemaKeywords(**EntrySchema, FieldPath + TEXT(".") + *Entry.Key, OutPaths);
					}
				}
			}
		}
	}

	void ReportUnsupportedSchemaKeywords(const FJsonObject& SchemaObject, const UFunction* Function)
	{
		for (const TCHAR* SchemaFieldName : {TEXT("inputSchema"), TEXT("outputSchema")})
		{
			const TSharedPtr<FJsonObject>* Schema = nullptr;
			if (!SchemaObject.TryGetObjectField(SchemaFieldName, Schema))
			{
				continue;
			}
			TArray<FString> Paths;
			FindUnsupportedSchemaKeywords(**Schema, SchemaFieldName, Paths);
			for (const FString& Path : Paths)
			{
				UE_LOGF(LogToolsetRegistry, Error,
					"UFunction '%ls': its tool schema uses %ls. Tool schemas don't support $ref, $id, $anchor, $defs, definitions or other $-keywords, because parameter and return schemas are nested into inputSchema / outputSchema; describe the value inline.",
					*Function->GetPathName(), *Path);
			}
		}
	}

	// Populates the per-tool entry, schema included.
	void BakePerToolEntry(UFunction* Function, FToolsetToolManifestEntry& OutEntry)
	{
		static const FName WorldContextKey(TEXT("WorldContext"));

		const TSharedPtr<FJsonObject> SchemaObject =
			Internal::ToolsetJson::StructToJsonSchema(Function);

		// Access mode (annotations.accessMode) is emitted into the schema so hosts can gate
		// dispatch, and mirrored onto the entry as a typed field. Defaults to Execute.
		OutEntry.AccessMode = GetFunctionAccessMode(Function);
		OutEntry.bTakesInstanceArgument = TakesInstanceArgument(Function);
		if (SchemaObject)
		{
			const TSharedPtr<FJsonObject> Annotations = MakeShared<FJsonObject>();
			Annotations->SetStringField(
				TEXT("accessMode"), ToAccessModeString(OutEntry.AccessMode));
			SchemaObject->SetObjectField(TEXT("annotations"), Annotations);
			QualifyToolName(*SchemaObject, Function);
			if (OutEntry.bTakesInstanceArgument)
			{
				AddInstanceArgument(*SchemaObject, Function->GetOwnerClass());
			}
			CloseInputSchema(*SchemaObject);
			ReportUnsupportedSchemaKeywords(*SchemaObject, Function);

			OutEntry.JsonSchema.Set(FToolsetJsonSchema(SchemaObject.ToSharedRef()));
		}

		// FName("") doesn't canonicalize to NAME_None in all paths, so an empty value
		// would bypass the consumer's IsNone() fallback in MaybeSetWorldContextProperty.
		// Skip it.
		const FString WorldContextValue = Function->GetMetaData(WorldContextKey);
		if (!WorldContextValue.IsEmpty())
		{
			OutEntry.WorldContextParamName = FName(*WorldContextValue);
		}

		for (TFieldIterator<FProperty> PropIt(Function); PropIt; ++PropIt)
		{
			FProperty* Param = *PropIt;
			if (!Param->HasAnyPropertyFlags(CPF_Parm) ||
				Param->HasAnyPropertyFlags(CPF_ReturnParm))
			{
				continue;
			}
			const FString DefaultKey =
				FString::Printf(TEXT("CPP_Default_%s"), *Param->GetName());
			if (!Function->HasMetaData(*DefaultKey))
			{
				continue;
			}
			const FString Default = Function->GetMetaData(*DefaultKey);
			if (Default.IsEmpty() ||
				Default.Equals(TEXT("None"), ESearchCase::IgnoreCase) ||
				Default.Equals(TEXT("null"), ESearchCase::IgnoreCase))
			{
				OutEntry.NullableParams.Add(Param->GetFName());
			}
		}
	}
}

FToolsetToolManifestEntry BakeEntryForToolFunction(UFunction* Function)
{
	check(Function);

	FToolsetToolManifestEntry Entry;
	BakePerToolEntry(Function, Entry);
	return Entry;
}

FToolsetManifestEntry BakeEntryForToolsetClass(UClass* Class)
{
	check(Class);

	FToolsetManifestEntry Entry;
	Entry.ToolsetClass = FSoftClassPath(Class);
	Entry.Description = Class->GetToolTipText().ToString();

	const FString ToolsetName = FFunctionLibraryToolset::GetToolsetClassName(Class);

	struct FPerToolBake
	{
		FName FunctionName;
		FToolsetToolManifestEntry ToolEntry;
	};
	TArray<FPerToolBake> PerToolBakes;

	// Inherited tools belong to their declaring toolset, not this registry namespace.
	for (TFieldIterator<UFunction> FuncIt(Class, EFieldIterationFlags::None); FuncIt; ++FuncIt)
	{
		UFunction* Function = *FuncIt;
		// Native providers also contain scripting functions that are not tools.
		if (!IsFunctionMarkedAsTool(Function))
		{
			continue;
		}
		const TValueOrError<bool, FString> IsCallable =
			IsFunctionAICallable(Function);
		if (IsCallable.HasError())
		{
			UE_LOGF(LogToolsetRegistry, Error,
				"UFunction '%ls' %ls and will not be added as a Tool.",
				*Function->GetPathName(), *IsCallable.GetError());
			continue;
		}
		if (!IsCallable.GetValue())
		{
			continue;
		}

		FPerToolBake Bake;
		Bake.FunctionName = Function->GetFName();
		BakePerToolEntry(Function, Bake.ToolEntry);
		Bake.ToolEntry.bRuntimeCallable = IsFunctionAIRuntimeCallable(Function);
		PerToolBakes.Add(MoveTemp(Bake));
	}

	if (PerToolBakes.IsEmpty())
	{
		return Entry;
	}

	TSharedPtr<FJsonObject> ToolsetSchema = MakeShared<FJsonObject>();
	ToolsetSchema->SetStringField(TEXT("name"), ToolsetName);
	if (const IToolsetProvider* CDO =
			Cast<IToolsetProvider>(Class->GetDefaultObject()))
	{
		ToolsetSchema->SetStringField(TEXT("version"), CDO->GetToolsetVersion());
	}
	ToolsetSchema->SetStringField(TEXT("description"), Entry.Description);

	TArray<TSharedPtr<FJsonValue>> ToolsArray;
	for (FPerToolBake& Bake : PerToolBakes)
	{
		// The catalog carries each tool's own schema object, so the two stay in step.
		if (const TSharedPtr<FJsonObject> ToolSchema = Bake.ToolEntry.JsonSchema.Get().GetJsonObject())
		{
			ToolsArray.Add(MakeShared<FJsonValueObject>(ToolSchema));
		}
		Entry.Tools.Add(Bake.FunctionName, MoveTemp(Bake.ToolEntry));
	}
	ToolsetSchema->SetArrayField(TEXT("tools"), ToolsArray);
	Entry.JsonSchema.Set(FToolsetJsonSchema(ToolsetSchema.ToSharedRef()));

	return Entry;
}

TArray<UClass*> CollectToolsetClassesForModule(FName ModuleName)
{
	TArray<UClass*> ToolsetClasses;

	if (!UToolsetRegistry::IsAvailable())
	{
		return ToolsetClasses;
	}

	// Python-generated classes live outside /Script/ and are not collected: Python toolsets
	// cannot register in a cooked build.
	const FString ScriptPackageName = FString::Printf(TEXT("/Script/%s"), *ModuleName.ToString());

	struct FNamedClass
	{
		FString Name;
		UClass* Class = nullptr;
	};
	TArray<FNamedClass> NamedClasses;
	for (TObjectIterator<UClass> ClassIt; ClassIt; ++ClassIt)
	{
		UClass* Class = *ClassIt;
		if (!Class->ImplementsInterface(UToolsetProvider::StaticClass()) ||
			Class->HasAnyClassFlags(CLASS_Abstract))
		{
			continue;
		}
		if (Class->GetOutermost()->GetName() != ScriptPackageName)
		{
			continue;
		}
		if (!UToolsetRegistry::IsToolsetClassRegistered(Class))
		{
			continue;
		}
		NamedClasses.Add({ FFunctionLibraryToolset::GetToolsetClassName(Class), Class });
	}

	// Object iteration order follows each process's object table.
	Algo::Sort(NamedClasses, [](const FNamedClass& InLHS, const FNamedClass& InRHS)
	{
		return FCString::Strcmp(*InLHS.Name, *InRHS.Name) < 0;
	});

	ToolsetClasses.Reserve(NamedClasses.Num());
	for (const FNamedClass& NamedClass : NamedClasses)
	{
		ToolsetClasses.Add(NamedClass.Class);
	}
	return ToolsetClasses;
}
}
#endif // WITH_METADATA
