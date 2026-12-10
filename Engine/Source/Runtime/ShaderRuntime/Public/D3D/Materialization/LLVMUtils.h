// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "GPUReshape/LLVM/LLVMHeader.h"
#include "GPUReshape/LLVM/LLVMBlock.h"
#include "GPUReshape/LLVM/LLVMBlockMetadata.h"

static uint32_t DecodeForward(uint32_t id) {
	return static_cast<uint32_t>(-static_cast<int32_t>(id));
}

static int64_t DecodeSigned(uint64_t value) {
	uint64_t shr = value >> 1;
	return (value & 0x1) ? -static_cast<int64_t>(shr) : static_cast<int64_t>(shr);
}

static uint64_t EncodeSigned(int64_t value) {
	int64_t shl = value << 1;
	return (value < 0) ? ((-shl) | 0x1) : shl;
}

/** Helper, inflates abbreviation operands to accomodate for the altered records */
static void InflateAbbreviations(LLVMBlock* Block)
{
	for (const LLVMRecord& Record : Block->records)
	{
		// Resolve the abbreviation
		LLVMAbbreviation* Abbreviation = nullptr;
		switch (Record.abbreviation.type)
		{
			case LLVMRecordAbbreviationType::None:
				continue;
			case LLVMRecordAbbreviationType::BlockMetadata:
				Abbreviation = &Block->metadata->abbreviations[Record.abbreviation.abbreviationId];
				break;
			case LLVMRecordAbbreviationType::BlockLocal:
				Abbreviation = &Block->abbreviations[Record.abbreviation.abbreviationId];
				break;
			default:
				checkNoEntry();
				continue;
		}

		// Operand ordering not the same
		uint32_t OperandOffset = 0;

		// +1, skip the r-id literal
		for (int32 i = 1; i < Abbreviation->parameters.Num(); i++)
		{
			LLVMAbbreviationParameter& Parameter = Abbreviation->parameters[i];
			
			// Handle encoding
			switch (Parameter.encoding)
			{
				case LLVMAbbreviationEncoding::Literal:
				{
					if (OperandOffset >= Record.opCount)
					{
						break;
					}
						
					// If the literal no longer matches, VBR it
					if (Record.ops[OperandOffset] != Parameter.value)
					{
						Parameter.encoding = LLVMAbbreviationEncoding::VBR;
						Parameter.value = 4;
					}
					
					OperandOffset++;
					break;
				}
				case LLVMAbbreviationEncoding::Fixed:
				{
					if (OperandOffset >= Record.opCount)
					{
						break;
					}
						
					uint64_t Value = Record.ops[OperandOffset++];

					// If the value exceeds the fixed encoding, VBR it
					if (Value >= (1ull << Parameter.value))
					{
						Parameter.encoding = LLVMAbbreviationEncoding::VBR;
						Parameter.value = 4;
					}
					break;
				}
				case LLVMAbbreviationEncoding::VBR:
				case LLVMAbbreviationEncoding::Char6:
				{
					OperandOffset++;
					break;
				}
				case LLVMAbbreviationEncoding::Array:
				{
					LLVMAbbreviationParameter& Contained = Abbreviation->parameters[++i];
						
					if (Contained.encoding == LLVMAbbreviationEncoding::Fixed)
					{
						for (uint32_t j = OperandOffset; j < Record.opCount; j++)
						{
							// If the value exceeds the fixed encoding, VBR it
							if (Record.ops[j] >= (1ull << Contained.value))
							{
								Contained.encoding = LLVMAbbreviationEncoding::VBR;
								Contained.value = 4;
								break;
							}
						}
					}
						
					OperandOffset = Record.opCount;
					break;
				}
				case LLVMAbbreviationEncoding::Blob:
				{
					OperandOffset = Record.opCount;
					break;
				}
			}
		}
	}
}
