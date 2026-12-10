// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LandscapeFileFormatRaw.h"

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformCrt.h"
#include "HAL/UnrealMemory.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"
#include "Math/Vector.h"
#include "Misc/FileHelper.h"
#include "Templates/UnrealTemplate.h"

#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

#define LOCTEXT_NAMESPACE "LandscapeEditor.NewLandscape"

namespace
{
	void WriteMetaData(const TCHAR* InMapFilename, FLandscapeFileResolution InDataResolution, int32 InBitsPerPixel)
	{
		FString RawMetadataFilename = FPaths::SetExtension(InMapFilename, ".json");
		FString JsonStr;
		
		TSharedRef<TJsonWriter<TCHAR>> JsonWriter = TJsonWriterFactory<TCHAR>::Create(&JsonStr);
		TSharedRef<FJsonObject> JsonObject = MakeShareable(new FJsonObject);;
		JsonObject->SetField(TEXT("width"), MakeShared<FJsonValueNumber>(InDataResolution.Width));
		JsonObject->SetField(TEXT("height"), MakeShared<FJsonValueNumber>(InDataResolution.Height));
		JsonObject->SetField(TEXT("bpp"), MakeShared<FJsonValueNumber>(InBitsPerPixel));

		if (FJsonSerializer::Serialize<TCHAR>(JsonObject, JsonWriter))
		{
			FFileHelper::SaveStringToFile(JsonStr, *RawMetadataFilename);
		}
	}

	enum class ERawResolutionError
	{
		CannotReadFileSize,
		EmptyFile,
		FileTooLarge,
		InvalidMetadata,
		InvalidMetadata_Width,
		InvalidMetadata_Height,
		InvalidMetadata_BitsPerPixel,
		CannotDeduceBitsPerPixel,
		CannotDeduceResolution,
		FileSizeNotMultipleOfBytesPerPixel,
		FileSizeMismatch
	};

	struct FGetRawResolutionResults
	{
		// Width and height of the image.
		FLandscapeFileResolution Resolution;
		// 8 or 16
		int32 BitsPerPixel = 0;
	};

