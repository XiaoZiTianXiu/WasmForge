// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common/MetadataSerialiser.h"

#include "Algo/AnyOf.h"
#include "Algo/MaxElement.h"
#include "HAL/FileManager.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/ArchiveProxy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonTypes.h"

namespace
{
	bool IsValid(const FSHA256Signature& Sha256)
	{
		return Algo::AnyOf(Sha256.Signature);
	}

	// Direct conversion from FString to UTF-8.
	inline void WriteStringToArchive(FArchive* Archive, const FString& Text)
	{
		Archive->Serialize((void*)*Text, Text.Len() * sizeof(TCHAR));
	}

	// Archive proxy that converts TCHAR writes to UTF-8 for TJsonWriter.
	// Used when UTF-8 output is requested, as TJsonWriter only supports TCHAR output.
	class FUtf8ArchiveProxy : public FArchiveProxy
	{
	public:
		using FArchiveProxy::FArchiveProxy;

		virtual void Serialize(void* V, int64 Length) override
		{
			// Accept TCHAR data from TJsonWriter, convert to UTF-8.
			checkf((Length % sizeof(TCHAR)) == 0, TEXT("Unexpected non-TCHAR data length %lld in FUtf8ArchiveProxy"), Length);

			const int64 NumChars = Length / sizeof(TCHAR);
			if (NumChars > 0)
			{
				FTCHARToUTF8 UTF8((const TCHAR*)V, NumChars);
				InnerArchive.Serialize((void*)UTF8.Get(), UTF8.Length());
			}
		}
	};


	static FArchiveProxy* CreateArchiveProxy(FArchive& Archive, EMetadataOutputEncoding Encoding)
	{
		if (Encoding == EMetadataOutputEncoding::Utf8)
		{
			return new FUtf8ArchiveProxy(Archive);
		}
		else
		{
			// For non-UTF-8 encodings, use a standard archive proxy that passes through TCHAR data directly.
			return new FArchiveProxy(Archive);
		}
	}
}

// Creating our own LexToString functions for consitency, some in the global scope vary with upper and lowercase on similar types.
namespace ExtractMetaLex
{
	inline FString LexToString(const int64& Num)
	{
		return FString::Printf(TEXT("%lld"), Num);
	}

	inline FString LexToString(const uint64& Num)
	{
		return FString::Printf(TEXT("%llu"), Num);
	}

	inline FString LexToString(const int32& Num)
	{
		return FString::Printf(TEXT("%d"), Num);
	}

	inline FString LexToString(const uint32& Num)
	{
		return FString::Printf(TEXT("%u"), Num);
	}

	inline FString LexToString(const BuildPatchServices::EFeatureLevel& FeatureLevel)
	{
		return FString(::LexToString(FeatureLevel));
	}

	inline FString LexToString(const FMD5Hash& InHash)
	{
		return BytesToHex(InHash.GetBytes(), InHash.GetSize());
	}

	inline FString LexToString(const FSHAHash& InHash)
	{
		return BytesToHex(InHash.Hash, sizeof(InHash.Hash));
	}

	inline FString LexToString(const FSHA256Signature& InHash)
	{
		return BytesToHex(InHash.Signature, sizeof(InHash.Signature));
	}
}

// A struct to help with serialising data in a more divergent way.
struct FFileMetadata
{
	FString Filename;
	TSet<FString> Tags;
	EFileMetaFlags FileMetaFlags = EFileMetaFlags::None;
	FMD5Hash MD5Hash;
	FSHAHash SHA1Hash;
	FSHA256Signature SHA256Hash;
	FString MIMEType;
	int64 FileSize = 0;
};

struct FChunkMetadata
{
	FGuid Guid;
	int64 Size = 0;
	FSHAHash SHA1Hash;
	FGuid EncryptionSecretId;
	TArray<FString> Files;
};

