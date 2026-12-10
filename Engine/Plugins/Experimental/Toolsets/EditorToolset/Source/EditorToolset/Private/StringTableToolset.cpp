// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StringTableToolset.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Factories/StringTableFactory.h"
#include "HAL/FileManager.h"
#include "Internationalization/StringTable.h"
#include "Internationalization/StringTableCore.h"
#include "Kismet/KismetStringTableLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/Paths.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "ToolsetRegistry/ToolsetLibrary.h"

TArray<UObject*> UStringTableToolset::ImportFile(
	const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
	bool bReplaceExisting, bool bSave)
{
	if (!IFileManager::Get().FileExists(*SourceFile))
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Source file not found: %s"), *SourceFile));
		return {};
	}
	const FString Ext = FPaths::GetExtension(SourceFile).ToLower();
	if (Ext != TEXT("csv"))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("StringTable import only supports \".csv\" files, got \".%s\"."), *Ext));
		return {};
	}

	if (!UToolsetLibrary::ValidateAssetPath(FolderPath, /*bRequireWritable=*/true))
	{
		return {};
	}

	if (!UE::ToolsetRegistry::CheckImportDestination(FolderPath, AssetName, bReplaceExisting, UStringTable::StaticClass()))
	{
		return {};
	}

	// The CSV import clears the table once the header is valid, then skips rows lacking a Key or
	// SourceString, so a file with no usable rows would empty it. Reading the file into a
	// throwaway table first rules that out before anything is created or replaced.
	int32 NumEntries = 0;
	const FStringTableRef Probe = FStringTable::NewStringTable();
	if (Probe->ImportStringsFromCSVFile(SourceFile))
	{
		Probe->EnumerateSourceStrings([&NumEntries](const FString&, const FString&)
		{
			++NumEntries;
			return true;
		});
	}
	if (NumEntries == 0)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Cannot import \"%s\" as a StringTable: it needs a header with Key and SourceString columns "
			"and at least one row with both."), *SourceFile));
		return {};
	}

	// Replacing imports into the existing table, so references to it stay valid.
	UEditorAssetSubsystem* EditorAssetSubsystem = UE::ToolsetRegistry::GetEditorAssetSubsystem();
	const FString AssetPath = UToolsetLibrary::ResolveAssetPath(FolderPath) / AssetName;
	UStringTable* StringTable = nullptr;
	if (EditorAssetSubsystem->DoesAssetExist(AssetPath))
	{
		StringTable = Cast<UStringTable>(
			UE::ToolsetRegistry::LoadAssetIfVisible(FSoftObjectPath(AssetPath + TEXT(".") + AssetName)));
		if (!StringTable)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Could not load %s at %s to replace it."), *AssetName, *FolderPath));
			return {};
		}
	}
	const bool bCreated = StringTable == nullptr;
	if (bCreated)
	{
		StringTable = Create(FolderPath, AssetName);
		if (!StringTable)
		{
			return {};
		}
	}

	const FName TableId = UKismetStringTableLibrary::GetTableId(StringTable);
	if (!UKismetStringTableLibrary::ImportTableFromCSVFile(TableId, SourceFile))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Failed to import \"%s\" into StringTable \"%s/%s\"."),
			*SourceFile, *FolderPath, *AssetName));
		// Best-effort cleanup of an asset this call created; never let a delete failure mask the
		// original import error above.
		if (bCreated)
		{
			EditorAssetSubsystem->DeleteLoadedAsset(StringTable);
		}
		return {};
	}

	if (bSave)
	{
		const FString SaveError = UE::ToolsetRegistry::SaveImportedAssets({StringTable});
		if (!SaveError.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(SaveError);
			return {};
		}
	}
	return {StringTable};
}

UStringTable* UStringTableToolset::Create(const FString& FolderPath, const FString& AssetName)
{
	UStringTableFactory* Factory = NewObject<UStringTableFactory>();
	return Cast<UStringTable>(
		UE::ToolsetRegistry::CreateAsset(FolderPath, AssetName, UStringTable::StaticClass(), Factory));
}

