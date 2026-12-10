// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Transcoder/TmvMediaTranscodeSerialization.h"

#include "Encoder/TmvMediaEncoderOptions.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "StructUtils/InstancedStruct.h"
#include "TmvMediaLog.h"
#include "Transcoder/TmvMediaTranscodeJob.h"
#include "Transcoder/TmvMediaTranscodeList.h"
#include "Utils/TmvMediaSerializationUtils.h"

namespace UE::TmvMedia::TranscodeSerialization
{
	/**
	 * Try to get the field named FieldName as an object or return null if it's another type.
	 * (no assert/ensure/crash version)
	 */
	TSharedPtr<FJsonObject> SafeGetObjectField(const FJsonObject& InJsonRoot, FStringView InFieldName)
	{
		const TSharedPtr<FJsonObject>* OutObjectPtr;
		if(InJsonRoot.TryGetObjectField(InFieldName, OutObjectPtr))
		{
			return *OutObjectPtr;
		}
		return nullptr;
	}

	/**
	 * Try to get the field named FieldName as a string. Returns empty string if it doesn't exist or cannot be converted.
	  * (no assert/ensure/crash version)
	 */
	FString SafeGetStringField(const FJsonObject& InJsonRoot, FStringView InFieldName)
	{
		FString OutString;
		if(InJsonRoot.TryGetStringField(InFieldName, OutString))
		{
			return OutString;
		}
		return TEXT("");
	}
	
	/**
	 * Reads the rest of the archive as text: UTF-8 (so ASCII) with or without a byte order mark, UTF-16 with one,
	 * or UTF-16LE without one, the format earlier versions save. Json text starts with an ASCII character, so that
	 * format is the one with a zero second byte.
	 */
	bool ReadJsonText(FArchive& InArchive, FString& OutText)
	{
		const int64 Size = InArchive.TotalSize() - InArchive.Tell();
		if (Size < 0 || Size > MAX_int32)
		{
			return false;
		}

		TArray<uint8> Bytes;
		Bytes.SetNumUninitialized(static_cast<int32>(Size));
		InArchive.Serialize(Bytes.GetData(), Size);
		if (InArchive.IsError())
		{
			return false;
		}

		if (Bytes.Num() >= 2 && Bytes.Num() % 2 == 0 && Bytes[0] != 0 && Bytes[1] == 0)
		{
			OutText = FString::ConstructFromPtrSize(reinterpret_cast<const UTF16CHAR*>(Bytes.GetData()), Bytes.Num() / 2);
			return true;
		}

		FFileHelper::BufferToString(OutText, Bytes.GetData(), Bytes.Num());
		return true;
	}

	/**
	 * Writes the json as UTF-8. The text is converted in one pass: TJsonWriter<UTF8CHAR> converts long strings in runs,
	 * and a run boundary can split a surrogate pair.
	 */
	bool WriteJsonAsUtf8(FArchive& InArchive, const TSharedRef<FJsonObject>& InJsonRoot)
	{
		FString JsonText;
		if (!FJsonSerializer::Serialize(InJsonRoot, TJsonWriterFactory<>::Create(&JsonText)))
		{
			return false;
		}

		const auto Utf8Text = StringCast<UTF8CHAR>(*JsonText, JsonText.Len());
		InArchive.Serialize(const_cast<UTF8CHAR*>(Utf8Text.Get()), Utf8Text.Length() * sizeof(UTF8CHAR));
		return !InArchive.IsError();
	}

	bool ParseJsonObject(FArchive& InArchive, TSharedPtr<FJsonObject>& OutJsonRoot)
	{
		FString JsonText;
		if (!ReadJsonText(InArchive, JsonText))
		{
			UE_LOGF(LogTmvMedia, Error, "Couldn't read json data.");
			return false;
		}

		const TSharedRef<TJsonReader<TCHAR>> JsonReader = TJsonReaderFactory<TCHAR>::Create(MoveTemp(JsonText));
		if (!FJsonSerializer::Deserialize(JsonReader, OutJsonRoot) || !OutJsonRoot.IsValid())
		{
			UE_LOGF(LogTmvMedia, Error, "Couldn't parse json data.");
			return false;
		}
		return true;
	}

