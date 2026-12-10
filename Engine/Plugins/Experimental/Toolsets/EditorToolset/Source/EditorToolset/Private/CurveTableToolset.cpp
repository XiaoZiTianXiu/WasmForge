// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CurveTableToolset.h"

#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Curves/SimpleCurve.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/CurveTable.h"
#include "Factories/CSVImportFactory.h"
#include "Factories/CurveTableFactory.h"
#include "Kismet/DataTableFunctionLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "UObject/Package.h"

namespace
{
	// Reads SourceFile into a throwaway table as the import would, and returns the reader's
	// problems if it yields no rows, or empty if the file is usable. The import empties an
	// existing table before reading the file, so an unreadable file would leave it empty (and a
	// new table would be created empty). Returns empty for a missing or non-.csv file, leaving
	// those errors to the import.
	FString FindUnreadableCsvProblems(const FString& SourceFile, ERichCurveInterpMode InterpMode)
	{
		FString Csv;
		if (!FPaths::GetExtension(SourceFile).Equals(TEXT("csv"), ESearchCase::IgnoreCase)
			|| !FFileHelper::LoadFileToString(Csv, *SourceFile))
		{
			return FString();
		}

		UCurveTable* Probe = NewObject<UCurveTable>(GetTransientPackage());
		const TArray<FString> Problems = Probe->CreateTableFromCSVString(Csv, InterpMode);
		if (Problems.IsEmpty() || Probe->GetRowMap().Num() > 0)
		{
			return FString();
		}
		return FString::Join(Problems, TEXT(" "));
	}
}

UAsyncImportResult* UCurveTableToolset::ImportFile(
	const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
	ERichCurveInterpMode InterpMode, bool bReplaceExisting, bool bSave)
{
	using namespace UE::AsyncFunctionResult;

	if (InterpMode != RCIM_Linear && InterpMode != RCIM_Constant)
	{
		return MakeErrorResult<UAsyncImportResult>(TEXT(
			"InterpMode is not supported. Use RCIM_Linear or RCIM_Constant; cubic interpolation "
			"produces a RichCurves table that the rest of CurveTableToolset cannot edit."));
	}

	const FString Problems = FindUnreadableCsvProblems(SourceFile, InterpMode);
	if (!Problems.IsEmpty())
	{
		return MakeErrorResult<UAsyncImportResult>(FString::Printf(
			TEXT("Cannot import %s as a CurveTable: %s"), *SourceFile, *Problems));
	}

	UCSVImportFactory* Factory = NewObject<UCSVImportFactory>();
	Factory->AutomatedImportSettings.ImportType = ECSVImportType::ECSV_CurveTable;
	Factory->AutomatedImportSettings.ImportCurveInterpMode = InterpMode;
	return UE::ToolsetRegistry::ImportAsset(FolderPath, AssetName, SourceFile, Factory, /*Options=*/nullptr,
		bReplaceExisting, bSave, UCurveTable::StaticClass());
}

UCurveTable* UCurveTableToolset::Create(const FString& FolderPath, const FString& AssetName)
{
	UCurveTableFactory* Factory = NewObject<UCurveTableFactory>();
	return Cast<UCurveTable>(
		UE::ToolsetRegistry::CreateAsset(FolderPath, AssetName, UCurveTable::StaticClass(), Factory));
}

TArray<FString> UCurveTableToolset::ListRows(UCurveTable* CurveTable)
{
	if (!CurveTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CurveTable must not be null."));
		return {};
	}
	TArray<FString> RowNames;
	for (const FName& RowName : UDataTableFunctionLibrary::GetCurveTableRowNames(CurveTable))
	{
		RowNames.Add(RowName.ToString());
	}
	return RowNames;
}

void UCurveTableToolset::AddRow(UCurveTable* CurveTable, const FString& RowName, TOptional<float> DefaultValue)
{
	if (!CurveTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CurveTable must not be null."));
		return;
	}
	const FName RowFName(*RowName);
	if (!RequireRowDoesntExist(CurveTable, RowFName) || !RequireSimpleCurveMode(CurveTable))
	{
		return;
	}
	UDataTableFunctionLibrary::AddSimpleCurveToTable(CurveTable, RowFName);
	if (DefaultValue.IsSet())
	{
		UDataTableFunctionLibrary::SetCurveTableRowDefault(CurveTable, RowFName, DefaultValue.GetValue());
	}
	RequireRowExists(CurveTable, RowFName);
}

void UCurveTableToolset::RemoveRow(UCurveTable* CurveTable, const FString& RowName)
{
	if (!CurveTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CurveTable must not be null."));
		return;
	}
	const FName RowFName(*RowName);
	if (!RequireRowExists(CurveTable, RowFName))
	{
		return;
	}
	UDataTableFunctionLibrary::RemoveCurveTableRow(CurveTable, RowFName);
	RequireRowDoesntExist(CurveTable, RowFName);
}

