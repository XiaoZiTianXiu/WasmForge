// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ASDCompileJobList.h"

#include "ASDCompression.h"  // MinCompressChunkSizeMB / MaxCompressChunkSizeMB
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace ASDCore
{

//--------------------------------------------------------------------------------------------------
// JSON field-name constants. Single source of truth for producer and consumer.
//--------------------------------------------------------------------------------------------------

namespace JsonFields
{
	// Top level
	static const TCHAR* Version = TEXT("Version");
	static const TCHAR* Common  = TEXT("Common");
	static const TCHAR* Jobs    = TEXT("Jobs");

	// Common
	static const TCHAR* AppName              = TEXT("AppName");
	static const TCHAR* ExeFilename          = TEXT("ExeFilename");
	static const TCHAR* EngineName           = TEXT("EngineName");
	static const TCHAR* CompressChunkSizeMB  = TEXT("CompressChunkSizeMB");
	static const TCHAR* bUseDDCCache         = TEXT("bUseDDCCache");

	// Per job
	static const TCHAR* AdapterFamily   = TEXT("AdapterFamily");
	static const TCHAR* ABI             = TEXT("ABI");
	static const TCHAR* SODBPath        = TEXT("SODBPath");
	static const TCHAR* SODBName        = TEXT("SODBName");
	static const TCHAR* OutputPath      = TEXT("OutputPath");
	static const TCHAR* PluginDLL       = TEXT("PluginDLL");
	static const TCHAR* IHV             = TEXT("IHV");
	static const TCHAR* CompilerVersion = TEXT("CompilerVersion");
}

//--------------------------------------------------------------------------------------------------
// Write
//--------------------------------------------------------------------------------------------------

bool WriteASDCompileJobList(const FString& FilePath, const FASDCompileJobList& List, FString& OutError)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(JsonFields::Version, ASDCompileJobListVersion);

	const TSharedRef<FJsonObject> CommonObj = MakeShared<FJsonObject>();
	CommonObj->SetStringField(JsonFields::AppName,     List.Common.AppName);
	CommonObj->SetStringField(JsonFields::ExeFilename, List.Common.ExeFilename);
	CommonObj->SetStringField(JsonFields::EngineName,  List.Common.EngineName);
	CommonObj->SetNumberField(JsonFields::CompressChunkSizeMB, List.Common.CompressChunkSizeMB);
	CommonObj->SetBoolField  (JsonFields::bUseDDCCache,        List.Common.bUseDDCCache);
	Root->SetObjectField(JsonFields::Common, CommonObj);

	TArray<TSharedPtr<FJsonValue>> JobsArray;
	JobsArray.Reserve(List.Jobs.Num());
	for (const FASDCompileJobItem& Item : List.Jobs)
	{
		const TSharedRef<FJsonObject> ItemObj = MakeShared<FJsonObject>();
		ItemObj->SetStringField(JsonFields::AdapterFamily,   Item.AdapterFamily);
		ItemObj->SetStringField(JsonFields::ABI,             FString::Printf(TEXT("%llu"), Item.ABI));
		ItemObj->SetStringField(JsonFields::SODBPath,        Item.SODBPath);
		ItemObj->SetStringField(JsonFields::SODBName,        Item.SODBName);
		ItemObj->SetStringField(JsonFields::OutputPath,      Item.OutputPath);
		ItemObj->SetStringField(JsonFields::PluginDLL,       Item.PluginDLL);
		ItemObj->SetStringField(JsonFields::IHV,             Item.IHV);
		ItemObj->SetStringField(JsonFields::CompilerVersion, Item.CompilerVersion);
		JobsArray.Add(MakeShared<FJsonValueObject>(ItemObj));
	}
	Root->SetArrayField(JsonFields::Jobs, JobsArray);

	FString OutputString;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutputString);
	FJsonSerializer::Serialize(Root, Writer);

	if (!FFileHelper::SaveStringToFile(OutputString, *FilePath))
	{
		OutError = FString::Printf(TEXT("Failed to write compile job list to: %s"), *FilePath);
		return false;
	}

	return true;
}

