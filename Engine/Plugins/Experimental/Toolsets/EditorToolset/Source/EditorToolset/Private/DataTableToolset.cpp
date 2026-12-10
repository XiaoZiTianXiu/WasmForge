// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataTableToolset.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/DataTable.h"
#include "Factories/CSVImportFactory.h"
#include "Factories/DataTableFactory.h"
#include "Kismet/DataTableFunctionLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "StructUtils/UserDefinedStruct.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/ToolsetLibrary.h"
#include "UObject/Package.h"

namespace
{
	constexpr const TCHAR* GNameColumn = TEXT("Name");

	// Reads SourceFile into a throwaway table as the import would, and returns the reader's
	// problems if it yields no rows, or empty if the file is usable. The import empties an
	// existing table before reading the file, so an unreadable file would leave it empty (and a
	// new table would be created empty). Returns empty for a missing or non-.csv file, leaving
	// those errors to the import.
	FString FindUnreadableCsvProblems(const FString& SourceFile, UScriptStruct* Schema, UDataTable* Existing)
	{
		FString Csv;
		if (!FPaths::GetExtension(SourceFile).Equals(TEXT("csv"), ESearchCase::IgnoreCase)
			|| !FFileHelper::LoadFileToString(Csv, *SourceFile))
		{
			return FString();
		}

		UDataTable* Probe = NewObject<UDataTable>(GetTransientPackage());
		if (Existing)
		{
			Probe->CopyImportOptions(Existing);
		}
		Probe->RowStruct = Schema;
		const TArray<FString> Problems = Probe->CreateTableFromCSVString(Csv);
		if (Problems.IsEmpty() || Probe->GetRowMap().Num() > 0)
		{
			return FString();
		}
		return FString::Join(Problems, TEXT(" "));
	}
}

TArray<FSoftObjectPath> UDataTableToolset::SearchRowStructs(const FString& StructName)
{
	TArray<FSoftObjectPath> Matches;
	for (UScriptStruct* Struct : UToolsetLibrary::GetDerivedStructs(FTableRowBase::StaticStruct()))
	{
		if (Struct && Struct->GetName().MatchesWildcard(StructName))
		{
			Matches.Add(FSoftObjectPath(Struct));
		}
	}

	// search_sub_classes matches native UserDefinedStruct subclasses too, mirroring the
	// engine's own IsA<UUserDefinedStruct>() check. This finds struct assets by path without
	// loading them, unlike GetDerivedStructs (which only sees already-loaded structs).
	FAssetRegistryModule& AssetRegistryModule =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	TArray<FAssetData> UserStructAssets;
	AssetRegistryModule.Get().GetAssetsByClass(
		UUserDefinedStruct::StaticClass()->GetClassPathName(), UserStructAssets, /*bSearchSubClasses=*/true);
	for (const FAssetData& AssetData : UserStructAssets)
	{
		if (AssetData.AssetName.ToString().MatchesWildcard(StructName))
		{
			Matches.Add(FSoftObjectPath(
				FString::Printf(TEXT("%s.%s"), *AssetData.PackageName.ToString(), *AssetData.AssetName.ToString())));
		}
	}
	return Matches;
}

