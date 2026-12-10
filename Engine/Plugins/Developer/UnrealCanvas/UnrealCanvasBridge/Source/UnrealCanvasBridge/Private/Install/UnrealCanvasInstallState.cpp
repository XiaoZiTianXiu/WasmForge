// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Install/UnrealCanvasInstallState.h"

#include "UnrealCanvasExternalNames.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace UE::UnrealCanvasBridge
{
	namespace
	{
		constexpr int32 InstallStateSchema = 1;
	}

	bool FUnrealCanvasInstallState::IsInstalled(const FString& Version) const
	{
		return Installed.ContainsByPredicate(
			[&Version](const FUnrealCanvasInstalledVersion& Entry) { return Entry.Version == Version; });
	}

	bool FUnrealCanvasInstallState::HasConsent(const FString& Version, bool bModelsTier) const
	{
		const FUnrealCanvasConsentRecord* Record = Consents.FindByPredicate(
			[&Version](const FUnrealCanvasConsentRecord& Entry) { return Entry.Version == Version; });
		if (!Record)
		{
			return false;
		}
		return bModelsTier ? Record->bModelsTier : Record->bServerTier;
	}

	void FUnrealCanvasInstallState::RecordConsent(const FString& Version, bool bModelsTier)
	{
		FUnrealCanvasConsentRecord* Record = Consents.FindByPredicate(
			[&Version](const FUnrealCanvasConsentRecord& Entry) { return Entry.Version == Version; });
		if (!Record)
		{
			Record = &Consents.AddDefaulted_GetRef();
			Record->Version = Version;
		}
		(bModelsTier ? Record->bModelsTier : Record->bServerTier) = true;
	}

	void FUnrealCanvasInstallState::RecordInstalled(const FString& Version, const FString& Sha256)
	{
		Installed.RemoveAll(
			[&Version](const FUnrealCanvasInstalledVersion& Entry) { return Entry.Version == Version; });

		FUnrealCanvasInstalledVersion& Entry = Installed.AddDefaulted_GetRef();
		Entry.Version = Version;
		Entry.Sha256 = Sha256;
		Entry.InstalledAt = FDateTime::UtcNow();
	}

	FString GetInstallRoot()
	{
		// UserSettingsDir resolves to %LOCALAPPDATA%/ on Windows,
		// ~/Library/Application Support/ on Mac, and ~/.config/Epic/ on Linux.
		return FPaths::Combine(FString(FPlatformProcess::UserSettingsDir()), UE::UnrealCanvas::ExternalNames::SharedFolderName, TEXT("Builds"));
	}

	FString GetAssetsRoot()
	{
		return FPaths::Combine(FString(FPlatformProcess::UserSettingsDir()), UE::UnrealCanvas::ExternalNames::SharedFolderName, TEXT("Assets"));
	}

	FString GetInstallStatePath()
	{
		return FPaths::Combine(GetInstallRoot(), UE::UnrealCanvas::ExternalNames::InstallStateFileName);
	}

	TOptional<FUnrealCanvasInstallState> ParseInstallState(const FString& Json)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			return {};
		}

		FUnrealCanvasInstallState State;

		const TArray<TSharedPtr<FJsonValue>>* InstalledArray = nullptr;
		if (Root->TryGetArrayField(TEXT("installed"), InstalledArray) && InstalledArray)
		{
			for (const TSharedPtr<FJsonValue>& Value : *InstalledArray)
			{
				const TSharedPtr<FJsonObject>* Object = nullptr;
				if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
				{
					continue;
				}
				FUnrealCanvasInstalledVersion Entry;
				(*Object)->TryGetStringField(TEXT("version"), Entry.Version);
				(*Object)->TryGetStringField(TEXT("sha256"), Entry.Sha256);

				FString InstalledAt;
				if ((*Object)->TryGetStringField(TEXT("installed_at"), InstalledAt))
				{
					FDateTime::ParseIso8601(*InstalledAt, Entry.InstalledAt);
				}
				if (!Entry.Version.IsEmpty())
				{
					State.Installed.Add(MoveTemp(Entry));
				}
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* ConsentArray = nullptr;
		if (Root->TryGetArrayField(TEXT("consents"), ConsentArray) && ConsentArray)
		{
			for (const TSharedPtr<FJsonValue>& Value : *ConsentArray)
			{
				const TSharedPtr<FJsonObject>* Object = nullptr;
				if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
				{
					continue;
				}
				FUnrealCanvasConsentRecord Entry;
				(*Object)->TryGetStringField(TEXT("version"), Entry.Version);
				(*Object)->TryGetBoolField(TEXT("server_tier"), Entry.bServerTier);
				(*Object)->TryGetBoolField(TEXT("models_tier"), Entry.bModelsTier);
				if (!Entry.Version.IsEmpty())
				{
					State.Consents.Add(MoveTemp(Entry));
				}
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* DeclinedArray = nullptr;
		if (Root->TryGetArrayField(TEXT("declined_assets"), DeclinedArray) && DeclinedArray)
		{
			for (const TSharedPtr<FJsonValue>& Value : *DeclinedArray)
			{
				// Typed, because TryGetString reads a number as its text too.
				if (Value.IsValid() && Value->Type == EJson::String && !Value->AsString().IsEmpty())
				{
					State.DeclinedAssetIds.AddUnique(Value->AsString());
				}
			}
		}

		return State;
	}

	FString SerializeInstallState(const FUnrealCanvasInstallState& State)
	{
		FString Output;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);

		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("schema"), InstallStateSchema);

		Writer->WriteArrayStart(TEXT("installed"));
		for (const FUnrealCanvasInstalledVersion& Entry : State.Installed)
		{
			Writer->WriteObjectStart();
			Writer->WriteValue(TEXT("version"), Entry.Version);
			Writer->WriteValue(TEXT("sha256"), Entry.Sha256);
			Writer->WriteValue(TEXT("installed_at"), Entry.InstalledAt.ToIso8601());
			Writer->WriteObjectEnd();
		}
		Writer->WriteArrayEnd();

		Writer->WriteArrayStart(TEXT("consents"));
		for (const FUnrealCanvasConsentRecord& Entry : State.Consents)
		{
			Writer->WriteObjectStart();
			Writer->WriteValue(TEXT("version"), Entry.Version);
			Writer->WriteValue(TEXT("server_tier"), Entry.bServerTier);
			Writer->WriteValue(TEXT("models_tier"), Entry.bModelsTier);
			Writer->WriteObjectEnd();
		}
		Writer->WriteArrayEnd();

		Writer->WriteArrayStart(TEXT("declined_assets"));
		for (const FString& Id : State.DeclinedAssetIds)
		{
			Writer->WriteValue(Id);
		}
		Writer->WriteArrayEnd();

		Writer->WriteObjectEnd();
		Writer->Close();
		return Output;
	}

	FUnrealCanvasInstallState LoadInstallState()
	{
		const FString Path = GetInstallStatePath();
		FString Json;
		if (Path.IsEmpty() || !FPaths::FileExists(Path) || !FFileHelper::LoadFileToString(Json, *Path))
		{
			return FUnrealCanvasInstallState();
		}
		const TOptional<FUnrealCanvasInstallState> Parsed = ParseInstallState(Json);
		return Parsed.IsSet() ? Parsed.GetValue() : FUnrealCanvasInstallState();
	}

	bool SaveInstallState(const FUnrealCanvasInstallState& State)
	{
		const FString Path = GetInstallStatePath();
		if (Path.IsEmpty())
		{
			return false;
		}

		// Create the install root first. The earliest write is the tier-1 consent
		// record, which happens BEFORE the installer has created the directory —
		// so without this the very first consent a user gives is silently dropped.
		IFileManager::Get().MakeDirectory(*GetInstallRoot(), /*Tree=*/true);

		return FFileHelper::SaveStringToFile(SerializeInstallState(State), *Path);
	}
}