class FMetadataFormatSerialiserBase
{
public:
	FMetadataFormatSerialiserBase(FArchive* InArchive, BuildPatchServices::EFeatureLevel InFeatureLevel)
		: Archive(InArchive)
		, FeatureLevel(InFeatureLevel)
	{
		checkf(Archive->IsSaving(), TEXT("FMetadataFormatSerialiserBase requires an archive in saving mode"));
	}

protected:
	FArchive* Archive;
	BuildPatchServices::EFeatureLevel FeatureLevel;
};

class FHumanMetadataSerialiser : public FMetadataFormatSerialiserBase
{
public:
	using FMetadataFormatSerialiserBase::FMetadataFormatSerialiserBase;

	~FHumanMetadataSerialiser()
	{
		CompleteSection();
	}

	void AddSection(const FString& SectionName)
	{
		CompleteSection();

		if (SectionName.Len() > 0)
		{
			// Add an extra line break if it's not the beginning of the output.
			if (!bIsFirstSection)
			{
				WriteStringToArchive(Archive, LINE_TERMINATOR);
			}
			else
			{
				bIsFirstSection = false;
			}
			WriteStringToArchive(Archive, SectionName);
			WriteStringToArchive(Archive, TEXT(":") LINE_TERMINATOR);
		}
	}

	void AddKeyValue(const FString& Key, const FString& Value)
	{
		SectionKeyValues.Emplace(Key + TEXT(":"), Value);
	}

	void AddFileMetadata(const FFileMetadata& FileMetadata)
	{
		FString FileStringValue = FString::Printf(TEXT("\"%s\" size:%lld %s"), *FileMetadata.Filename, FileMetadata.FileSize, *ToAttributeList(FileMetadata.FileMetaFlags, FileMetadata.Tags));
		if (FeatureLevel >= BuildPatchServices::EFeatureLevel::StoresFileMD5HashesAndMIMEType)
		{
			if (FileMetadata.MD5Hash.IsValid())
			{
				FileStringValue += FString::Printf(TEXT("MD5:%s "), *ExtractMetaLex::LexToString(FileMetadata.MD5Hash));
			}
		}
		FileStringValue += FString::Printf(TEXT("SHA1:%s "), *ExtractMetaLex::LexToString(FileMetadata.SHA1Hash));
		if (FeatureLevel >= BuildPatchServices::EFeatureLevel::StoresFileSHA256Hashes)
		{
			if (IsValid(FileMetadata.SHA256Hash))
			{
				FileStringValue += FString::Printf(TEXT("SHA256:%s "), *ExtractMetaLex::LexToString(FileMetadata.SHA256Hash));
			}
		}
		if (FeatureLevel >= BuildPatchServices::EFeatureLevel::StoresFileMD5HashesAndMIMEType)
		{
			FileStringValue += FString::Printf(TEXT("MIME:%s "), FileMetadata.MIMEType.IsEmpty() ? TEXT("None") : *FileMetadata.MIMEType);
		}
		FileStringValue.RemoveFromEnd(TEXT(" "));

		const FString Line = FString::Printf(TEXT("  %s") LINE_TERMINATOR, *FileStringValue);
		WriteStringToArchive(Archive, Line);
	}

	void AddChunkMetadata(const FChunkMetadata& Metadata)
	{
		FString FileStringValue = FString::Printf(TEXT("DataId:%s SHA1:%s%s size:%lld FilesNum:%d Files:["),
			*Metadata.Guid.ToString(),
			*Metadata.SHA1Hash.ToString(),
			Metadata.EncryptionSecretId.IsValid() ? *(FString(TEXT(" EncryptionSecretId:")) + Metadata.EncryptionSecretId.ToString()) : TEXT(""),
			Metadata.Size,
			Metadata.Files.Num());
		for (const FString& FileName : Metadata.Files)
		{
			FileStringValue += FString::Printf(TEXT("\"%s\" "), *FileName);
		}
		FileStringValue.RemoveFromEnd(TEXT(" "));
		FileStringValue += TEXT("]");

		const FString Line = FString::Printf(TEXT("  %s") LINE_TERMINATOR, *FileStringValue);
		WriteStringToArchive(Archive, Line);
	}

