// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNERuntimeLiteRTModelData.h"

#if WITH_NNE_RUNTIME_LITERT

#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace UE::NNERuntimeLiteRT::Private
{
	namespace TFLite
	{
		// .tflite FlatBuffer: bytes 4-7 are the "TFL3" file identifier (TF Lite schema v3).
		constexpr int32 IdentifierOffset = 4;
		constexpr int32 IdentifierSize = 4;
		constexpr int32 MinPayloadSize = IdentifierOffset + IdentifierSize;
		constexpr uint8 TFL3Identifier[IdentifierSize] = { 'T', 'F', 'L', '3' };
	}

	bool FModelData::Store(TArray64<uint8>& OutData) const
	{
		FMemoryWriter64 Writer(OutData, /*bIsPersistent =*/ true);

		uint32 MagicToWrite = FormatMagic;
		int32 VersionToWrite = FormatVersion;
		Writer << MagicToWrite;
		Writer << VersionToWrite;

		Writer.Serialize(const_cast<uint8*>(FileData.GetData()), FileData.Num());

		return !Writer.IsError();
	}

	bool FModelData::Load(TConstArrayView64<uint8> Data)
	{
		FMemoryReaderView Reader(Data, /*bIsPersistent =*/ true);
		uint32 Magic = 0;
		int32 Version = 0;
		Reader << Magic;
		Reader << Version;
		if (Reader.IsError() || Magic != FormatMagic || Version != FormatVersion)
		{
			return false;
		}

		const int64 HeaderBytes = Reader.Tell();
		if (Data.Num() - HeaderBytes < TFLite::MinPayloadSize)
		{
			return false;
		}

		FileData = TConstArrayView64<uint8>(&Data[HeaderBytes], Data.Num() - HeaderBytes);
		
		return FGenericPlatformMemory::Memcmp(&FileData[TFLite::IdentifierOffset], TFLite::TFL3Identifier, TFLite::IdentifierSize) == 0;
	}

	bool FModelData::IsCompatible(TConstArrayView64<uint8> Data)
	{
		FMemoryReaderView Reader(Data, /*bIsPersistent =*/ true);
		uint32 ActualMagic = 0;
		int32 ActualVersion = 0;
		Reader << ActualMagic;
		Reader << ActualVersion;
		if (Reader.IsError() || ActualMagic != FormatMagic || ActualVersion != FormatVersion)
		{
			return false;
		}

		const int64 HeaderBytes = Reader.Tell();
		if (Data.Num() - HeaderBytes < TFLite::MinPayloadSize)
		{
			return false;
		}

		return FGenericPlatformMemory::Memcmp(&Data[HeaderBytes + TFLite::IdentifierOffset], TFLite::TFL3Identifier, TFLite::IdentifierSize) == 0;
	}
}

#endif // WITH_NNE_RUNTIME_LITERT