	bool SerializeTranscodeJobSettingsToJson(
		FArchive& InArchive,
		const FTmvMediaTranscodeJobSettings* InJobSettings,
		const TInstancedStruct<FTmvMediaEncoderOptions>& InEncoderOptions)
	{
		if (!InJobSettings)
		{
			UE_LOGF(LogTmvMedia, Error, "Serialize Transcode Job Settings: InJobSettings is null");
			return false;
		}

		if (!InEncoderOptions.IsValid())
		{
			UE_LOGF(LogTmvMedia, Error, "Serialize Transcode Job Settings: Encoder options are not initialized");
			return false;
		}
		
		using namespace SerializationUtils;
		const TSharedPtr<FJsonObject> JsonJobSettings = SerializeToJson(FTmvMediaTranscodeJobSettings::StaticStruct(), InJobSettings);
		
		if (!JsonJobSettings.IsValid())
		{
			UE_LOGF(LogTmvMedia, Error, "Serialize Transcode Job Settings: Failed to serialize Job Settings");
			return false;
		}

		const FSoftObjectPath EncoderOptionsStructPath(InEncoderOptions.GetScriptStruct());
		
		const TSharedPtr<FJsonObject> JsonEncoderOptions = SerializeToJson(InEncoderOptions.GetScriptStruct(), InEncoderOptions.GetPtr());

		if (!JsonEncoderOptions.IsValid())
		{
			UE_LOGF(LogTmvMedia, Error, "Serialize Transcode Job Settings: Failed to serialize Encoder Options");
			return false;
		}

		const TSharedPtr<FJsonObject> JsonRoot = MakeShared<FJsonObject>();
		// Keep a file version for legacy support.
		JsonRoot->SetStringField(TEXT("TmvMediaTranscodeSettingsFileVersion"), TEXT("1.0"));
		JsonRoot->SetObjectField(TEXT("JobSettings"), JsonJobSettings);
		JsonRoot->SetStringField(TEXT("EncoderOptionsStruct"), EncoderOptionsStructPath.ToString());
		JsonRoot->SetObjectField(TEXT("EncoderOptions"), JsonEncoderOptions);

		if (!WriteJsonAsUtf8(InArchive, JsonRoot.ToSharedRef()))
		{
			UE_LOGF(LogTmvMedia, Error, "Serialize Transcode Job Settings: Failed to write json string");
			return false;
		}
		return true;
	}
	
