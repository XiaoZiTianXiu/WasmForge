// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// Helpers for reading UE shader blobs ([FShaderResourceTable SRT][DXBC][Optional-data
// trailer]) and turning them into D3D12 PSO inputs. RT frequency shaders are not
// supported yet.
#pragma once

#include "CoreMinimal.h"
#include "Templates/RefCounting.h"
#include "D3D12ThirdParty.h"

DECLARE_LOG_CATEGORY_EXTERN(LogNvdbgGenerator, Log, All);

bool ExtractShaderDebugHash(const uint8* Bytecode, uint32 ByteSize, FString& OutHashHex);

bool SliceNativeBytecode(const uint8* BlobPtr, int32 BlobSize, const uint8*& OutPtr, uint32& OutSize);
inline bool SliceNativeBytecode(const TArray<uint8>& Blob, const uint8*& OutPtr, uint32& OutSize)
{
	return SliceNativeBytecode(Blob.GetData(), Blob.Num(), OutPtr, OutSize);
}

// Strip the FShaderResourceTable prefix and other data from a UE shader blob
// and write just the shader bytecode (DXIL/DXBC) to <OutputDir>/<PdbHashHex>.bin.
// Same PdbHashHex is written at most once per run.
void WriteShaderBytecode(const TArray<uint8>& Blob, const FString& OutputDir, const FString& PdbHashHex);