	void AddKeyValue(const FString& Key, const TSet<FString>& Value, const TCHAR* EmptyRepresentation)
	{
		FString StringifiedValue;
		bool bFirst = true;
		for (const FString& Element : Value)
		{
			if (bFirst)
			{
				bFirst = false;
			}
			else
			{
				StringifiedValue += TEXT(", ");
			}
			if (Element.IsEmpty())
			{
				StringifiedValue += EmptyRepresentation;
			}
			else
			{
				StringifiedValue += Element;
			}
		}
		SectionKeyValues.Emplace(Key + TEXT(":"), StringifiedValue);
	}

	template<typename ValueType>
	void AddKeyValue(const FString& Key, const ValueType& Value)
	{
		AddKeyValue(Key, ExtractMetaLex::LexToString(Value));
	}

	// Not used for human readable format.
	void BeginFileArray(const FString& Key) {}
	void EndFileArray() {}

	// Not used for human readable format.
	void BeginChunkArray(const FString& Key) {}
	void EndChunkArray() {}

private:

	FString ToAttributeList(EFileMetaFlags FileMetaFlags, const TSet<FString>& Tags)
	{
		FString AttributeList;
		if (EnumHasAllFlags(FileMetaFlags, EFileMetaFlags::ReadOnly))
		{
			AttributeList += TEXT("readonly ");
		}
		if (EnumHasAllFlags(FileMetaFlags, EFileMetaFlags::Compressed))
		{
			AttributeList += TEXT("compressed ");
		}
		if (EnumHasAllFlags(FileMetaFlags, EFileMetaFlags::UnixExecutable))
		{
			AttributeList += TEXT("executable ");
		}
		for (const FString& Tag : Tags)
		{
			if (!Tag.IsEmpty())
			{
				AttributeList += TEXT("tag:") + Tag;
				AttributeList += TEXT(" ");
			}
		}
		return AttributeList;
	}

	void CompleteSection()
	{
		if (SectionKeyValues.Num() > 0)
		{
			// Format and output the file.
			// This is only used for "MANIFEST DETAIL" section, where key-value pairs are used, so we can align the values by the longest key.
			int32 MaxKeyNameLength = Algo::MaxElementBy(SectionKeyValues, [](const TPair<FString, FString>& Element) { return Element.Key.Len(); })->Key.Len();
			if (MaxKeyNameLength > 0)
			{
				MaxKeyNameLength++;
			}
			for (const TPair<FString, FString>& SectionKeyValue : SectionKeyValues)
			{
				const FString Line = FString::Printf(TEXT("  %*s%s") LINE_TERMINATOR, -MaxKeyNameLength, *SectionKeyValue.Key, *SectionKeyValue.Value);
				WriteStringToArchive(Archive, Line);
			}
			SectionKeyValues.Reset();
		}
	}

private:
	TArray<TPair<FString, FString>> SectionKeyValues;
	bool bIsFirstSection = true;
};

class FJsonMetadataSerialiser : public FMetadataFormatSerialiserBase
{
public:
	FJsonMetadataSerialiser(FArchive* InArchive, BuildPatchServices::EFeatureLevel InFeatureLevel)
		: FMetadataFormatSerialiserBase(InArchive, InFeatureLevel)
		, JsonWriter(TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(Archive))
	{
		JsonWriter->WriteObjectStart();
	}

	~FJsonMetadataSerialiser()
	{
		JsonWriter->WriteObjectEnd();
		JsonWriter->Close();
	}

	void AddKeyValue(const FString& Key, const bool& Value)
	{
		JsonWriter->WriteValue(Key, Value);
	}

	void AddKeyValue(const FString& Key, const uint32& Value)
	{
		const int64 SupportedValue = Value;
		JsonWriter->WriteValue(Key, SupportedValue);
	}

	void AddKeyValue(const FString& Key, const int64& Value)
	{
		JsonWriter->WriteValue(Key, Value);
	}

