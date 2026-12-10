// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "NvdbgGeneratorShaderUtils.h"

#include "HAL/FileManager.h"
#include "Logging/LogMacros.h"
#include "Serialization/MemoryReader.h"
#include "ShaderBinaryUtilities.h"
#include "ShaderCodeArchive.h"
#include "Templates/UniquePtr.h"

bool SliceNativeBytecode(const uint8* BlobPtr, int32 BlobSize, const uint8*& OutPtr, uint32& OutSize)
{
	OutPtr = nullptr;
	OutSize = 0;
	if (BlobPtr == nullptr || BlobSize < int32(sizeof(int32)))
	{
		return false;
	}
	const TConstArrayView<uint8> View(BlobPtr, BlobSize);
	const int32 OptionalSize = reinterpret_cast<const int32*>(BlobPtr + BlobSize)[-1];
	if (OptionalSize < 0 || OptionalSize > BlobSize)
	{
		return false;
	}

	FMemoryReaderView Ar(View);
	FShaderResourceTable Srt;
	Ar << Srt;

	const int32 Offset = Ar.Tell();
	if (Ar.IsError() || Offset < 0 || Offset + OptionalSize > BlobSize)
	{
		return false;
	}
	OutPtr = BlobPtr + Offset;
	OutSize = static_cast<uint32>(BlobSize - Offset - OptionalSize);
	return true;
}

bool ExtractShaderDebugHash(const uint8* Bytecode, uint32 ByteSize, FString& OutHashHex)
{
	OutHashHex.Reset();
	if (Bytecode == nullptr || ByteSize < 32)
	{
		return false;
	}
	UE::ShaderBinaryUtilities::FShaderDebugData Data;
	UE::ShaderBinaryUtilities::GetShaderBinaryDebugHashDXBC(Bytecode, ByteSize, Data);
	if (!Data.Hash.IsEmpty())
	{
		OutHashHex = Data.Hash.ToUpper();
		return true;
	}
	if (Data.PDBName.Len() >= 32)
	{
		OutHashHex = Data.PDBName.Left(32).ToUpper();
		return true;
	}
	return false;
}

void WriteShaderBytecode(const TArray<uint8>& Blob, const FString& OutputDir, const FString& PdbHashHex)
{
	static TSet<FString> WrittenHashes;
	bool bAlreadySeen = false;
	WrittenHashes.Add(PdbHashHex, &bAlreadySeen);
	if (bAlreadySeen)
	{
		return;
	}

	const uint8* BytecodePtr = nullptr;
	uint32 BytecodeSize = 0;
	if (!SliceNativeBytecode(Blob, BytecodePtr, BytecodeSize))
	{
		return;
	}

	const FString Path = OutputDir / (PdbHashHex + TEXT(".bin"));
	if (TUniquePtr<FArchive> Writer{ IFileManager::Get().CreateFileWriter(*Path) })
	{
		Writer->Serialize(const_cast<uint8*>(BytecodePtr), BytecodeSize);
		Writer->Close();
		UE_LOGF(LogNvdbgGenerator, Display, "Wrote %ls.bin (%u bytes)", *PdbHashHex, BytecodeSize);
		return;
	}
	UE_LOGF(LogNvdbgGenerator, Error, "Failed to write %ls", *Path);
}