	bool DeserializeTranscodeJobSettingsFromJson(
		FArchive& InArchive,
		FTmvMediaTranscodeJobSettings* OutJobSettings,
		TInstancedStruct<FTmvMediaEncoderOptions>& OutEncoderOptions)
	{
		if (!OutJobSettings)
		{
			UE_LOGF(LogTmvMedia, Error, "Deserialize Transcode Job Settings: OutJobSettings is null");
			return false;
		}

		using namespace SerializationUtils;

		TSharedPtr<FJsonObject> JsonRoot;
		if (!ParseJsonObject(InArchive, JsonRoot))
		{
			return false;
		}
		
		const TSharedPtr<FJsonObject> JobSettings = SafeGetObjectField(*JsonRoot, TEXT("JobSettings"));
		if (!JobSettings.IsValid())
		{
			UE_LOGF(LogTmvMedia, Error, "Couldn't find \"JobSettings\" in json.");
			return false;
		}

		FText ErrorMessage;

		if (!DeserializeFromJson(JobSettings.ToSharedRef(), FTmvMediaTranscodeJobSettings::StaticStruct(), OutJobSettings, ErrorMessage))
		{
			UE_LOGF(LogTmvMedia, Error, "Couldn't load job settings from json: %ls.", *ErrorMessage.ToString());
			return false;
		}

		FSoftObjectPath EncoderOptionsStructPath(SafeGetStringField(*JsonRoot, TEXT("EncoderOptionsStruct")));
		
		// Encoder options are native structs, so they are resolvable without loading. Don't load a package from a path read from the json.
		const UScriptStruct* EncoderOptionsStruct = Cast<UScriptStruct>(EncoderOptionsStructPath.ResolveObject());
		if (!EncoderOptionsStruct)
		{
			UE_LOGF(LogTmvMedia, Error, "Json Parsing FInstancedStruct Property: Unknown Script Type: \"%ls\"", *EncoderOptionsStructPath.ToString());
			return false;
		}

		if (!EncoderOptionsStruct->IsChildOf(FTmvMediaEncoderOptions::StaticStruct()))
		{
			UE_LOGF(LogTmvMedia, Error, "EncoderOptionsStruct is not derived from FTmvMediaEncoderOptions: \"%ls\"", *EncoderOptionsStruct->GetPathName());
			return false;
		}

		OutEncoderOptions.InitializeAsScriptStruct(EncoderOptionsStruct);
		if (!OutEncoderOptions.IsValid())
		{
			UE_LOGF(LogTmvMedia, Error, "FInstancedStruct: Failed to create script type: \"%ls\"", *EncoderOptionsStructPath.ToString());
			return false;
		}
		
		const TSharedPtr<FJsonObject> EncoderOptions = SafeGetObjectField(*JsonRoot, TEXT("EncoderOptions"));
		if (!EncoderOptions.IsValid())
		{
			UE_LOGF(LogTmvMedia, Error, "Couldn't find \"EncoderOptions\" in json.");
			return false;
		}

		if (!DeserializeFromJson(EncoderOptions.ToSharedRef(), EncoderOptionsStruct, OutEncoderOptions.GetMutablePtr(), ErrorMessage))
		{
			UE_LOGF(LogTmvMedia, Error, "Couldn't load \"EncoderOptions\" from json: %ls.", *ErrorMessage.ToString());
			return false;
		}

		UE_LOGF(LogTmvMedia, Verbose, "EncoderOptions and JobSettings successfully loaded from json.");
		return true;
	}
	
	bool SerializeTranscodeListToJson(
	FArchive& InArchive,
	const UTmvMediaTranscodeList& InTranscodeList)
	{
		using namespace SerializationUtils;
		const TSharedPtr<FJsonObject> TranscodeListJson = SerializeToJson(UTmvMediaTranscodeList::StaticClass(), &InTranscodeList);
		
		if (!TranscodeListJson.IsValid())
		{
			UE_LOGF(LogTmvMedia, Error, "Failed to serialize Transcode List to json");
			return false;
		}

		const TSharedPtr<FJsonObject> JsonRoot = MakeShared<FJsonObject>();
		// Keep a file version for legacy support.
		JsonRoot->SetStringField(TEXT("TmvMediaTranscodeListFileVersion"), TEXT("1.0"));
		JsonRoot->SetObjectField(TEXT("TranscodeList"), TranscodeListJson);

		if (!WriteJsonAsUtf8(InArchive, JsonRoot.ToSharedRef()))
		{
			UE_LOGF(LogTmvMedia, Error, "Serialize Transcode List: Failed to write json string");
			return false;
		}
		return true;
	}