	void AddKeyValue(const FString& Key, const FString& Value)
	{
		JsonWriter->WriteValue(Key, Value);
	}

	void AddKeyValue(const FString& Key, const BuildPatchServices::EFeatureLevel& Value)
	{
		AddKeyValue(Key, ExtractMetaLex::LexToString(Value));
	}

	void AddFileMetadata(const FFileMetadata& Value)
	{
		JsonWriter->WriteObjectStart();
		AddKeyValue(TEXT("Filename"), Value.Filename);
		AddKeyValue(TEXT("Tags"), Value.Tags, TEXT(""));
		if (FeatureLevel >= BuildPatchServices::EFeatureLevel::StoresFileMD5HashesAndMIMEType)
		{
			if (Value.MD5Hash.IsValid())
			{
				AddKeyValue(TEXT("MD5"), ExtractMetaLex::LexToString(Value.MD5Hash));
			}
		}
		AddKeyValue(TEXT("SHA1"), ExtractMetaLex::LexToString(Value.SHA1Hash));
		if (FeatureLevel >= BuildPatchServices::EFeatureLevel::StoresFileSHA256Hashes)
		{
			if (IsValid(Value.SHA256Hash))
			{
				AddKeyValue(TEXT("SHA256"), ExtractMetaLex::LexToString(Value.SHA256Hash));
			}
		}
		if (FeatureLevel >= BuildPatchServices::EFeatureLevel::StoresFileMD5HashesAndMIMEType)
		{
			AddKeyValue(TEXT("MIME"), Value.MIMEType);
		}
		AddKeyValue(TEXT("FileSize"), Value.FileSize);
		AddKeyValue(TEXT("IsReadOnly"), EnumHasAllFlags(Value.FileMetaFlags, EFileMetaFlags::ReadOnly));
		AddKeyValue(TEXT("IsCompressed"), EnumHasAllFlags(Value.FileMetaFlags, EFileMetaFlags::Compressed));
		AddKeyValue(TEXT("IsExecutable"), EnumHasAllFlags(Value.FileMetaFlags, EFileMetaFlags::UnixExecutable));
		JsonWriter->WriteObjectEnd();
	}

	void AddChunkMetadata(const FChunkMetadata& Value)
	{
		JsonWriter->WriteObjectStart();
		AddKeyValue(TEXT("Guid"), Value.Guid.ToString());
		AddKeyValue(TEXT("Size"), Value.Size);
		AddKeyValue(TEXT("SHA1"), ExtractMetaLex::LexToString(Value.SHA1Hash));
		if (Value.EncryptionSecretId.IsValid())
		{
			AddKeyValue(TEXT("EncryptionSecretId"), Value.EncryptionSecretId.ToString());
		}
		JsonWriter->WriteArrayStart("Files");
		for (const FString& FileName : Value.Files)
		{
			JsonWriter->WriteValue(*FileName);
		}
		JsonWriter->WriteArrayEnd();
		JsonWriter->WriteObjectEnd();
	}

	void AddKeyValue(const FString& Key, const TSet<FString>& Values, const TCHAR* EmptyRepresentation)
	{
		JsonWriter->WriteArrayStart(Key);
		for (const FString& Value : Values)
		{
			if (Value.IsEmpty())
			{
				JsonWriter->WriteValue(EmptyRepresentation);
			}
			else
			{
				JsonWriter->WriteValue(Value);
			}
		}
		JsonWriter->WriteArrayEnd();
	}

	// JSON does not use sections.
	void AddSection(const FString& Section) { }

	void BeginFileArray(const FString& Key)
	{
		JsonWriter->WriteArrayStart(Key);
	}

	void EndFileArray()
	{
		JsonWriter->WriteArrayEnd();
	}

	void BeginChunkArray(const FString& Key)
	{
		JsonWriter->WriteArrayStart(Key);
	}

	void EndChunkArray()
	{
		JsonWriter->WriteArrayEnd();
	}

private:
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> JsonWriter;
};

