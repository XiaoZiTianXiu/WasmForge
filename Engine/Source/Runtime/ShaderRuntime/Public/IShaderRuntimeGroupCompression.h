// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RHIDefinitions.h"

struct FShaderRuntimeGroupEntry
{
	/** In-place byte code to scan and compress */
	TArray<uint8>* ByteCode = nullptr;
	
	/** Frequency of the shader */
	EShaderFrequency Frequency = SF_NumBits;
};

struct FShaderRuntimeGroup
{
	/** All shaders to compress */
	TArrayView<FShaderRuntimeGroupEntry> Entries;
};

struct FShaderRuntimeGroupCompressionInfo {
	// TODO: This is *way* too specific to the format!
	
	/** If true, source scanning assumes byte aligned records */
	bool bSourceByteAlignedRecords = false;
	
	/** If true, produces byte aligned records */
	bool bDestByteAlignedRecords = false;
	
	/** The minimum number of records that a given pattern needs to apply to before it's considered useful.*/
	uint32_t MinPatternRecordApplicability = 25;

	/** The max bit-width that fixed encodings are able to represent */
	uint32_t MaxFixedEncodingBitWidth = 4;
	
	/** The default variable bit rate chunk size */
	uint32_t DefaultVBRChunkSize = 6;
	
	/** The max fixed-vbr (pass) chunk size */
	uint32_t MaxFVBRChunkSize = 8;
	
	/** The given variable bit rate array chunk sizew */
	uint32_t VBRArrayChunkSize = 6;

	/** Max number of candidate to track for a given RID */
	uint32_t MaxCandidatesPerRecordID = 100'000;

	/** The window size (factor) that's used to determine the variable bit rate chunk size */
	float VariableBitRateValueSelectionWindow = 0.25f;

	/** Enable fixed and variable-bit-rate encoding based on the effective value set */
	bool FineTuneFVBR = true;
};

class IShaderRuntimeGroupCompression
{
public:
	virtual ~IShaderRuntimeGroupCompression() = default;

	/**
	 * Compress all shaders in-place
	 * @param Group The shaders to compress in place
	 * @param Info General compression parameters
	 * @return False if failed
	 */
	virtual bool CompressInPlace(FShaderRuntimeGroup& Group, const FShaderRuntimeGroupCompressionInfo& Info) = 0;
};