//--------------------------------------------------------------------------------------------------
// Read
//--------------------------------------------------------------------------------------------------

bool ReadASDCompileJobList(const FString& FilePath, FASDCompileJobList& OutList, FString& OutError)
{
	OutList = FASDCompileJobList();

	FString FileContent;
	if (!FFileHelper::LoadFileToString(FileContent, *FilePath))
	{
		OutError = FString::Printf(TEXT("Failed to read compile job list: %s"), *FilePath);
		return false;
	}

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(FileContent);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = FString::Printf(TEXT("Failed to parse compile job list JSON: %s"), *FilePath);
		return false;
	}

	double VersionField = 0.0;
	if (!Root->TryGetNumberField(JsonFields::Version, VersionField))
	{
		OutError = FString::Printf(TEXT("Compile job list '%s' is missing the '%s' field"),
			*FilePath, JsonFields::Version);
		return false;
	}
	// JSON numbers are doubles; reject fractional/out-of-range so e.g. 1.1 doesn't truncate to 1.
	if (!FMath::IsFinite(VersionField)
		|| FMath::Floor(VersionField) != VersionField
		|| VersionField < 0.0
		|| VersionField > static_cast<double>(MAX_int32))
	{
		OutError = FString::Printf(
			TEXT("Compile job list '%s' has a non-integer or out-of-range schema version (%f)"),
			*FilePath, VersionField);
		return false;
	}
	const int32 Version = static_cast<int32>(VersionField);
	// Accept v in [1, current]; missing newer fields fall through to C++ defaults below.
	if (Version < 1 || Version > ASDCompileJobListVersion)
	{
		OutError = FString::Printf(
			TEXT("Compile job list '%s' schema version %d is not supported (this build understands 1..%d)"),
			*FilePath, Version, ASDCompileJobListVersion);
		return false;
	}

	const TSharedPtr<FJsonObject>* CommonObj = nullptr;
	if (!Root->TryGetObjectField(JsonFields::Common, CommonObj) || !CommonObj->IsValid())
	{
		OutError = FString::Printf(TEXT("Compile job list '%s' is missing the '%s' object"),
			*FilePath, JsonFields::Common);
		return false;
	}
	(*CommonObj)->TryGetStringField(JsonFields::AppName,     OutList.Common.AppName);
	(*CommonObj)->TryGetStringField(JsonFields::ExeFilename, OutList.Common.ExeFilename);
	(*CommonObj)->TryGetStringField(JsonFields::EngineName,  OutList.Common.EngineName);

	// Missing field falls through to the C++ default in FASDCompileJobCommon.
	double ChunkSizeField = 0.0;
	if ((*CommonObj)->TryGetNumberField(JsonFields::CompressChunkSizeMB, ChunkSizeField))
	{
		if (!FMath::IsFinite(ChunkSizeField)
			|| ChunkSizeField < (double)MinCompressChunkSizeMB
			|| ChunkSizeField > (double)MaxCompressChunkSizeMB)
		{
			OutError = FString::Printf(
				TEXT("Compile job list '%s': Common.%s (%.0f) is out of range [%d, %d] MB"),
				*FilePath, JsonFields::CompressChunkSizeMB, ChunkSizeField,
				MinCompressChunkSizeMB, MaxCompressChunkSizeMB);
			return false;
		}
		OutList.Common.CompressChunkSizeMB = static_cast<int32>(ChunkSizeField);
	}

	// Missing field falls through to the C++ default (false) in FASDCompileJobCommon.
	(*CommonObj)->TryGetBoolField(JsonFields::bUseDDCCache, OutList.Common.bUseDDCCache);

	// Embedded-quote check on Common fields. These are interpolated into quoted command-line
	// arguments downstream; an embedded '"' would produce a malformed worker invocation.
	struct FCommonField { const TCHAR* Name; const FString& Value; };
	const FCommonField CommonFields[] =
	{
		{ JsonFields::AppName,     OutList.Common.AppName     },
		{ JsonFields::ExeFilename, OutList.Common.ExeFilename },
		{ JsonFields::EngineName,  OutList.Common.EngineName  },
	};
	for (const FCommonField& F : CommonFields)
	{
		if (F.Value.Contains(TEXT("\"")))
		{
			OutError = FString::Printf(
				TEXT("Compile job list '%s': Common.%s contains an embedded quote"),
				*FilePath, F.Name);
			return false;
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* JobsArray = nullptr;
	if (!Root->TryGetArrayField(JsonFields::Jobs, JobsArray))
	{
		OutError = FString::Printf(TEXT("Compile job list '%s' is missing the '%s' array"),
			*FilePath, JsonFields::Jobs);
		return false;
	}

	OutList.Jobs.Reserve(JobsArray->Num());
	for (int32 JobIndex = 0; JobIndex < JobsArray->Num(); ++JobIndex)
	{
		const TSharedPtr<FJsonValue>& JobVal = (*JobsArray)[JobIndex];
		const TSharedPtr<FJsonObject>* JobObj = nullptr;
		if (!JobVal.IsValid() || !JobVal->TryGetObject(JobObj) || !JobObj->IsValid())
		{
			OutError = FString::Printf(
				TEXT("Compile job list '%s': job entry %d is not an object"),
				*FilePath, JobIndex);
			return false;
		}

		FASDCompileJobItem Item;
		(*JobObj)->TryGetStringField(JsonFields::AdapterFamily,   Item.AdapterFamily);
		(*JobObj)->TryGetStringField(JsonFields::SODBPath,        Item.SODBPath);
		(*JobObj)->TryGetStringField(JsonFields::SODBName,        Item.SODBName);
		(*JobObj)->TryGetStringField(JsonFields::OutputPath,      Item.OutputPath);
		(*JobObj)->TryGetStringField(JsonFields::PluginDLL,       Item.PluginDLL);
		(*JobObj)->TryGetStringField(JsonFields::IHV,             Item.IHV);
		(*JobObj)->TryGetStringField(JsonFields::CompilerVersion, Item.CompilerVersion);

		// ABI is serialized as a decimal string so we can distinguish "missing" from a numeric 0.
		FString ABIStr;
		bool bABIValid = false;
		if ((*JobObj)->TryGetStringField(JsonFields::ABI, ABIStr) && !ABIStr.IsEmpty())
		{
			TCHAR* End = nullptr;
			Item.ABI = FCString::Strtoui64(*ABIStr, &End, 10);
			bABIValid = (End != nullptr && *End == TEXT('\0'));
		}

		// Required-field validation. Reject here with a clear error rather than failing in the
		// worker with a malformed compile invocation.
		struct FRequiredField
		{
			const TCHAR* Name;
			const FString& Value;
		};
		const FRequiredField RequiredFields[] =
		{
			{ JsonFields::AdapterFamily, Item.AdapterFamily },
			{ JsonFields::SODBPath,      Item.SODBPath      },
			{ JsonFields::OutputPath,    Item.OutputPath    },
			{ JsonFields::PluginDLL,     Item.PluginDLL     },
		};
		for (const FRequiredField& Required : RequiredFields)
		{
			if (Required.Value.IsEmpty())
			{
				OutError = FString::Printf(
					TEXT("Compile job list '%s': job entry %d is missing required field '%s'"),
					*FilePath, JobIndex, Required.Name);
				return false;
			}
			if (Required.Value.Contains(TEXT("\"")))
			{
				OutError = FString::Printf(
					TEXT("Compile job list '%s': job entry %d field '%s' contains an embedded quote"),
					*FilePath, JobIndex, Required.Name);
				return false;
			}
		}
		if (!bABIValid || Item.ABI == 0)
		{
			OutError = FString::Printf(
				TEXT("Compile job list '%s': job entry %d has a missing, non-numeric, or zero '%s' field"),
				*FilePath, JobIndex, JsonFields::ABI);
			return false;
		}

		OutList.Jobs.Add(MoveTemp(Item));
	}

	return true;
}

} // namespace ASDCore