template<typename TSerialiser>
void Serialise(const IBuildManifest& Manifest, FArchive* Archive, EMetadataOutputEncoding OutputEncoding)
{
	checkf(Archive != nullptr, TEXT("Serialise requires a valid archive object"));
	TUniquePtr<FArchiveProxy> ArchiveProxy(CreateArchiveProxy(*Archive, OutputEncoding));
	TSerialiser Serialiser(ArchiveProxy.Get(), Manifest.GetFeatureLevel());

	TMap<FStringView, TSet<FString>> FileToTagsMap;
	TSet<FString> FileTagList;
	Manifest.GetFileTagList(FileTagList);
	for (const FString& Tag : FileTagList)
	{
		for (const FStringView& TaggedFile : Manifest.GetBuildFileListView({ Tag }))
		{
			FileToTagsMap.FindOrAdd(TaggedFile).Add(Tag);
		}
	}

	Serialiser.AddSection(TEXT("MANIFEST DETAIL"));

	Serialiser.AddKeyValue(TEXT("FeatureLevel"), Manifest.GetFeatureLevel());
	Serialiser.AddKeyValue(TEXT("FeatureLevelInt"), static_cast<int64>(Manifest.GetFeatureLevel()));
	Serialiser.AddKeyValue(TEXT("AppId"), Manifest.GetAppID());
	Serialiser.AddKeyValue(TEXT("AppName"), Manifest.GetAppName());
	Serialiser.AddKeyValue(TEXT("VersionString"), Manifest.GetVersionString());
	Serialiser.AddKeyValue(TEXT("UniqueBuildId"), Manifest.GetUniqueBuildId());
	Serialiser.AddKeyValue(TEXT("LaunchExe"), Manifest.GetLaunchExe());
	Serialiser.AddKeyValue(TEXT("LaunchCommand"), Manifest.GetLaunchCommand());
	if (Manifest.GetFeatureLevel() >= BuildPatchServices::EFeatureLevel::StoresPrerequisiteIds)
	{
		Serialiser.AddKeyValue(TEXT("PrereqIds"), Manifest.GetPrereqIds(), TEXT(""));
	}
	if (Manifest.GetFeatureLevel() >= BuildPatchServices::EFeatureLevel::StoresPrerequisitesInfo)
	{
		Serialiser.AddKeyValue(TEXT("PrereqName"), Manifest.GetPrereqName());
		Serialiser.AddKeyValue(TEXT("PrereqPath"), Manifest.GetPrereqPath());
		Serialiser.AddKeyValue(TEXT("PrereqArgs"), Manifest.GetPrereqArgs());
	}
	if (Manifest.GetFeatureLevel() >= BuildPatchServices::EFeatureLevel::StoresUninstallActions)
	{
		Serialiser.AddKeyValue(TEXT("UninstallActionPath"), Manifest.GetUninstallActionPath());
		Serialiser.AddKeyValue(TEXT("UninstallActionArgs"), Manifest.GetUninstallActionArgs());
	}
	if (Manifest.GetFeatureLevel() >= BuildPatchServices::EFeatureLevel::ChunkEncryptionSupport)
	{
		bool bManifestIsEncrypted;
		FGuid SecretIdUsedByManifest = Manifest.GetEncryptionSecretId(&bManifestIsEncrypted);
		if (SecretIdUsedByManifest.IsValid())
		{
			Serialiser.AddKeyValue(TEXT("EncryptionSecretId"), SecretIdUsedByManifest.ToString());
			Serialiser.AddKeyValue(TEXT("MetadataIsDecrypted"), !bManifestIsEncrypted);
		}
	}
	Serialiser.AddKeyValue(TEXT("DownloadSize"), Manifest.GetDownloadSize());
	Serialiser.AddKeyValue(TEXT("BuildSize"), Manifest.GetBuildSize());
	Serialiser.AddKeyValue(TEXT("FileTagList"), FileTagList, TEXT("(untagged)"));
	for (const FString& CustomFieldName : Manifest.GetCustomFieldNames())
	{
		IManifestFieldPtr CustomField = Manifest.GetCustomField(CustomFieldName);
		if (CustomField.IsValid())
		{
			Serialiser.AddKeyValue(CustomFieldName, CustomField->AsString());
		}
	}

	Serialiser.AddSection(TEXT("MANIFEST FILES"));

	Serialiser.BeginFileArray(TEXT("Files"));

	TArray<FStringView> FileList = Manifest.GetBuildFileListView();
	for (const FStringView& BuildFileName : FileList)
	{
		FFileMetadata FileMetadata;
		const FString BuildFile(BuildFileName);

		FileMetadata.Filename = BuildFile;
		FileMetadata.Tags = FileToTagsMap[BuildFile];
		FileMetadata.FileMetaFlags = Manifest.GetFileMetaFlags(BuildFile);
		FileMetadata.SHA1Hash = *Manifest.GetFileSHA1Hash(BuildFile);
		FileMetadata.FileSize = Manifest.GetFileSize(BuildFile);
		if (Manifest.GetFeatureLevel() >= BuildPatchServices::EFeatureLevel::StoresFileMD5HashesAndMIMEType)
		{
			FileMetadata.MD5Hash = *Manifest.GetFileMD5Hash(BuildFile);
			FileMetadata.MIMEType = *Manifest.GetFileMIMEType(BuildFile);
		}
		if (Manifest.GetFeatureLevel() >= BuildPatchServices::EFeatureLevel::StoresFileSHA256Hashes)
		{
			FileMetadata.SHA256Hash = *Manifest.GetFileSHA256Hash(BuildFile);
		}
		Serialiser.AddFileMetadata(FileMetadata);
		// FileMetadata destroyed here - memory freed each iteration
	}
	Serialiser.EndFileArray();

	Serialiser.AddSection(TEXT("MANIFEST CHUNKS"));

	// Build chunk-to-file mapping using indices 
	// to avoid duplicating file names (beneficial for large manifests).
	TMap<FGuid, TArray<int32>> ChunksToFileIndices;
	for (int32 FileIndex = 0; FileIndex < FileList.Num(); ++FileIndex)
	{
		const FString BuildFile(FileList[FileIndex]);
		TSet<FGuid> RequiredChunks;
		Manifest.GetChunksRequiredForFiles(TSet<FString>{ BuildFile }, RequiredChunks);
		for (const FGuid& ChunkGuid : RequiredChunks)
		{
			ChunksToFileIndices.FindOrAdd(ChunkGuid).Add(FileIndex);
		}
	}

	Serialiser.BeginChunkArray(TEXT("FileChunks"));
	for (TPair<FGuid, TArray<int32>>& Pair : ChunksToFileIndices)
	{
		FChunkMetadata ChunkInfo;
		ChunkInfo.Guid = Pair.Key;
		Manifest.GetChunkShaHash(ChunkInfo.Guid, ChunkInfo.SHA1Hash);
		Manifest.GetChunkEncryptionSecretId(ChunkInfo.Guid, ChunkInfo.EncryptionSecretId);
		ChunkInfo.Size = Manifest.GetDataSize(ChunkInfo.Guid);

		ChunkInfo.Files.Reserve(Pair.Value.Num());
		for (int32 FileIndex : Pair.Value)
		{
			ChunkInfo.Files.Add(FString(FileList[FileIndex]));
		}

		Serialiser.AddChunkMetadata(ChunkInfo);
	}
	Serialiser.EndChunkArray();
}