	bool DeserializeTranscodeListFromJson(
		FArchive& InArchive,
		UTmvMediaTranscodeList& OutTranscodeList)
	{
		using namespace SerializationUtils;

		TSharedPtr<FJsonObject> JsonRoot;
		if (!ParseJsonObject(InArchive, JsonRoot))
		{
			return false;
		}
		
		const TSharedPtr<FJsonObject> TranscodeListJson = SafeGetObjectField(*JsonRoot, TEXT("TranscodeList"));
		if (!TranscodeListJson.IsValid())
		{
			UE_LOGF(LogTmvMedia, Error, "Couldn't find \"TranscodeList\" field in json.");
			return false;
		}

		FText ErrorMessage;

		if (!DeserializeFromJson(TranscodeListJson.ToSharedRef(), UTmvMediaTranscodeList::StaticClass(), &OutTranscodeList, ErrorMessage))
		{
			UE_LOGF(LogTmvMedia, Error, "Couldn't load transcode list from json: %ls.", *ErrorMessage.ToString());
			return false;
		}

		OutTranscodeList.PostLoad();
		
		UE_LOGF(LogTmvMedia, Verbose, "Transcode list successfully loaded from json.");
		return true;
	}

	bool SerializeTranscodeListItemsToJson(
		FArchive& InArchive,
		const TArray<FTmvMediaTranscodeListItem>& InTranscodeListItems)
	{
		using namespace SerializationUtils;
		bool bSerializeError = false;

		TArray<TSharedPtr<FJsonValue>> ItemEntries;
		ItemEntries.Reserve(InTranscodeListItems.Num());

		for (const FTmvMediaTranscodeListItem& Item : InTranscodeListItems)
		{
			if (TSharedPtr<FJsonObject> ItemJson = SerializeToJson(FTmvMediaTranscodeListItem::StaticStruct(), &Item))
			{
				ItemEntries.Add(MakeShared<FJsonValueObject>(ItemJson));	
			}
			else
			{
				UE_LOGF(LogTmvMedia, Error, "Failed to serialize Transcode Item to json");
				bSerializeError = true;
			}
		}

		const TSharedRef<FJsonObject> TranscodeListItemsJson = MakeShared<FJsonObject>();
		TranscodeListItemsJson->SetArrayField(TEXT("Items"), ItemEntries);

		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&InArchive);
		if (!FJsonSerializer::Serialize(TranscodeListItemsJson, Writer))
		{
			UE_LOGF(LogTmvMedia, Error, "Serialize Transcode Items: Failed to write json string");
			bSerializeError = true;
		}
		return !bSerializeError;
	}

	bool DeserializeTranscodeListItemsFromJson(
		FArchive& InArchive,
		TArray<FTmvMediaTranscodeListItem>& OutTranscodeListItems)
	{
		using namespace SerializationUtils;

		TSharedPtr<FJsonObject> JsonRoot;
		if (!ParseJsonObject(InArchive, JsonRoot))
		{
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* ItemEntries;
		if (!JsonRoot->TryGetArrayField(TEXT("Items"), ItemEntries))
		{
			UE_LOGF(LogTmvMedia, Error, "Missing \"Items\" entry field in pasted text");
			return false;
		}

		OutTranscodeListItems.Reset();
		OutTranscodeListItems.Reserve(ItemEntries->Num());
	
		for (const TSharedPtr<FJsonValue>& ItemEntry : *ItemEntries)
		{
			if (!ItemEntry.IsValid() || ItemEntry->Type != EJson::Object)
			{
				UE_LOGF(LogTmvMedia, Warning, "Invalid item entry. Not an object");
				continue;
			}

			if (const TSharedPtr<FJsonObject>& ItemObject = ItemEntry->AsObject())
			{
				FTmvMediaTranscodeListItem Item;
				FText ErrorMessage;

				if (DeserializeFromJson(ItemObject.ToSharedRef(), FTmvMediaTranscodeListItem::StaticStruct(), &Item, ErrorMessage))
				{
					OutTranscodeListItems.Emplace(MoveTemp(Item));
				}
				else
				{
					UE_LOGF(LogTmvMedia, Warning, "Unable to convert Item Entry Json Object to Transcode List Item Struct.");
				}
			}
			else
			{
				UE_LOGF(LogTmvMedia, Warning, "Item Entry is not a Json Object.");
			}
		}

		UE_LOGF(LogTmvMedia, Verbose, "Transcode list successfully loaded from json.");
		return true;
	}
}
