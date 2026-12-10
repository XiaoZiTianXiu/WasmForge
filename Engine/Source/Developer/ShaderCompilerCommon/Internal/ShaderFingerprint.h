// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Array.h"
#include "Containers/Map.h"

/** Structure used to compute similarity between shaders based on their instruction composition */
struct FShaderFingerprint
{
	struct FInstructionEntry
	{
		uint64 Hash = 0;
		uint32 NumOccurrences = 0;
		FString StringRepr;

		bool operator<(const FInstructionEntry& Other) const { return Hash < Other.Hash; }
	};

	enum class EShaderType : uint8 {
		VS,
		PS,
		CS,

		Num,
		Unknown = Num,
	};

	bool IsValid() const
	{
		return Type != EShaderType::Unknown;
	}

	EShaderType Type = EShaderType::Unknown;

	struct FInstructionTypeCounts
	{
		uint32 Export = 0;
		// TODO: count other types, such as image, buffer, vector, scalar, etc.
	} InstructionTypeCounts;

	// Stream of all instruciton hashes encountered while parsing a shader.
	// This only includes the instruction itself, without parameters.
	TArray<uint64> InstructionHashes;

	TArray<FInstructionEntry> Histogram;

	TMap<uint64, FInstructionEntry> InstructionsByHash;

	// Hash of the full original input shader code, before stripping instruction parameters, etc.
	uint64 InputHash = 0;
};