void FMetadataSerialiser::SerialiseMetadata(const IBuildManifest& Manifest, FArchive* Archive, EMetadataOutputFormat OutputFormat, EMetadataOutputEncoding OutputEncoding)
{
	switch (OutputFormat)
	{
	case EMetadataOutputFormat::Human:
		Serialise<FHumanMetadataSerialiser>(Manifest, Archive, OutputEncoding);
		break;
	case EMetadataOutputFormat::Json:
		Serialise<FJsonMetadataSerialiser>(Manifest, Archive, OutputEncoding);
		break;
	default:
		break;
	}
}

bool FMetadataSerialiser::SerialiseMetadata(const IBuildManifest& Manifest, const FString& OutputFilename, EMetadataOutputFormat OutputFormat, EMetadataOutputEncoding OutputEncoding)
{
	// Use FArchive for direct serialization to the output file
	// (avoid string memory overhead).
	TUniquePtr<FArchive> Archive(IFileManager::Get().CreateFileWriter(*OutputFilename));
	if (Archive.IsValid())
	{
		// Write UTF-16 BOM if needed.
		if (OutputEncoding == EMetadataOutputEncoding::Utf16)
		{
			UTF16CHAR BOM = UNICODE_BOM;
			Archive->Serialize(&BOM, sizeof(UTF16CHAR));
		}

		// Serialise the manifest metadata to the archive.
		FMetadataSerialiser::SerialiseMetadata(Manifest, Archive.Get(), OutputFormat, OutputEncoding);

		return Archive->Close();
	}

	return false;
}