UAsyncImportResult* UDataTableToolset::ImportFile(
	const FString& FolderPath, const FString& AssetName, const FString& SourceFile, UScriptStruct* Schema,
	bool bReplaceExisting, bool bSave)
{
	using namespace UE::AsyncFunctionResult;

	// An automated import uses Schema even when replacing, so a different schema would silently
	// change the struct under everything that references the table.
	UDataTable* Existing = nullptr;
	if (bReplaceExisting)
	{
		const FString AssetPath = UToolsetLibrary::ResolveAssetPath(FolderPath) / AssetName;
		Existing = Cast<UDataTable>(
			UE::ToolsetRegistry::LoadAssetIfVisible(FSoftObjectPath(AssetPath + TEXT(".") + AssetName)));
		if (Existing && Existing->RowStruct != Schema)
		{
			return MakeErrorResult<UAsyncImportResult>(FString::Printf(
				TEXT("Cannot replace %s at %s: it uses schema %s, not %s. Pass the existing schema, or import under a new name."),
				*AssetName, *FolderPath, *GetNameSafe(Existing->RowStruct), *GetNameSafe(Schema)));
		}
	}

	const FString Problems = FindUnreadableCsvProblems(SourceFile, Schema, Existing);
	if (!Problems.IsEmpty())
	{
		return MakeErrorResult<UAsyncImportResult>(FString::Printf(
			TEXT("Cannot import %s as a DataTable: %s"), *SourceFile, *Problems));
	}

	UCSVImportFactory* Factory = NewObject<UCSVImportFactory>();
	Factory->AutomatedImportSettings.ImportType = ECSVImportType::ECSV_DataTable;
	Factory->AutomatedImportSettings.ImportRowStruct = Schema;
	return UE::ToolsetRegistry::ImportAsset(FolderPath, AssetName, SourceFile, Factory, /*Options=*/nullptr,
		bReplaceExisting, bSave, UDataTable::StaticClass());
}

UDataTable* UDataTableToolset::Create(
	const FString& FolderPath, const FString& AssetName, UScriptStruct* Schema)
{
	UDataTableFactory* Factory = NewObject<UDataTableFactory>();
	Factory->Struct = Schema;
	return Cast<UDataTable>(
		UE::ToolsetRegistry::CreateAsset(FolderPath, AssetName, UDataTable::StaticClass(), Factory));
}

FString UDataTableToolset::GetSchema(UDataTable* DataTable)
{
	if (!DataTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("DataTable must not be null."));
		return FString();
	}
	// DataTable row structs expose all fields as columns regardless of Blueprint visibility, so
	// pass false to include properties that may lack CPF_BlueprintVisible.
	return UToolsetLibrary::ListStructProperties(DataTable->GetRowStruct(), false);
}

TArray<FString> UDataTableToolset::ListRows(UDataTable* DataTable)
{
	if (!DataTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("DataTable must not be null."));
		return {};
	}
	TArray<FString> Result;
	Result.Reserve(DataTable->GetRowMap().Num());
	for (const FName& RowName : DataTable->GetRowNames())
	{
		Result.Add(RowName.ToString());
	}
	return Result;
}

void UDataTableToolset::AddRows(UDataTable* DataTable, const TArray<FString>& RowNames)
{
	if (!DataTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("DataTable must not be null."));
		return;
	}
	if (!RequireNoDuplicateNames(RowNames, TEXT("add")) || !RequireRowsDontExist(DataTable, RowNames))
	{
		return;
	}
	TArray<TSharedPtr<FJsonValue>> Rows;
	if (!ReadTable(DataTable, Rows))
	{
		return;
	}
	for (const FString& RowName : RowNames)
	{
		const TSharedRef<FJsonObject> NewRow = MakeShared<FJsonObject>();
		NewRow->SetStringField(GNameColumn, RowName);
		Rows.Add(MakeShared<FJsonValueObject>(NewRow));
	}
	if (!WriteTable(DataTable, Rows))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error adding rows to data table."));
	}
}

void UDataTableToolset::RemoveRows(UDataTable* DataTable, const TArray<FString>& RowNames)
{
	if (!DataTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("DataTable must not be null."));
		return;
	}
	if (!RequireNoDuplicateNames(RowNames, TEXT("remove")) || !RequireRowsExist(DataTable, RowNames))
	{
		return;
	}
	for (const FString& RowName : RowNames)
	{
		const FName RowFName(*RowName);
		UDataTableFunctionLibrary::RemoveDataTableRow(DataTable, RowFName);
		if (UDataTableFunctionLibrary::DoesDataTableRowExist(DataTable, RowFName))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Error removing row '%s' from data table."), *RowName));
			return;
		}
	}
}

