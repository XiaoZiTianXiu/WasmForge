// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCharacterFavoriteUsageStore.h"

#include "AnimGenOfflineLog.h"
#include "Containers/Set.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AnimGenOffline
{
	namespace
	{
		// Only the newest uses drive the most recently used sort, so older ids are dropped instead of
		// accumulating for favorites that no longer exist.
		constexpr int32 MaxRecentFavoriteEntries = 16;

		bool ReadVectorField(const FJsonObject& JsonObject, const TCHAR* FieldName, FVector2D& OutValue)
		{
			const TSharedPtr<FJsonObject>* VectorObject = nullptr;
			float X = 0.0f;
			float Y = 0.0f;
			if (!JsonObject.TryGetObjectField(FieldName, VectorObject) || !VectorObject || !VectorObject->IsValid() ||
				!(*VectorObject)->TryGetNumberField(TEXT("X"), X) || !(*VectorObject)->TryGetNumberField(TEXT("Y"), Y) ||
				!FMath::IsFinite(X) || !FMath::IsFinite(Y))
			{
				return false;
			}
			OutValue = FVector2D(X, Y);
			return true;
		}

		void WriteVectorField(const TSharedRef<TJsonWriter<>>& Writer, const TCHAR* FieldName, const FVector2D& Value)
		{
			Writer->WriteObjectStart(FieldName);
			Writer->WriteValue(TEXT("X"), Value.X);
			Writer->WriteValue(TEXT("Y"), Value.Y);
			Writer->WriteObjectEnd();
		}

		bool ReadFavoriteEntries(
			const TArray<TSharedPtr<FJsonValue>>& JsonEntries,
			const TCHAR* FavoriteIdFieldName,
			TArray<FAnimGenOfflineCharacterFavoriteUsage>& OutEntries)
		{
			TArray<FAnimGenOfflineCharacterFavoriteUsage> LoadedEntries;
			LoadedEntries.Reserve(JsonEntries.Num());
			TSet<FName> SeenFavoriteIds;
			SeenFavoriteIds.Reserve(JsonEntries.Num());
			for (const TSharedPtr<FJsonValue>& Value : JsonEntries)
			{
				if (!Value.IsValid() || Value->Type != EJson::Object)
				{
					return false;
				}
				const TSharedPtr<FJsonObject>& JsonEntry = Value->AsObject();
				FString FavoriteId;
				FString LastUsedUtc;
				FAnimGenOfflineCharacterFavoriteUsage Entry;
				if (!JsonEntry.IsValid() || !JsonEntry->TryGetStringField(FavoriteIdFieldName, FavoriteId) || FavoriteId.IsEmpty() ||
					!JsonEntry->TryGetStringField(TEXT("LastUsedUtc"), LastUsedUtc) ||
					!FDateTime::ParseIso8601(*LastUsedUtc, Entry.LastUsedUtc))
				{
					return false;
				}
				Entry.FavoriteId = FName(*FavoriteId);
				if (Entry.FavoriteId.IsNone() || SeenFavoriteIds.Contains(Entry.FavoriteId))
				{
					return false;
				}
				SeenFavoriteIds.Add(Entry.FavoriteId);
				LoadedEntries.Add(MoveTemp(Entry));
			}
			OutEntries = MoveTemp(LoadedEntries);
			return true;
		}

		bool ReadAddCharacterWindowPlacement(
			const FJsonObject& Root,
			TOptional<FAnimGenOfflineAddCharacterWindowPlacement>& OutPlacement)
		{
			OutPlacement.Reset();
			const TSharedPtr<FJsonObject>* WindowObject = nullptr;
			if (!Root.TryGetObjectField(TEXT("AddCharacterWindow"), WindowObject))
			{
				return true;
			}
			if (!WindowObject || !WindowObject->IsValid())
			{
				return false;
			}
			FAnimGenOfflineAddCharacterWindowPlacement Placement;
			if (!ReadVectorField(**WindowObject, TEXT("ScreenPosition"), Placement.ScreenPosition) ||
				!ReadVectorField(**WindowObject, TEXT("ClientSize"), Placement.ClientSize) ||
				!Placement.IsValid())
			{
				return false;
			}
			if ((*WindowObject)->HasField(TEXT("IsMaximized")) &&
				(!(*WindowObject)->HasTypedField<EJson::Boolean>(TEXT("IsMaximized")) ||
					!(*WindowObject)->TryGetBoolField(TEXT("IsMaximized"), Placement.bIsMaximized)))
			{
				return false;
			}
			if ((*WindowObject)->HasField(TEXT("ConfigurationPanelFraction")) &&
				(!(*WindowObject)->HasTypedField<EJson::Number>(TEXT("ConfigurationPanelFraction")) ||
					!(*WindowObject)->TryGetNumberField(TEXT("ConfigurationPanelFraction"), Placement.ConfigurationPanelFraction) ||
					!Placement.IsValid()))
			{
				return false;
			}
			OutPlacement = Placement;
			return true;
		}

		bool ReadState(
			const TSharedPtr<FJsonObject>& Root,
			TArray<FAnimGenOfflineCharacterFavoriteUsage>& OutEntries,
			TOptional<FAnimGenOfflineAddCharacterWindowPlacement>& OutPlacement)
		{
			int32 Version = 0;
			if (!Root.IsValid() || !Root->TryGetNumberField(TEXT("Version"), Version) || Version != 1)
			{
				return false;
			}
			if (Root->HasField(TEXT("Favorites")))
			{
				return false;
			}
			const TSharedPtr<FJsonObject>* CharacterFavoritesObject = nullptr;
			const TCHAR* FavoriteIdFieldName = TEXT("FavoriteId");
			if (Root->HasField(TEXT("CharacterFavorites")))
			{
				if (!Root->TryGetObjectField(TEXT("CharacterFavorites"), CharacterFavoritesObject))
				{
					return false;
				}
			}
			else if (Root->HasField(TEXT("CharacterPresets")))
			{
				if (!Root->TryGetObjectField(TEXT("CharacterPresets"), CharacterFavoritesObject))
				{
					return false;
				}
				FavoriteIdFieldName = TEXT("PresetId");
			}
			if (CharacterFavoritesObject != nullptr)
			{
				const TArray<TSharedPtr<FJsonValue>>* JsonEntries = nullptr;
				if (!CharacterFavoritesObject->IsValid() ||
					!(*CharacterFavoritesObject)->TryGetArrayField(TEXT("RecentlyUsed"), JsonEntries) || !JsonEntries ||
					!ReadFavoriteEntries(*JsonEntries, FavoriteIdFieldName, OutEntries))
				{
					return false;
				}
			}
			return ReadAddCharacterWindowPlacement(*Root, OutPlacement);
		}
	}

	FString FAnimGenOfflineCharacterFavoriteUsageStore::GetDefaultFilename()
	{
		return FPaths::ConvertRelativePathToFull(
			FPaths::ProjectSavedDir() / TEXT("AnimGenOffline/AnimGenOfflineEditorState.json"));
	}

	FAnimGenOfflineCharacterFavoriteUsageStore::FAnimGenOfflineCharacterFavoriteUsageStore(FString InFilename, FString InLegacyFilename)
		: Filename(MoveTemp(InFilename)), LegacyFilename(MoveTemp(InLegacyFilename))
	{
		if (LegacyFilename.IsEmpty() && Filename == GetDefaultFilename())
		{
			LegacyFilename = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectIntermediateDir() / TEXT("AnimGenOffline/AnimGenOfflineEditorState.json"));
		}
	}

	bool FAnimGenOfflineAddCharacterWindowPlacement::IsValid() const
	{
		return FMath::IsFinite(ScreenPosition.X) && FMath::IsFinite(ScreenPosition.Y) &&
			FMath::IsFinite(ClientSize.X) && FMath::IsFinite(ClientSize.Y) &&
			ClientSize.X > 0.0f && ClientSize.Y > 0.0f &&
			FMath::IsFinite(ConfigurationPanelFraction) && ConfigurationPanelFraction > 0.0f && ConfigurationPanelFraction < 1.0f;
	}

	const TArray<FAnimGenOfflineCharacterFavoriteUsage>& FAnimGenOfflineCharacterFavoriteUsageStore::GetEntries() const
	{
		return Entries;
	}

	const TOptional<FAnimGenOfflineAddCharacterWindowPlacement>& FAnimGenOfflineCharacterFavoriteUsageStore::GetAddCharacterWindowPlacement() const
	{
		return AddCharacterWindowPlacement;
	}

	bool FAnimGenOfflineCharacterFavoriteUsageStore::Load()
	{
		Entries.Reset();
		AddCharacterWindowPlacement.Reset();
		bLoadedLegacyState = false;
		FString LoadFilename = Filename;
		if (!LegacyFilename.IsEmpty() && !IFileManager::Get().FileExists(*Filename))
		{
			LoadFilename = LegacyFilename;
		}
		if (!IFileManager::Get().FileExists(*LoadFilename))
		{
			return true;
		}
		const auto ReportInvalidHistory = [&LoadFilename, this]()
		{
			UE_LOGF(LogAnimGenOffline, Warning, "Could not read AnimGenOffline editor state: %ls", *LoadFilename);
			return LoadFilename != Filename;
		};
		FString Contents;
		if (!FFileHelper::LoadFileToString(Contents, *LoadFilename))
		{
			UE_LOGF(LogAnimGenOffline, Warning, "Could not read AnimGenOffline editor state: %ls", *LoadFilename);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Contents);
		TArray<FAnimGenOfflineCharacterFavoriteUsage> LoadedEntries;
		TOptional<FAnimGenOfflineAddCharacterWindowPlacement> LoadedPlacement;
		if (!FJsonSerializer::Deserialize(Reader, Root) || !ReadState(Root, LoadedEntries, LoadedPlacement))
		{
			return ReportInvalidHistory();
		}
		Entries = MoveTemp(LoadedEntries);
		AddCharacterWindowPlacement = LoadedPlacement;
		bLoadedLegacyState = LoadFilename != Filename;
		return true;
	}

	bool FAnimGenOfflineCharacterFavoriteUsageStore::SetAddCharacterWindowPlacement(const FAnimGenOfflineAddCharacterWindowPlacement& Placement)
	{
		if (!Placement.IsValid() || !Load())
		{
			return false;
		}
		AddCharacterWindowPlacement = Placement;
		return Save();
	}

	bool FAnimGenOfflineCharacterFavoriteUsageStore::RecordUse(FName FavoriteId)
	{
		if (FavoriteId.IsNone())
		{
			return true;
		}
		if (!Load())
		{
			return false;
		}
		Entries.RemoveAll([FavoriteId](const FAnimGenOfflineCharacterFavoriteUsage& Entry)
		{
			return Entry.FavoriteId == FavoriteId;
		});
		FAnimGenOfflineCharacterFavoriteUsage Entry;
		Entry.FavoriteId = FavoriteId;
		Entry.LastUsedUtc = FDateTime::UtcNow();
		Entries.Insert(MoveTemp(Entry), 0);
		if (Entries.Num() > MaxRecentFavoriteEntries)
		{
			Entries.RemoveAt(MaxRecentFavoriteEntries, Entries.Num() - MaxRecentFavoriteEntries);
		}
		return Save();
	}

	bool FAnimGenOfflineCharacterFavoriteUsageStore::Save() const
	{
		FString Contents;
		Contents.Reserve(Entries.Num() * 128 + 64);
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Contents);
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("Version"), 1);
		Writer->WriteObjectStart(TEXT("CharacterFavorites"));
		Writer->WriteArrayStart(TEXT("RecentlyUsed"));
		for (const FAnimGenOfflineCharacterFavoriteUsage& Entry : Entries)
		{
			Writer->WriteObjectStart();
			Writer->WriteValue(TEXT("FavoriteId"), Entry.FavoriteId.ToString());
			Writer->WriteValue(TEXT("LastUsedUtc"), Entry.LastUsedUtc.ToIso8601());
			Writer->WriteObjectEnd();
		}
		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
		if (AddCharacterWindowPlacement.IsSet())
		{
			Writer->WriteObjectStart(TEXT("AddCharacterWindow"));
			WriteVectorField(Writer, TEXT("ScreenPosition"), AddCharacterWindowPlacement->ScreenPosition);
			WriteVectorField(Writer, TEXT("ClientSize"), AddCharacterWindowPlacement->ClientSize);
			Writer->WriteValue(TEXT("IsMaximized"), AddCharacterWindowPlacement->bIsMaximized);
			Writer->WriteValue(TEXT("ConfigurationPanelFraction"), static_cast<double>(AddCharacterWindowPlacement->ConfigurationPanelFraction));
			Writer->WriteObjectEnd();
		}
		Writer->WriteObjectEnd();
		const FString TemporaryFilename = Filename + TEXT(".") +
			FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".tmp");
		IFileManager& FileManager = IFileManager::Get();
		if (!Writer->Close() || !FileManager.MakeDirectory(*FPaths::GetPath(Filename), true) ||
			!FFileHelper::SaveStringToFile(Contents, *TemporaryFilename, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			FileManager.Delete(*TemporaryFilename, false);
			UE_LOGF(LogAnimGenOffline, Warning, "Could not save AnimGenOffline editor state: %ls", *Filename);
			return false;
		}
		FString MigratedFilename;
		if (bLoadedLegacyState && FileManager.FileExists(*LegacyFilename))
		{
			MigratedFilename = LegacyFilename + TEXT(".") +
				FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".migrated");
			if (!FileManager.Move(*MigratedFilename, *LegacyFilename, false, false, false, true))
			{
				FileManager.Delete(*TemporaryFilename, false);
				UE_LOGF(LogAnimGenOffline, Warning, "Could not retire migrated AnimGenOffline editor state: %ls", *LegacyFilename);
				return false;
			}
		}
		if (!FileManager.Move(*Filename, *TemporaryFilename, true, false, false, true))
		{
			FileManager.Delete(*TemporaryFilename, false);
			if (!MigratedFilename.IsEmpty() && !FileManager.Move(*LegacyFilename, *MigratedFilename, false, false, false, true))
			{
				UE_LOGF(LogAnimGenOffline, Warning, "Could not restore legacy AnimGenOffline editor state from: %ls", *MigratedFilename);
			}
			UE_LOGF(LogAnimGenOffline, Warning, "Could not save AnimGenOffline editor state: %ls", *Filename);
			return false;
		}
		return true;
	}
}