void UCurveTableToolset::RenameRow(
	UCurveTable* CurveTable, const FString& RowName, const FString& NewRowName)
{
	if (!CurveTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CurveTable must not be null."));
		return;
	}
	const FName RowFName(*RowName);
	const FName NewRowFName(*NewRowName);
	if (!RequireRowExists(CurveTable, RowFName) || !RequireRowDoesntExist(CurveTable, NewRowFName))
	{
		return;
	}
	UDataTableFunctionLibrary::RenameCurveTableRow(CurveTable, RowFName, NewRowFName);
	RequireRowDoesntExist(CurveTable, RowFName);
	RequireRowExists(CurveTable, NewRowFName);
}

bool UCurveTableToolset::AddKey(UCurveTable* CurveTable, const FString& RowName, const FSimpleCurveKey& Key)
{
	if (!CurveTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CurveTable must not be null."));
		return false;
	}
	if (!RequireRowExists(CurveTable, FName(*RowName)))
	{
		return false;
	}
	return UDataTableFunctionLibrary::AddCurveTableKey(CurveTable, FName(*RowName), Key.Time, Key.Value);
}

bool UCurveTableToolset::SetKeys(
	UCurveTable* CurveTable, const FString& RowName, const TArray<FSimpleCurveKey>& Keys)
{
	if (!CurveTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CurveTable must not be null."));
		return false;
	}
	const FName RowFName(*RowName);
	if (!RequireRowExists(CurveTable, RowFName) || !RequireSimpleCurveMode(CurveTable))
	{
		return false;
	}
	UDataTableFunctionLibrary::RemoveCurveTableRow(CurveTable, RowFName);
	UDataTableFunctionLibrary::AddSimpleCurveToTable(CurveTable, RowFName);
	for (const FSimpleCurveKey& Key : Keys)
	{
		if (!UDataTableFunctionLibrary::AddCurveTableKey(CurveTable, RowFName, Key.Time, Key.Value))
		{
			return false;
		}
	}
	return true;
}

TArray<FSimpleCurveKey> UCurveTableToolset::GetKeys(UCurveTable* CurveTable, const FString& RowName)
{
	if (!CurveTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CurveTable must not be null."));
		return {};
	}
	if (!RequireRowExists(CurveTable, FName(*RowName)))
	{
		return {};
	}
	return UDataTableFunctionLibrary::GetCurveTableKeys(CurveTable, FName(*RowName));
}

FString UCurveTableToolset::Diff(const FString& OldAssetPath, const FString& NewAssetPath)
{
	return UE::ToolsetRegistry::DiffAssets<UCurveTable>(
		OldAssetPath, NewAssetPath, &UCurveTableToolset::Canonicalize);
}

bool UCurveTableToolset::RequireRowExists(UCurveTable* CurveTable, FName RowName)
{
	if (UDataTableFunctionLibrary::GetCurveTableRowNames(CurveTable).Contains(RowName))
	{
		return true;
	}
	UKismetSystemLibrary::RaiseScriptError(
		FString::Printf(TEXT("Row \"%s\" does not exist in the curve table."), *RowName.ToString()));
	return false;
}

bool UCurveTableToolset::RequireRowDoesntExist(UCurveTable* CurveTable, FName RowName)
{
	if (!UDataTableFunctionLibrary::GetCurveTableRowNames(CurveTable).Contains(RowName))
	{
		return true;
	}
	UKismetSystemLibrary::RaiseScriptError(
		FString::Printf(TEXT("Row \"%s\" already exists in the curve table."), *RowName.ToString()));
	return false;
}

bool UCurveTableToolset::RequireSimpleCurveMode(UCurveTable* CurveTable)
{
	if (UDataTableFunctionLibrary::GetCurveTableMode(CurveTable) != ECurveTableMode::RichCurves)
	{
		return true;
	}
	UKismetSystemLibrary::RaiseScriptError(TEXT(
		"This CurveTable stores rich curves, which CurveTableToolset cannot edit. Import with "
		"RCIM_Linear or RCIM_Constant to create an editable simple-curve table."));
	return false;
}

TSharedPtr<FJsonValue> UCurveTableToolset::Canonicalize(UCurveTable* CurveTable)
{
	const TSharedRef<FJsonObject> Rows = MakeShared<FJsonObject>();
	for (const FName& RowName : UDataTableFunctionLibrary::GetCurveTableRowNames(CurveTable))
	{
		TArray<TSharedPtr<FJsonValue>> Keys;
		for (const FSimpleCurveKey& Key : UDataTableFunctionLibrary::GetCurveTableKeys(CurveTable, RowName))
		{
			const TSharedRef<FJsonObject> KeyObject = MakeShared<FJsonObject>();
			KeyObject->SetNumberField(TEXT("time"), Key.Time);
			KeyObject->SetNumberField(TEXT("value"), Key.Value);
			Keys.Add(MakeShared<FJsonValueObject>(KeyObject));
		}
		Rows->SetArrayField(RowName.ToString(), Keys);
	}
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetObjectField(TEXT("rows"), Rows);
	return MakeShared<FJsonValueObject>(Root);
}