	/**
	 * Works out the resolution and bit depth of a headerless raw file, from the <name>.json beside it or else from its extension and size.
	 * @param InFilename		Path of the raw file.
	 * @return					The resolution and bit depth, or the reason they could not be worked out (see GetRawResolutionErrorMessage).
	 */
	using FRawResolutionValueOrError = TValueOrError<FGetRawResolutionResults, ERawResolutionError>;
	TValueOrError<FGetRawResolutionResults, ERawResolutionError> GetRawResolution(const TCHAR* InFilename)
	{
		FGetRawResolutionResults Result;

		const int64 FileSize = IFileManager::Get().FileSize(InFilename);
		if (FileSize < 0)
		{
			return MakeError(ERawResolutionError::CannotReadFileSize);
		}

		if (FileSize == 0)
		{
			return MakeError(ERawResolutionError::EmptyFile);
		}

		// Import reads the whole file with FFileHelper::LoadFileToArray, which cannot load more than this.
		if (FileSize > MAX_int32 - 2)
		{
			return MakeError(ERawResolutionError::FileTooLarge);
		}

		int64 BytesPerPixel = 0;

		const FString RawMetadataFilename = FPaths::SetExtension(InFilename, ".json");
		if (FPaths::FileExists(RawMetadataFilename))
		{
			FString JsonStr;
			FFileHelper::LoadFileToString(JsonStr, *RawMetadataFilename);
			TSharedRef<TJsonReader<TCHAR>> JsonReader = TJsonReaderFactory<TCHAR>::Create(JsonStr);
			TSharedPtr<FJsonObject> JsonObject;
			if (!FJsonSerializer::Deserialize(JsonReader, JsonObject))
			{
				return MakeError(ERawResolutionError::InvalidMetadata);
			}

			// Read as int32: the import code holds resolutions in an FIntPoint, and it keeps the size check below from overflowing.
			int32 Width = 0;
			int32 Height = 0;
			if (!JsonObject->TryGetNumberField(TEXT("width"), Width) || Width <= 0)
			{
				return MakeError(ERawResolutionError::InvalidMetadata_Width);
			}

			if (!JsonObject->TryGetNumberField(TEXT("height"), Height) || Height <= 0)
			{
				return MakeError(ERawResolutionError::InvalidMetadata_Height);
			}

			if (!JsonObject->TryGetNumberField(TEXT("bpp"), Result.BitsPerPixel) || (Result.BitsPerPixel != 8 && Result.BitsPerPixel != 16))
			{
				return MakeError(ERawResolutionError::InvalidMetadata_BitsPerPixel);
			}

			Result.Resolution.Width = Width;
			Result.Resolution.Height = Height;
			BytesPerPixel = Result.BitsPerPixel / 8;
		}
		else
		{
			// No metadata, try to deduce the bit depth from the file extension.
			const FString Extension = FPaths::GetExtension(InFilename);
			const bool bIs16Bit = Extension == FString(TEXT("r16"));
			const bool bIs8Bit = Extension == FString(TEXT("r8"));

			if (!(bIs16Bit || bIs8Bit))
			{
				return MakeError(ERawResolutionError::CannotDeduceBitsPerPixel);
			}

			BytesPerPixel = bIs16Bit ? 2 : 1;
			if (FileSize % BytesPerPixel != 0)
			{
				return MakeError(ERawResolutionError::FileSizeNotMultipleOfBytesPerPixel);
			}

			const int64 NumValues = FileSize / BytesPerPixel;
			const int64 Dimension = FMath::TruncToInt64(FMath::Sqrt(static_cast<double>(NumValues)));

			// Without metadata, the only resolutions we can deduce are square resolutions.
			if (Dimension * Dimension != NumValues)
			{
				return MakeError(ERawResolutionError::CannotDeduceResolution);
			}

			Result.Resolution.Width = static_cast<uint32>(Dimension);
			Result.Resolution.Height = static_cast<uint32>(Dimension);
			Result.BitsPerPixel = bIs16Bit ? 16 : 8;
		}

		const int64 ExpectedFileSize = BytesPerPixel * Result.Resolution.Width * Result.Resolution.Height;
		if (ExpectedFileSize != FileSize)
		{
			return MakeError(ERawResolutionError::FileSizeMismatch);
		}

		return MakeValue(Result);
	}

	FText GetRawResolutionErrorMessage(ERawResolutionError InResult, const TCHAR* InFilename)
	{
		const FText BaseFilename = FText::FromString(FPaths::GetBaseFilename(InFilename));
		switch (InResult)
		{
		case ERawResolutionError::CannotReadFileSize:
			return LOCTEXT("Import_RawFileReadError", "Error reading file");
		case ERawResolutionError::EmptyFile:
			return LOCTEXT("Import_RawFileEmpty", "The file is empty");
		case ERawResolutionError::FileTooLarge:
			return LOCTEXT("Import_RawFileTooLarge", "The file is too large to import (2 GB at most)");
		case ERawResolutionError::InvalidMetadata:
			return FText::Format(LOCTEXT("Import_RawFileInvalidMetadata", "{0}.json beside the file is not valid JSON"), BaseFilename);
		case ERawResolutionError::InvalidMetadata_Width:
			return FText::Format(LOCTEXT("Import_RawFileInvalidWidth", "{0}.json beside the file has a missing or invalid width: use a whole number greater than 0"), BaseFilename);
		case ERawResolutionError::InvalidMetadata_Height:
			return FText::Format(LOCTEXT("Import_RawFileInvalidHeight", "{0}.json beside the file has a missing or invalid height: use a whole number greater than 0"), BaseFilename);
		case ERawResolutionError::InvalidMetadata_BitsPerPixel:
			return FText::Format(LOCTEXT("Import_RawFileInvalidBitsPerPixel", "{0}.json beside the file has a missing or invalid bpp: use 16 (height) or 8 (weight)"), BaseFilename);
		case ERawResolutionError::CannotDeduceBitsPerPixel:
			return FText::Format(LOCTEXT("Import_UnknownBitsPerPixel", "Could not deduce the bit depth from the file extension: use .r16 (height) or .r8 (weight), or put a {0}.json beside the file with width, height and bpp"), BaseFilename);
		case ERawResolutionError::CannotDeduceResolution:
			return FText::Format(LOCTEXT("Import_UnknownResolution", "The file's value count is not a square, so its resolution cannot be deduced: use a .png, or put a {0}.json beside the file with width, height and bpp"), BaseFilename);
		case ERawResolutionError::FileSizeNotMultipleOfBytesPerPixel:
			// Only a 16-bit file can get here: every size is a whole number of 8-bit values.
			return LOCTEXT("Import_RawFileSizeNot16Bit", "The file's size is not a whole number of 16-bit values (possibly not 16-bit?)");
		case ERawResolutionError::FileSizeMismatch:
			return FText::Format(LOCTEXT("Import_RawFileSizeMismatch", "The file's size does not match its resolution and bit depth: check that the file is complete and that {0}.json, if there is one beside it, describes this file"), BaseFilename);
		}
		return FText::GetEmpty();
	}
}