FString UStringTableToolset::GetTableId(UStringTable* StringTable)
{
	if (!StringTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("StringTable must not be null."));
		return FString();
	}
	return UKismetStringTableLibrary::GetTableId(StringTable).ToString();
}

FString UStringTableToolset::GetNamespace(UStringTable* StringTable)
{
	if (!StringTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("StringTable must not be null."));
		return FString();
	}
	const FName TableId = UKismetStringTableLibrary::GetTableId(StringTable);
	return UKismetStringTableLibrary::GetTableNamespace(TableId);
}

TArray<FString> UStringTableToolset::ListKeys(UStringTable* StringTable)
{
	if (!StringTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("StringTable must not be null."));
		return {};
	}
	const FName TableId = UKismetStringTableLibrary::GetTableId(StringTable);
	return UKismetStringTableLibrary::GetKeysFromStringTable(TableId);
}

FString UStringTableToolset::GetEntry(UStringTable* StringTable, const FString& Key)
{
	if (!StringTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("StringTable must not be null."));
		return FString();
	}
	if (!RequireKeyExists(StringTable, Key))
	{
		return FString();
	}
	const FName TableId = UKismetStringTableLibrary::GetTableId(StringTable);
	return UKismetStringTableLibrary::GetTableEntrySourceString(TableId, Key);
}

void UStringTableToolset::SetEntry(UStringTable* StringTable, const FString& Key, const FString& Value)
{
	if (!StringTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("StringTable must not be null."));
		return;
	}
	if (Key.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Key must not be empty."));
		return;
	}
	StringTable->Modify();
#if WITH_EDITORONLY_DATA
	StringTable->GetMutableStringTable()->SetSourceString(Key, Value, FString());
#else
	StringTable->GetMutableStringTable()->SetSourceString(Key, Value);
#endif
}

void UStringTableToolset::RemoveEntry(UStringTable* StringTable, const FString& Key)
{
	if (!StringTable)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("StringTable must not be null."));
		return;
	}
	if (!RequireKeyExists(StringTable, Key))
	{
		return;
	}
	if (ListKeys(StringTable).Num() <= 1)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT(
			"Cannot remove the last entry \"%s\" from a StringTable. The API does not support "
			"clearing all entries programmatically."), *Key));
		return;
	}
	StringTable->Modify();
	StringTable->GetMutableStringTable()->RemoveSourceString(Key);
}

FString UStringTableToolset::Diff(const FString& OldAssetPath, const FString& NewAssetPath)
{
	return UE::ToolsetRegistry::DiffAssets<UStringTable>(
		OldAssetPath, NewAssetPath, &UStringTableToolset::Canonicalize);
}

bool UStringTableToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}

bool UStringTableToolset::RequireKeyExists(UStringTable* StringTable, const FString& Key)
{
	// Uses the same case-sensitive FTextKey lookup as GetTableEntrySourceString.
	if (StringTable->GetStringTable()->FindEntry(Key))
	{
		return true;
	}
	UKismetSystemLibrary::RaiseScriptError(
		FString::Printf(TEXT("Key \"%s\" does not exist in the string table."), *Key));
	return false;
}

TMap<FString, FString> UStringTableToolset::GetAllEntries(UStringTable* StringTable)
{
	TMap<FString, FString> Entries;
	const FName TableId = UKismetStringTableLibrary::GetTableId(StringTable);
	for (const FString& Key : UKismetStringTableLibrary::GetKeysFromStringTable(TableId))
	{
		Entries.Add(Key, UKismetStringTableLibrary::GetTableEntrySourceString(TableId, Key));
	}
	return Entries;
}

TSharedPtr<FJsonValue> UStringTableToolset::Canonicalize(UStringTable* StringTable)
{
	const TSharedRef<FJsonObject> Entries = MakeShared<FJsonObject>();
	for (const TPair<FString, FString>& Entry : GetAllEntries(StringTable))
	{
		Entries->SetStringField(Entry.Key, Entry.Value);
	}
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetObjectField(TEXT("entries"), Entries);
	return MakeShared<FJsonValueObject>(Root);
}