void UDataTableToolset::RenameRows(UDataTable* DataTable, const TMap<FString, FString>& Renames)
{
	if (!DataTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("DataTable must not be null."));
		return;
	}
	TArray<FString> OldNames;
	TArray<FString> NewNames;
	Renames.GetKeys(OldNames);
	Renames.GenerateValueArray(NewNames);
	if (!RequireNoDuplicateNames(NewNames, TEXT("rename to")) || !RequireRowsExist(DataTable, OldNames))
	{
		return;
	}
	TArray<FString> Conflicts;
	for (const FString& NewName : NewNames)
	{
		if (!OldNames.Contains(NewName)
			&& UDataTableFunctionLibrary::DoesDataTableRowExist(DataTable, FName(*NewName)))
		{
			Conflicts.AddUnique(NewName);
		}
	}
	if (!Conflicts.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("New row names already exist in the data table: %s."),
			*FString::Join(Conflicts, TEXT(", "))));
		return;
	}

	TArray<TSharedPtr<FJsonValue>> Rows;
	if (!ReadTable(DataTable, Rows))
	{
		return;
	}
	for (const TSharedPtr<FJsonValue>& RowValue : Rows)
	{
		const TSharedPtr<FJsonObject> RowObject = RowValue->AsObject();
		FString OldName;
		if (RowObject.IsValid() && RowObject->TryGetStringField(GNameColumn, OldName))
		{
			if (const FString* NewName = Renames.Find(OldName))
			{
				// An explicit empty-string target name means "no rename," not "rename to
				// empty string."
				if (!NewName->IsEmpty())
				{
					RowObject->SetStringField(GNameColumn, *NewName);
				}
			}
		}
	}
	if (!WriteTable(DataTable, Rows))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error renaming rows in data table."));
	}
}

FString UDataTableToolset::GetRows(UDataTable* DataTable, const TArray<FString>& RowNames)
{
	if (!DataTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("DataTable must not be null."));
		return FString();
	}
	if (!RequireRowsExist(DataTable, RowNames))
	{
		return FString();
	}
	// Build a case-insensitive map from lowercased key to schema-canonical key so the returned
	// keys always match what GetSchema reports. Deprecated columns are excluded from the schema
	// and are omitted from the result to keep the two consistent.
	const TMap<FString, FString> LowerToSchema = GetSchemaLowerToKey(DataTable);
	const TSet<FString> Requested(RowNames);

	TArray<TSharedPtr<FJsonValue>> Rows;
	if (!ReadTable(DataTable, Rows))
	{
		return FString();
	}

	const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	for (const TSharedPtr<FJsonValue>& RowValue : Rows)
	{
		const TSharedPtr<FJsonObject> RowObject = RowValue->AsObject();
		FString Name;
		if (!RowObject.IsValid() || !RowObject->TryGetStringField(GNameColumn, Name) || !Requested.Contains(Name))
		{
			continue;
		}
		const TSharedRef<FJsonObject> RowResult = MakeShared<FJsonObject>();
		for (const TPair<FString, TSharedPtr<FJsonValue>> Pair : RowObject->Values)
		{
			if (Pair.Key == GNameColumn)
			{
				continue;
			}
			if (const FString* SchemaKey = LowerToSchema.Find(Pair.Key.ToLower()))
			{
				RowResult->SetField(*SchemaKey, Pair.Value);
			}
		}
		Result->SetObjectField(Name, RowResult);
	}

	FString OutJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutJson);
	FJsonSerializer::Serialize(
		TSharedPtr<FJsonValue>(MakeShared<FJsonValueObject>(Result)), FString(), Writer);
	return OutJson;
}