FLandscapeHeightmapFileFormat_Raw::FLandscapeHeightmapFileFormat_Raw()
{
	FileTypeInfo.Description = LOCTEXT("FileFormatRaw_HeightmapDesc", "Heightmap .r16/.raw files");
	FileTypeInfo.Extensions.Add(".r16");
	FileTypeInfo.Extensions.Add(".raw");
	FileTypeInfo.bSupportsExport = true;
}

FLandscapeFileInfo FLandscapeHeightmapFileFormat_Raw::Validate(const TCHAR* HeightmapFilename, FName LayerName) const
{
	FLandscapeFileInfo Result;

	const FRawResolutionValueOrError RawResolutionResultOrError = GetRawResolution(HeightmapFilename);
	if (RawResolutionResultOrError.HasError())
	{
		Result.ResultCode = ELandscapeImportResult::Error;
		Result.ErrorMessage = GetRawResolutionErrorMessage(RawResolutionResultOrError.GetError(), HeightmapFilename);
	}
	else
	{
		const FGetRawResolutionResults& RawResolutionResult = RawResolutionResultOrError.GetValue();
		if (RawResolutionResult.BitsPerPixel != 16)
		{
			Result.ResultCode = ELandscapeImportResult::Error;
			Result.ErrorMessage = LOCTEXT("Import_HeightmapFileBitsPerPixel", "Height file has an invalid number of bits per pixel (possibly not 16-bit?)");
		}
		else
		{
			Result.PossibleResolutions = { RawResolutionResult.Resolution };
		}
	}
	
	return Result;
}

FLandscapeImportData<uint16> FLandscapeHeightmapFileFormat_Raw::Import(const TCHAR* HeightmapFilename, FName LayerName, FLandscapeFileResolution ExpectedResolution) const
{
	FLandscapeImportData<uint16> Result;

	TArray<uint8> TempData;
	if (!FFileHelper::LoadFileToArray(TempData, HeightmapFilename, FILEREAD_Silent))
	{
		Result.ResultCode = ELandscapeImportResult::Error;
		Result.ErrorMessage = LOCTEXT("Import_HeightmapFileReadError", "Error reading heightmap file");
	}
	else if (TempData.Num() != (ExpectedResolution.Width * ExpectedResolution.Height * 2))
	{
		Result.ResultCode = ELandscapeImportResult::Error;
		Result.ErrorMessage = LOCTEXT("Import_HeightmapResolutionMismatch", "The heightmap file's resolution does not match the requested resolution");
	}
	else
	{
		Result.Data.Empty(ExpectedResolution.Width * ExpectedResolution.Height);
		Result.Data.AddUninitialized(ExpectedResolution.Width * ExpectedResolution.Height);
		FMemory::Memcpy(Result.Data.GetData(), TempData.GetData(), ExpectedResolution.Width * ExpectedResolution.Height * 2);
	}

	return Result;
}