EMetadataOutputFormat FMetadataSerialiser::GetOutputFormatFromString(const FString& StringOutputFormat)
{
	EMetadataOutputFormat OutputFormat = EMetadataOutputFormat::InvalidOrMax;
	LexFromString(OutputFormat, *StringOutputFormat);
	if (OutputFormat == EMetadataOutputFormat::InvalidOrMax)
	{
		OutputFormat = EMetadataOutputFormat::Human;
	}
	return OutputFormat;
}

EMetadataOutputEncoding FMetadataSerialiser::GetOutputEncodingFromString(const FString& StringOutputEncoding)
{
	EMetadataOutputEncoding OutputEncoding = EMetadataOutputEncoding::InvalidOrMax;
	LexFromString(OutputEncoding, *StringOutputEncoding);
	if (OutputEncoding == EMetadataOutputEncoding::InvalidOrMax)
	{
		OutputEncoding = EMetadataOutputEncoding::Utf8;
	}
	return OutputEncoding;
}

bool LexFromString(EMetadataOutputFormat& MetadataOutputFormat, const TCHAR* Buffer)
{
	static_assert(int(EMetadataOutputFormat::InvalidOrMax) == 2, "Please update LexFromString converter once you change enum");

#define RETURN_IF_EQUAL(Value) if (FCString::Stricmp(Buffer, TEXT(#Value)) == 0) { MetadataOutputFormat = EMetadataOutputFormat::Value; return true; }
	const TCHAR* const Prefix = TEXT("EMetadataOutputFormat::");
	const SIZE_T PrefixLen = FCString::Strlen(Prefix);
	if (FCString::Strnicmp(Buffer, Prefix, PrefixLen) == 0)
	{
		Buffer += PrefixLen;
	}
	RETURN_IF_EQUAL(Human);
	RETURN_IF_EQUAL(Json);
	// Did not match
	MetadataOutputFormat = EMetadataOutputFormat::InvalidOrMax;
	return false;
#undef RETURN_IF_EQUAL
}

bool LexFromString(EMetadataOutputEncoding& MetadataEncoding, const TCHAR* Buffer)
{
	static_assert(int(EMetadataOutputEncoding::InvalidOrMax) == 2, "Please update LexFromString converter once you change enum");

#define RETURN_IF_EQUAL(Value) if (FCString::Stricmp(Buffer, TEXT(#Value)) == 0) { MetadataEncoding = EMetadataOutputEncoding::Value; return true; }
	const TCHAR* const Prefix = TEXT("EMetadataOutputEncoding::");
	const SIZE_T PrefixLen = FCString::Strlen(Prefix);
	if (FCString::Strnicmp(Buffer, Prefix, PrefixLen) == 0)
	{
		Buffer += PrefixLen;
	}
	RETURN_IF_EQUAL(Utf8);
	RETURN_IF_EQUAL(Utf16);
	// Did not match
	MetadataEncoding = EMetadataOutputEncoding::InvalidOrMax;
	return false;
#undef RETURN_IF_EQUAL
}