void UDataTableToolset::SetRows(UDataTable* DataTable, const FString& Values)
{
	if (!DataTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("DataTable must not be null."));
		return;
	}

	TSharedPtr<FJsonObject> RowsData;
	{
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Values);
		if (!FJsonSerializer::Deserialize(Reader, RowsData) || !RowsData.IsValid())
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("values must be a JSON object."));
			return;
		}
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>> Pair : RowsData->Values)
	{
		if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::Object)
		{
			UKismetSystemLibrary::RaiseScriptError(
				FString::Printf(TEXT("Values for row '%s' must be a JSON object."), *Pair.Key));
			return;
		}
	}

	TArray<FString> RequestedNames;
	for (const auto& Pair : RowsData->Values)
	{
		RequestedNames.Add(FString(Pair.Key.ToView()));
	}
	if (!RequireRowsExist(DataTable, RequestedNames))
	{
		return;
	}

	// Validate user-supplied keys against the schema. Deprecated columns are excluded from the
	// schema and cannot be set. Case-insensitive to match GetSchema behaviour.
	const TMap<FString, FString> ValidLower = GetSchemaLowerToKey(DataTable);
	for (const TPair<FString, TSharedPtr<FJsonValue>> Pair : RowsData->Values)
	{
		TArray<FString> Invalid;
		for (const TPair<FString, TSharedPtr<FJsonValue>> KeyValue : Pair.Value->AsObject()->Values)
		{
			if (!ValidLower.Contains(KeyValue.Key.ToLower()))
			{
				Invalid.Add(KeyValue.Key);
			}
		}
		if (!Invalid.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Properties not found in schema: %s"), *FString::Join(Invalid, TEXT(", "))));
			return;
		}
	}

	TArray<TSharedPtr<FJsonValue>> Rows;
	if (!ReadTable(DataTable, Rows))
	{
		return;
	}

	// Case-insensitive lookup from schema key to the export-format key actually present in the
	// row, since the export and GetSchema may differ in casing for the same property.
	TMap<FString, FString> SchemaLowerToExport;
	for (const TSharedPtr<FJsonValue>& RowValue : Rows)
	{
		const TSharedPtr<FJsonObject> RowObject = RowValue->AsObject();
		if (!RowObject.IsValid())
		{
			continue;
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>> Pair : RowObject->Values)
		{
			if (Pair.Key == GNameColumn)
			{
				continue;
			}
			const FString Lower = Pair.Key.ToLower();
			if (ValidLower.Contains(Lower))
			{
				SchemaLowerToExport.Add(Lower, Pair.Key);
			}
		}
	}

	for (const TSharedPtr<FJsonValue>& RowValue : Rows)
	{
		const TSharedPtr<FJsonObject> RowObject = RowValue->AsObject();
		FString RowName;
		if (!RowObject.IsValid() || !RowObject->TryGetStringField(GNameColumn, RowName))
		{
			continue;
		}
		const TSharedPtr<FJsonValue>* RowValuesPtr = RowsData->Values.Find(UE::FSharedString(RowName));
		if (!RowValuesPtr)
		{
			continue;
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>> Pair : (*RowValuesPtr)->AsObject()->Values)
		{
			const FString* ExportKey = SchemaLowerToExport.Find(Pair.Key.ToLower());
			if (!ExportKey)
			{
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(
					TEXT("Property '%s' is in the schema but not present in the table export and "
						 "cannot be set."), *Pair.Key));
				return;
			}
			RowObject->SetField(*ExportKey, Pair.Value);
		}
	}

	if (!WriteTable(DataTable, Rows))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error writing rows to data table."));
	}
}

FString UDataTableToolset::Diff(const FString& OldAssetPath, const FString& NewAssetPath)
{
	return UE::ToolsetRegistry::DiffAssets<UDataTable>(
		OldAssetPath, NewAssetPath, &UDataTableToolset::Canonicalize);
}

bool UDataTableToolset::RequireNoDuplicateNames(const TArray<FString>& RowNames, const FString& Action)
{
	TSet<FString> Seen;
	TArray<FString> Duplicates;
	for (const FString& Name : RowNames)
	{
		bool bAlreadyInSet = false;
		Seen.Add(Name, &bAlreadyInSet);
		if (bAlreadyInSet)
		{
			Duplicates.AddUnique(Name);
		}
	}
	if (Duplicates.IsEmpty())
	{
		return true;
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("Cannot %s rows with the same name: %s."), *Action, *FString::Join(Duplicates, TEXT(", "))));
	return false;
}