void FLandscapeHeightmapFileFormat_Raw::Export(const TCHAR* HeightmapFilename, FName LayerName, TArrayView<const uint16> Data, FLandscapeFileResolution DataResolution, FVector Scale) const
{
	TArray<uint8> TempData;
	TempData.Empty(DataResolution.Width * DataResolution.Height * 2);
	TempData.AddUninitialized(DataResolution.Width * DataResolution.Height * 2);
	FMemory::Memcpy(TempData.GetData(), Data.GetData(), DataResolution.Width * DataResolution.Height * 2);

	if (FFileHelper::SaveArrayToFile(TempData, HeightmapFilename))
	{
		FString Extension = FPaths::GetExtension(HeightmapFilename);

		if (Extension == "raw")
		{
			WriteMetaData(HeightmapFilename, DataResolution, 16);
		}
	}
}

//////////////////////////////////////////////////////////////////////////

FLandscapeWeightmapFileFormat_Raw::FLandscapeWeightmapFileFormat_Raw()
{
	FileTypeInfo.Description = LOCTEXT("FileFormatRaw_WeightmapDesc", "Layer .r8/.raw files");
	FileTypeInfo.Extensions.Add(".r8");
	FileTypeInfo.Extensions.Add(".raw");
	FileTypeInfo.bSupportsExport = true;
}

FLandscapeFileInfo FLandscapeWeightmapFileFormat_Raw::Validate(const TCHAR* WeightmapFilename, FName LayerName) const
{
	FLandscapeFileInfo Result;

	const FRawResolutionValueOrError RawResolutionResultOrError = GetRawResolution(WeightmapFilename);
	if (RawResolutionResultOrError.HasError())
	{
		Result.ResultCode = ELandscapeImportResult::Error;
		Result.ErrorMessage = GetRawResolutionErrorMessage(RawResolutionResultOrError.GetError(), WeightmapFilename);
	}
	else
	{
		const FGetRawResolutionResults& RawResolutionResult = RawResolutionResultOrError.GetValue();
		if (RawResolutionResult.BitsPerPixel != 8)
		{
			Result.ResultCode = ELandscapeImportResult::Error;
			Result.ErrorMessage = LOCTEXT("Import_WeightmapFileBitsPerPixel", "Weightmap file has an invalid number of bits per pixel (possibly not 8-bit?)");
		}
		else
		{
			Result.PossibleResolutions = { RawResolutionResult.Resolution };
		}
	}
	
	return Result;
}

FLandscapeImportData<uint8> FLandscapeWeightmapFileFormat_Raw::Import(const TCHAR* WeightmapFilename, FName LayerName, FLandscapeFileResolution ExpectedResolution) const
{
	FLandscapeImportData<uint8> Result;

	TArray<uint8> TempData;
	if (!FFileHelper::LoadFileToArray(TempData, WeightmapFilename, FILEREAD_Silent))
	{
		Result.ResultCode = ELandscapeImportResult::Error;
		Result.ErrorMessage = LOCTEXT("Import_LayerFileReadError", "Error reading layer file");
	}
	else if (TempData.Num() != (ExpectedResolution.Width * ExpectedResolution.Height))
	{
		Result.ResultCode = ELandscapeImportResult::Error;
		Result.ErrorMessage = LOCTEXT("Import_LayerResolutionMismatch", "The layer file's resolution does not match the requested resolution");
	}
	else
	{
		Result.Data = MoveTemp(TempData);
	}

	return Result;
}

void FLandscapeWeightmapFileFormat_Raw::Export(const TCHAR* WeightmapFilename, FName LayerName, TArrayView<const uint8> Data, FLandscapeFileResolution DataResolution, FVector Scale) const
{
	if (FFileHelper::SaveArrayToFile(Data, WeightmapFilename))
	{
		FString Extension = FPaths::GetExtension(WeightmapFilename);

		if (Extension == "raw")
		{
			WriteMetaData(WeightmapFilename, DataResolution, 8);
		}
	}
}

#undef LOCTEXT_NAMESPACE