bool UDataTableToolset::RequireRowsExist(UDataTable* DataTable, const TArray<FString>& RowNames)
{
	TArray<FString> Missing;
	for (const FString& Name : RowNames)
	{
		if (!UDataTableFunctionLibrary::DoesDataTableRowExist(DataTable, FName(*Name)))
		{
			Missing.Add(Name);
		}
	}
	if (Missing.IsEmpty())
	{
		return true;
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("Rows do not exist in the data table: %s."), *FString::Join(Missing, TEXT(", "))));
	return false;
}

bool UDataTableToolset::RequireRowsDontExist(UDataTable* DataTable, const TArray<FString>& RowNames)
{
	TArray<FString> Existing;
	for (const FString& Name : RowNames)
	{
		if (UDataTableFunctionLibrary::DoesDataTableRowExist(DataTable, FName(*Name)))
		{
			Existing.Add(Name);
		}
	}
	if (Existing.IsEmpty())
	{
		return true;
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("Rows already exist in the data table: %s."), *FString::Join(Existing, TEXT(", "))));
	return false;
}

TMap<FString, FString> UDataTableToolset::GetSchemaLowerToKey(UDataTable* DataTable)
{
	TMap<FString, FString> Result;
	const FString SchemaJson = GetSchema(DataTable);
	TSharedPtr<FJsonObject> Schema;
	const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(SchemaJson);
	if (FJsonSerializer::Deserialize(Reader, Schema) && Schema.IsValid())
	{
		for (const auto& Pair : Schema->Values)
		{
			const FString Key(Pair.Key.ToView());
			Result.Add(Key.ToLower(), Key);
		}
	}
	return Result;
}

bool UDataTableToolset::ReadTable(UDataTable* DataTable, TArray<TSharedPtr<FJsonValue>>& OutRows)
{
	FString JsonStr;
	if (!UDataTableFunctionLibrary::ExportDataTableToJSONString(DataTable, JsonStr) || JsonStr.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("%s cannot be read."), *DataTable->GetName()));
		return false;
	}
	const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(JsonStr);
	if (!FJsonSerializer::Deserialize(Reader, OutRows))
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("%s returned an invalid format."), *DataTable->GetName()));
		return false;
	}
	return true;
}

bool UDataTableToolset::WriteTable(UDataTable* DataTable, const TArray<TSharedPtr<FJsonValue>>& Rows)
{
	FString JsonStr;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&JsonStr);
	FJsonSerializer::Serialize(Rows, Writer);
	return UDataTableFunctionLibrary::FillDataTableFromJSONString(
		DataTable, JsonStr, const_cast<UScriptStruct*>(DataTable->GetRowStruct()));
}

TSharedPtr<FJsonValue> UDataTableToolset::Canonicalize(UDataTable* DataTable)
{
	TArray<TSharedPtr<FJsonValue>> RowValues;
	ReadTable(DataTable, RowValues);

	const TSharedRef<FJsonObject> Rows = MakeShared<FJsonObject>();
	for (const TSharedPtr<FJsonValue>& RowValue : RowValues)
	{
		const TSharedPtr<FJsonObject> RowObject = RowValue->AsObject();
		FString Name;
		if (!RowObject.IsValid() || !RowObject->TryGetStringField(GNameColumn, Name))
		{
			continue;
		}
		const TSharedRef<FJsonObject> RowCopy = MakeShared<FJsonObject>();
		for (const TPair<FString, TSharedPtr<FJsonValue>> Pair : RowObject->Values)
		{
			if (Pair.Key != GNameColumn)
			{
				RowCopy->SetField(Pair.Key, Pair.Value);
			}
		}
		Rows->SetObjectField(Name, RowCopy);
	}

	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	const UScriptStruct* Schema = DataTable->GetRowStruct();
	Root->SetStringField(TEXT("schema"), Schema ? Schema->GetName() : FString());
	Root->SetObjectField(TEXT("rows"), Rows);
	return MakeShared<FJsonValueObject>(Root);
}
