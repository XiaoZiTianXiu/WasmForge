// 
// The MIT License (MIT)
// 
// Copyright (c) 2024 Advanced Micro Devices, Inc.,
// Fatalist Development AB (Avalanche Studio Group),
// and Miguel Petersen.
// 
// All Rights Reserved.
// 
// Permission is hereby granted, free of charge, to any person obtaining a copy 
// of this software and associated documentation files (the "Software"), to deal 
// in the Software without restriction, including without limitation the rights 
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies 
// of the Software, and to permit persons to whom the Software is furnished to do so, 
// subject to the following conditions:
// 
// The above copyright notice and this permission notice shall be included in all 
// copies or substantial portions of the Software.
// 
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, 
// INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR 
// PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE 
// FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, 
// ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
// 

#include "GPUReshape/DXILPhysicalBlockScan.h"
#include "GPUReshape/LLVM/LLVMBitStreamReader.h"
#include "GPUReshape/LLVM/LLVMBitStreamWriter.h"
#include "GPUReshape/LLVM/LLVMBlockMetadata.h"

#include "Misc/MemStack.h"

/*
 * The LLVM bit-stream specification is easy to understand, that is once you've already implemented it.
 *
 * LLVM Specification
 *   https://llvm.org/docs/BitCodeFormat.html#module-code-version-record
 * */

// UE Change Begin
DXILPhysicalBlockScan::DXILPhysicalBlockScan(FMemStack& Allocator) : Allocator(Allocator), recordAllocator(Allocator) {

}
// UE Change End

DXILPhysicalBlockScan::~DXILPhysicalBlockScan() {
    DestroyBlockContents(&root);
}

void DXILPhysicalBlockScan::SetBlockFilter(uint64_t shlBitMask) {
    shlBlockFilter = shlBitMask;
}

bool DXILPhysicalBlockScan::Scan(const void *byteCode, uint64_t byteLength) {
    auto bcHeader = static_cast<const DXILHeader *>(byteCode);

    // Keep header
    header = *bcHeader;

    // Must be DXIL
    if (header.identifier != 'LIXD') {
        return false;
    }

    // Construct bit stream
    //   ? Bit streams begin from the identifier
    LLVMBitStreamReader stream(reinterpret_cast<const uint8_t *>(&bcHeader->identifier) + header.codeOffset, header.codeSize);

    // Validate bit stream
    if (!stream.ValidateAndConsume()) {
        return false;
    }

    // Must start with a sub-block
    if (stream.FixedEnum<LLVMReservedAbbreviation>(2) != LLVMReservedAbbreviation::EnterSubBlock) {
        return false;
    }

    // Parse block hierarchy
    if (ScanEnterSubBlock(stream, &root) != ScanResult::OK || stream.IsError()) {
        return false;
    }

    // OK
    return true;
}

// UE Change Begin
static float GetBlockRecordPreallocationFactor(LLVMReservedBlock Block)
{
	switch (Block)
	{
	default:
		return 0.0f;
	case LLVMReservedBlock::Constants:
		return 2.0f;
	case LLVMReservedBlock::Parameter:
		return 1.4f;
	case LLVMReservedBlock::MetadataAttachment:
		return 0.8f;
	case LLVMReservedBlock::Function:
		return 0.7f;
	case LLVMReservedBlock::Metadata:
		return 0.6f;
	case LLVMReservedBlock::Type:
		return 0.4f;
	case LLVMReservedBlock::ParameterGroup:
		return 0.4f;
	case LLVMReservedBlock::ValueSymTab:
		return 0.3f;
	case LLVMReservedBlock::Module:
		return 0.2f;
	}
}
// UE Change End

DXILPhysicalBlockScan::ScanResult DXILPhysicalBlockScan::ScanEnterSubBlock(LLVMBitStreamReader &stream, LLVMBlock *block) {
    /*
     * LLVM Specification
     *   [ENTER_SUBBLOCK, blockidvbr8, newabbrevlenvbr4, <align32bits>, blocklen_32]
     * */

    // Read identifier
    block->id = stream.VBR<uint32_t>(8);

    // Set uid
    block->uid = uidCounter++;

    // Any metadata?
    // UE Change Begin
    if (auto it = metadataLookup.Find(block->id)) {
        block->metadata = *it;
    }
    // UE Change End

    // Read abbreviation size
    block->abbreviationSize = stream.VBR<uint32_t>(4);
	// UE Change
	check(block->abbreviationSize <= 5);

    // Align32
    stream.AlignDWord();

    // Read number of dwords
    // UE Change
    block->blockDWords = stream.Fixed<uint32_t>();

    // Id zero indicates BLOCKINFO
    if (block->id == 0) {
        return ScanBlockInfo(stream, block, block->abbreviationSize);
    }

    // Part of filter?
    if (shlBlockFilter != UINT64_MAX && !(shlBlockFilter & (1ull << block->id))) {
    	// UE Change Begin
    	// Guaranteed dword alignment here
    	block->blockScanData = stream.GetSafeData();

        // Just skip the contents
        stream.Skip(block->blockDWords * sizeof(uint32_t));
        stream.AlignDWord();
        return ScanResult::OK;
    	// UE Change End
    }

	// UE Change Begin
	// Preallocation
	uint32_t reservedRecords = GetBlockRecordPreallocationFactor(static_cast<LLVMReservedBlock>(block->id)) * block->blockDWords;
	block->records.Reserve(reservedRecords);
	block->elements.Reserve(reservedRecords);
	// UE Change End

    // Scan all abbreviations
	for (;;) {
		// UE Change Begin
		// Aligned?
		if (enableRecordByteAlignment) {
			stream.AlignByte();
		}
		// UE Change End

        // Read id
        auto abbreviationId = stream.Fixed<uint32_t>(block->abbreviationSize);

        // Stop current block?
        if (abbreviationId == static_cast<uint32_t>(LLVMReservedAbbreviation::EndBlock)) {
            stream.AlignDWord();
            break;
        }

        // Handle identifier
        switch (abbreviationId) {
            default: {
                if (ScanRecord(stream, block, abbreviationId) != ScanResult::OK) {
                    return ScanResult::Error;
                }
                break;
            }

            case static_cast<uint32_t>(LLVMReservedAbbreviation::EnterSubBlock): {
                // Add element
                block->elements.Add(LLVMBlockElement(LLVMBlockElementType::Block, static_cast<uint32_t>(block->blocks.Num())));

                // Scan child tree
            	// UE Change Begin
            	// TODO: MemStack
                if (ScanEnterSubBlock(stream, block->blocks.Add_GetRef(new LLVMBlock())) != ScanResult::OK) {
                    return ScanResult::Error;
                }
            	// UE Change End
                break;
            }

            case static_cast<uint32_t>(LLVMReservedAbbreviation::DefineAbbreviation): {
                if (ScanAbbreviation(stream, block) != ScanResult::OK) {
                    return ScanResult::Error;
                }
                break;
            }

            case static_cast<uint32_t>(LLVMReservedAbbreviation::UnabbreviatedRecord): {            	
                if (ScanUnabbreviatedRecord(stream, block) != ScanResult::OK) {
                    return ScanResult::Error;
                }
                break;
            }
        }
    }

    // OK
    return ScanResult::OK;
}

DXILPhysicalBlockScan::ScanResult DXILPhysicalBlockScan::ScanAbbreviation(LLVMBitStreamReader &stream, LLVMBlock *block) {
    /*
     * LLVM Specification
     *   [DEFINE_ABBREV, numabbrevopsvbr5, abbrevop0, abbrevop1, …]
     * */

    // Add element
    block->elements.Add(LLVMBlockElement(LLVMBlockElementType::Abbreviation, static_cast<uint32_t>(block->abbreviations.Num())));

    // Create new abbreviation
    LLVMAbbreviation &abbreviation = block->abbreviations.AddDefaulted_GetRef();

    // Get number of ops
    auto opCount = stream.VBR<uint32_t>(5);

    // Preallocate
    // UE Change
    abbreviation.parameters.SetNumUninitialized(opCount, EAllowShrinking::No);

    // Scan all ops
    for (uint32_t i = 0; i < opCount; i++) {
        LLVMAbbreviationParameter &parameter = abbreviation.parameters[i];

        // Literal abbr?
        auto isLiteral = stream.Fixed<uint32_t>(1);

        // Scan abbr
        if (isLiteral) {
            /*
             * LLVM Specification
             *   [11, litvaluevbr8]
             * */

            parameter.encoding = LLVMAbbreviationEncoding::Literal;
            parameter.value = stream.VBR<uint64_t>(8);
        } else {
            /*
             * LLVM Specification
             *   [01, encoding3]
             *   [01, encoding3, valuevbr5]
             * */

            // Scan encoding
            parameter.encoding = stream.FixedEnum<LLVMAbbreviationEncoding>(3);
        	// UE Change
        	parameter.value = 0;

            // Read value if present
            switch (parameter.encoding) {
                default:
                    break;
                case LLVMAbbreviationEncoding::Fixed:
                case LLVMAbbreviationEncoding::VBR:
                    parameter.value = stream.VBR<uint64_t>(5);
                    break;
            }
        }
    }

    // OK
    return ScanResult::OK;
}

DXILPhysicalBlockScan::ScanResult DXILPhysicalBlockScan::ScanUnabbreviatedRecord(LLVMBitStreamReader &stream, LLVMBlock *block) {
    /*
     * LLVM Specification
     *   [UNABBREV_RECORD, codevbr6, numopsvbr6, op0vbr6, op1vbr6, …]
     * */

    // Add element
    block->elements.Add(LLVMBlockElement(LLVMBlockElementType::Record, static_cast<uint32_t>(block->records.Num())));

    // Add record
    LLVMRecord &record = block->records.AddDefaulted_GetRef();

    // Get id
    record.id = stream.VBR<uint32_t>(6);

    // Get number of operands
    record.opCount = stream.VBR<uint32_t>(6);

    // Allocate
    record.ops = recordAllocator.AllocateArray<uint64_t>(record.opCount);

    // Scan all ops
    for (uint32_t i = 0; i < record.opCount; i++) {
        record.ops[i] = stream.VBR<uint64_t>(6);
    }

    // OK
    return ScanResult::OK;
}

DXILPhysicalBlockScan::ScanResult DXILPhysicalBlockScan::ScanBlockInfo(LLVMBitStreamReader &stream, LLVMBlock *block, uint32_t abbreviationSize) {
    // Current metadata
    LLVMBlockMetadata *metadata{nullptr};

    // Scan all abbreviations
	for (;;) {
        // Read id
        auto abbreviationId = stream.Fixed<uint32_t>(abbreviationSize);

        // Stop current block?
        if (abbreviationId == static_cast<uint32_t>(LLVMReservedAbbreviation::EndBlock)) {
            stream.AlignDWord();
            break;
        }

        // Handle identifier
        switch (abbreviationId) {
            default: {
                checkfSlow(false, TEXT("Unexpected abbreviation id in BLOCKINFO"));
                return ScanResult::Error;
            }

            case static_cast<uint32_t>(LLVMReservedAbbreviation::DefineAbbreviation): {
                checkfSlow(metadata, TEXT("Abbreviation in BLOCKINFO without SETBID"));

                if (ScanAbbreviation(stream, metadata) != ScanResult::OK) {
                    return ScanResult::Error;
                }
                break;
            }

            case static_cast<uint32_t>(LLVMReservedAbbreviation::UnabbreviatedRecord): {
                LLVMBlockMetadata* current = metadata;

                // May change the block
                if (ScanUnabbreviatedInfoRecord(stream, &metadata) != ScanResult::OK) {
                    return ScanResult::Error;
                }

                // Add as child if new BID
                if (current != metadata) {
                    block->blocks.Add(metadata);
                }
                break;
            }
        }
    }

    // OK
    return ScanResult::OK;
}

DXILPhysicalBlockScan::ScanResult DXILPhysicalBlockScan::ScanUnabbreviatedInfoRecord(LLVMBitStreamReader &stream, LLVMBlockMetadata **metadata) {
    /*
     * LLVM Specification
     *   [UNABBREV_RECORD, codevbr6, numopsvbr6, op0vbr6, op1vbr6, …]
     * */

    // Add record
    LLVMRecord record;

    // Get id
    record.id = stream.VBR<uint32_t>(6);

    // Get number of operands
    record.opCount = stream.VBR<uint32_t>(6);

    // Allocate
    record.ops = recordAllocator.AllocateArray<uint64_t>(record.opCount);

    // Scan all ops
    for (uint32_t i = 0; i < record.opCount; i++) {
        record.ops[i] = stream.VBR<uint64_t>(6);
    }

    // Handle type
    switch (record.id) {
        default: {
            break;
        }
        case static_cast<uint32_t>(LLVMBlockInfoRecord::SetBID): {
            // Allocate meta
            // UE Change
            auto *meta = new LLVMBlockMetadata();

            // Set id
            meta->id = record.Op32(0);

            // Assign lookup
            checkfSlow(record.opCount == 1, TEXT("Unexpected record count"));
            // UE Change
            metadataLookup.Add(meta->id, meta);

            // Set new metadata
            *metadata = meta;

            // OK
            return ScanResult::OK;
        }
        case static_cast<uint32_t>(LLVMBlockInfoRecord::BlockName): {
            // TODO: Parse name
            break;
        }
        case static_cast<uint32_t>(LLVMBlockInfoRecord::SetRecordName): {
            // TODO: Parse record name
            break;
        }
    }

    // Must have metadata
    (*metadata)->records.Add(record);

    // OK
    return ScanResult::OK;
}

DXILPhysicalBlockScan::ScanResult DXILPhysicalBlockScan::ScanRecord(LLVMBitStreamReader &stream, LLVMBlock *block, uint32_t encodedAbbreviationId) {
    /*
     * LLVM Specification
     *   Abbreviation IDs 4 and above are defined by the stream itself, and specify an abbreviated record encoding.
     * */

    // Check validity
    if (encodedAbbreviationId < 4) {
        checkfSlow(false, TEXT("Invalid record entered"));
        return ScanResult::Error;
    }

    // Add element
    block->elements.Add(LLVMBlockElement(LLVMBlockElementType::Record, static_cast<uint32_t>(block->records.Num())));

    // Add record
    LLVMRecord &record = block->records.AddDefaulted_GetRef();

    // To index
    uint32_t abbreviationIndex = encodedAbbreviationId - 4;

    // Get abbreviation
    const LLVMAbbreviation *abbreviation{nullptr};

    // Does this block have an associated BLOCKINFO?
    if (block->metadata) {
        /*
         * LLVM Specification
         *   Any abbreviations defined in a BLOCKINFO record for the particular block type receive IDs first, in order, followed by any abbreviations defined within the block itself.
         *   Abbreviated data records reference this ID to indicate what abbreviation they are invoking.
         * */

        // Part of the BLOCKINFO's set?
        if (abbreviationIndex < static_cast<uint32_t>(block->metadata->abbreviations.Num())) {
            abbreviation = &block->metadata->abbreviations[abbreviationIndex];

            // Set as metadata
            record.abbreviation.type = LLVMRecordAbbreviationType::BlockMetadata;
            record.abbreviation.abbreviationId = abbreviationIndex;
        } else {
            abbreviationIndex -= static_cast<uint32_t>(block->metadata->abbreviations.Num());
        }
    }

    // No info or beyond the info abbreviations?
    if (!abbreviation) {
        abbreviation = &block->abbreviations[abbreviationIndex];

        // Set as local
        record.abbreviation.type = LLVMRecordAbbreviationType::BlockLocal;
        record.abbreviation.abbreviationId = abbreviationIndex;
    }

    // Scan id
    record.id = static_cast<uint32_t>(ScanTrivialAbbreviationParameter(stream, abbreviation->parameters[0]));
	
	// TODO: You can avoid this entirely by doing a pre-pass + alloc

    // Flush
    // UE Change
    recordOperandCache.resize(0);

    // Early reserve
    if (recordOperandCache.capacity() < abbreviation->parameters.Num() - 1) {
        recordOperandCache.reserve(abbreviation->parameters.Num() - 1);
    }

    // Scan all ops
    for (uint32_t i = 1; i < static_cast<uint32_t>(abbreviation->parameters.Num()); i++) {
        const LLVMAbbreviationParameter &parameter = abbreviation->parameters[i];

        // Handle encoding
        switch (parameter.encoding) {
            default: {
                checkfSlow(false, TEXT("Unknown encoding"));
                return ScanResult::Error;
            }

                /* Trivial types */
            case LLVMAbbreviationEncoding::Literal:
            case LLVMAbbreviationEncoding::Fixed:
            case LLVMAbbreviationEncoding::VBR:
            case LLVMAbbreviationEncoding::Char6: {
                recordOperandCache.push_back(ScanTrivialAbbreviationParameter(stream, parameter));
                break;
            }

                /* Array */
            case LLVMAbbreviationEncoding::Array: {
                /*
                 * LLVM Specification
                *    When reading an array in an abbreviated record, the first integer is a vbr6 that indicates the array length, followed by the encoded elements of the array.
                 *   An array may only occur as the last operand of an abbreviation (except for the one final operand that gives the array’s type).
                 * */

                // Get contained type
                const LLVMAbbreviationParameter &contained = abbreviation->parameters[++i];

                // Get array count
                auto count = stream.VBR<uint64_t>(6);

                // Preallocate length
                const uint64_t dataOffset = recordOperandCache.size();
                recordOperandCache.resize(dataOffset + count);

                // Scan all elements
                //  ? Flatten the switch to improve inlining efforts
                switch (contained.encoding) {
                    default:
                        checkfSlow(false, TEXT("Unexpected encoding"));
                        break;

                    /* Handle cases */
                    case LLVMAbbreviationEncoding::Literal: {
                        std::fill_n(recordOperandCache.data() + dataOffset, count, contained.value);
                        break;
                    }
                    case LLVMAbbreviationEncoding::Fixed: {
                        for (uint32_t elementIndex = 0; elementIndex < count; elementIndex++) {
                            recordOperandCache[dataOffset + elementIndex] = stream.Fixed<uint64_t>(static_cast<uint32_t>(contained.value));
                        }
                        break;
                    }
                    case LLVMAbbreviationEncoding::VBR: {
                        for (uint32_t elementIndex = 0; elementIndex < count; elementIndex++) {
                            recordOperandCache[dataOffset + elementIndex] = stream.VBR<uint64_t>(static_cast<uint32_t>(contained.value));
                        }
                        break;
                    }
                    case LLVMAbbreviationEncoding::Char6: {
                        for (uint32_t elementIndex = 0; elementIndex < count; elementIndex++) {
                            recordOperandCache[dataOffset + elementIndex] = stream.Char6();
                        }
                        break;
                    }
                }

                // Must be end
                checkfSlow(i == abbreviation->parameters.Num() - 1, TEXT("Array contained type not last abbreviation parameter"));
                break;
            }

                /* Blob */
            case LLVMAbbreviationEncoding::Blob: {
                /*
                 * LLVM Specification
                *    This field is emitted as a vbr6, followed by padding to a 32-bit boundary (for alignment) and an array of 8-bit objects.
                 *    The array of bytes is further followed by tail padding to ensure that its total length is a multiple of 4 bytes.
                 * */

                // Read size
                record.blobSize = stream.VBR<uint64_t>(6);

                // Align
                stream.AlignDWord();

                // Assign blob
                record.blob = stream.GetSafeData();

                // Skip blob (takes byte count)
                stream.Skip(static_cast<uint32_t>(record.blobSize));
                break;
            }
        }
    }

    // Set op count
    record.opCount = static_cast<uint32_t>(recordOperandCache.size());

    // Allocate final records
    record.ops = recordAllocator.AllocateArray<uint64_t>(static_cast<uint32_t>(recordOperandCache.size()));
    std::memcpy(record.ops, recordOperandCache.data(), sizeof(uint64_t) * recordOperandCache.size());

    // OK
    return ScanResult::OK;
}

uint64_t DXILPhysicalBlockScan::ScanTrivialAbbreviationParameter(LLVMBitStreamReader &stream, const LLVMAbbreviationParameter &parameter) {
    switch (parameter.encoding) {
        default:
			checkfSlow(false, TEXT("Unexpected encoding"));
            return 0;

            /* Handle cases */
        case LLVMAbbreviationEncoding::Literal: {
            return parameter.value;
        }
        case LLVMAbbreviationEncoding::Fixed: {
            return stream.Fixed<uint64_t>(static_cast<uint32_t>(parameter.value));
        }
        case LLVMAbbreviationEncoding::VBR: {
            return stream.VBR<uint64_t>(static_cast<uint32_t>(parameter.value));
        }
        case LLVMAbbreviationEncoding::Char6: {
            return stream.Char6();
        }
    }
}

void DXILPhysicalBlockScan::Stitch(DXStream &out) {
    // Write back header
    uint64_t headerOffset = out.Append(header);

    // Standard writer
    LLVMBitStreamWriter stream(out);

    // Add header
    stream.AddHeaderValidation();

    // Enter block
    stream.FixedEnum<LLVMReservedAbbreviation>(LLVMReservedAbbreviation::EnterSubBlock, 2);

    // Write root block
    WriteSubBlock(stream, &root);

    // Close up any loose words
    stream.Close();

    // End offset
    uint64_t endOffset = out.GetOffset();

    // Total length
    uint64_t byteLength = endOffset - headerOffset;

    // Patch header
    auto* stitchHeader = out.GetMutableDataAt<DXILHeader>(headerOffset);
    stitchHeader->dwordCount = static_cast<uint32_t>(byteLength / sizeof(uint32_t));
    stitchHeader->codeSize = static_cast<uint32_t>(byteLength - sizeof(DXILHeader));
}

// UE Change Begin
void DXILPhysicalBlockScan::DestroyBlockContents(const LLVMBlock *block) {
    for (LLVMBlock *child : block->blocks) {
        // Destroy all child containers
        DestroyBlockContents(child);

        // Release block
    	delete child;
    }
}
// UE Change End

DXILPhysicalBlockScan::WriteResult DXILPhysicalBlockScan::WriteSubBlock(LLVMBitStreamWriter &stream, const LLVMBlock *block) {
    /*
     * LLVM Specification
     *   [ENTER_SUBBLOCK, blockidvbr8, newabbrevlenvbr4, <align32bits>, blocklen_32]
     * */

    // Write identifier
    stream.VBR<uint32_t>(block->id, 8);

    // Write abbreviation size
    stream.VBR<uint32_t>(block->abbreviationSize, 4);

    // Align32
    stream.AlignDWord();

    // Write number of dwords
    LLVMBitStreamWriter::Position lengthPos = stream.Fixed<uint32_t>(0);

    // Id zero indicates BLOCKINFO
    if (block->id == 0) {
        return WriteBlockInfo(stream, block, lengthPos);
    }

	// UE Change Begin
	// If scan data, this block was skipped
	// Just write it in its entirety
	if (block->blockScanData) {
		return WriteBlockScanData(stream, block, lengthPos);
	}
	// UE Change End

    // Write according to element order
	for (const LLVMBlockElement& element : block->elements) {
		// UE Change Begin
		// Aligned?
		if (enableRecordByteAlignment) {
			stream.AlignByte();
		}
		// UE Change End

        switch (static_cast<LLVMBlockElementType>(element.type)) {
            case LLVMBlockElementType::Block: {
                const LLVMBlock* child = block->blocks[element.id];

                // Header
                stream.Fixed<uint32_t>(static_cast<uint32_t>(LLVMReservedAbbreviation::EnterSubBlock), block->abbreviationSize);

                // Write it!
                if (WriteResult result = WriteSubBlock(stream, child); result != WriteResult::OK) {
                    return result;
                }
                break;
            }
            case LLVMBlockElementType::Abbreviation: {
                const LLVMAbbreviation& abbreviation = block->abbreviations[element.id];

                // Header
                stream.Fixed<uint32_t>(static_cast<uint32_t>(LLVMReservedAbbreviation::DefineAbbreviation), block->abbreviationSize);

                // Write it!
                if (WriteResult result = WriteAbbreviation(stream, abbreviation); result != WriteResult::OK) {
                    return result;
                }
                break;
            }
            case LLVMBlockElementType::Record: {
                const LLVMRecord& record = block->records[element.id];

                // Has abbreviation?
                WriteResult result;
                if (record.abbreviation.type != LLVMRecordAbbreviationType::None) {
                    /*
                     * LLVM Specification
                     *   Any abbreviations defined in a BLOCKINFO record for the particular block type receive IDs first, in order, followed by any abbreviations defined within the block itself.
                     *   Abbreviated data records reference this ID to indicate what abbreviation they are invoking.
                     * */

                    uint32_t encodedAbbreviationId = 4;

                    // Determine id from scanned type
                    switch (record.abbreviation.type) {
                        default: {
                            checkfSlow(false, TEXT("Unexpected abbreviation type"));
                            break;
                        }
                        case LLVMRecordAbbreviationType::BlockMetadata: {
                            encodedAbbreviationId += record.abbreviation.abbreviationId;
                            break;
                        }
                        case LLVMRecordAbbreviationType::BlockLocal: {
                            // Index after metadata abbreviations
                            if (block->metadata) {
                                encodedAbbreviationId += static_cast<uint32_t>(block->metadata->abbreviations.Num());
                            }

                            // Local indexc
                            encodedAbbreviationId += record.abbreviation.abbreviationId;
                            break;
                        }
                    }

                    // Write id
                    stream.Fixed<uint32_t>(encodedAbbreviationId, static_cast<uint8_t>(block->abbreviationSize));

                    // Write contents
                    result = WriteRecord(stream, block, record);
                } else {
                    // Write id
                    stream.Fixed<uint32_t>(static_cast<uint32_t>(LLVMReservedAbbreviation::UnabbreviatedRecord), static_cast<uint8_t>(block->abbreviationSize));

                    // Write contents
                    result = WriteUnabbreviatedRecord(stream, record);
                }

                // OK?
                if (result != WriteResult::OK) {
                    return result;
                }
                break;
            }
        }
	}

	// UE Change Begin
	// Aligned?
	if (enableRecordByteAlignment) {
		stream.AlignByte();
	}
	// UE Change End

    // End block
    stream.Fixed<uint32_t>(static_cast<uint32_t>(LLVMReservedAbbreviation::EndBlock), block->abbreviationSize);

    // Must be aligned
    stream.AlignDWord();

    // Patch position, -1 to exclude the length itself
    stream.FixedPatch<uint32_t>(lengthPos, static_cast<uint32_t>(LLVMBitStreamWriter::Position::DWord(lengthPos, stream.Pos()) - 1));

    // OK
    return WriteResult::OK;
}

// UE Change Begin
DXILPhysicalBlockScan::WriteResult DXILPhysicalBlockScan::WriteBlockScanData(LLVMBitStreamWriter& stream, const LLVMBlock* block, const LLVMBitStreamWriter::Position& lengthPos) {
	// Write out the original scan data
	stream.WriteDWord(static_cast<const uint8_t*>(block->blockScanData), block->blockDWords);

	// Must be aligned
	stream.AlignDWord();

	// Patch position, -1 to exclude the length itself
	uint32_t length = static_cast<uint32_t>(LLVMBitStreamWriter::Position::DWord(lengthPos, stream.Pos()) - 1);
	stream.FixedPatch<uint32_t>(lengthPos, length);

	// For scan data this must always line up
	checkfSlow(length == block->blockDWords, TEXT("Mismatched scan to written block dword length"));

	// OK
	return WriteResult::OK;
}
// UE Change End

DXILPhysicalBlockScan::WriteResult DXILPhysicalBlockScan::WriteBlockInfo(LLVMBitStreamWriter &stream, const LLVMBlock *block, const LLVMBitStreamWriter::Position &lengthPos) {
    // Each metadata segment is exposed as a block
    for (const LLVMBlock* bid : block->blocks) {
        // Emit SetBID
        stream.Fixed<uint32_t>(static_cast<uint32_t>(LLVMReservedAbbreviation::UnabbreviatedRecord), block->abbreviationSize);
        stream.VBR<uint32_t>(static_cast<uint32_t>(LLVMBlockInfoRecord::SetBID), 6);

        // One operand [opCount, bid]
        stream.VBR<uint32_t>(1, 6);
        stream.VBR<uint32_t>(bid->id, 6);

        // Write all abbreviations
        for (const LLVMAbbreviation &abbreviation: bid->abbreviations) {
            stream.Fixed<uint32_t>(static_cast<uint32_t>(LLVMReservedAbbreviation::DefineAbbreviation), block->abbreviationSize);

            // Write it!
            if (WriteResult result = WriteAbbreviation(stream, abbreviation); result != WriteResult::OK) {
                return result;
            }
        }

        // Write all records
        for (const LLVMRecord &record: bid->records) {
            stream.Fixed<uint32_t>(static_cast<uint32_t>(LLVMReservedAbbreviation::UnabbreviatedRecord), block->abbreviationSize);

            // Write it!
            if (WriteResult result = WriteUnabbreviatedRecord(stream, record); result != WriteResult::OK) {
                return result;
            }
        }
    }

    // End block
    stream.Fixed<uint32_t>(static_cast<uint32_t>(LLVMReservedAbbreviation::EndBlock), block->abbreviationSize);

    // Must be aligned
    stream.AlignDWord();

    // Patch position, -1 to exclude the length itself
    stream.FixedPatch<uint32_t>(lengthPos, static_cast<uint32_t>(LLVMBitStreamWriter::Position::DWord(lengthPos, stream.Pos()) - 1));

    // OK
    return WriteResult::OK;
}

DXILPhysicalBlockScan::WriteResult DXILPhysicalBlockScan::WriteAbbreviation(LLVMBitStreamWriter &stream, const LLVMAbbreviation &abbreviation) {
    /*
     * LLVM Specification
     *   [DEFINE_ABBREV, numabbrevopsvbr5, abbrevop0, abbrevop1, …]
     * */

    // Write count
    stream.VBR<uint32_t>(static_cast<uint32_t>(abbreviation.parameters.Num()), 5);

    for (const LLVMAbbreviationParameter &parameter: abbreviation.parameters) {
        const bool isLiteral = parameter.encoding == LLVMAbbreviationEncoding::Literal;

        // Write literal state
        stream.Fixed<uint32_t>(isLiteral, 1);

        if (isLiteral) {
            /*
             * LLVM Specification
             *   [11, litvaluevbr8]
             * */

            stream.VBR<uint64_t>(parameter.value, 8);
        } else {
            /*
             * LLVM Specification
             *   [01, encoding3]
             *   [01, encoding3, valuevbr5]
             * */

            // Write encoding
            stream.FixedEnum<LLVMAbbreviationEncoding>(parameter.encoding, 3);

            // Write value
            switch (parameter.encoding) {
                default:
                    break;
                case LLVMAbbreviationEncoding::Fixed:
                case LLVMAbbreviationEncoding::VBR:
                    stream.VBR<uint64_t>(parameter.value, 5);
                    break;
            }
        }
    }

    // OK
    return WriteResult::OK;
}

DXILPhysicalBlockScan::WriteResult DXILPhysicalBlockScan::WriteUnabbreviatedRecord(LLVMBitStreamWriter &stream, const LLVMRecord &record) {
    /*
    * LLVM Specification
    *   [UNABBREV_RECORD, codevbr6, numopsvbr6, op0vbr6, op1vbr6, …]
    * */

    // Write id
    stream.VBR<uint32_t>(record.id, 6);

    // Write count
    stream.VBR<uint32_t>(record.opCount, 6);

    // Write all operands
    for (uint32_t i = 0; i < record.opCount; i++) {
        stream.VBR<uint64_t>(record.ops[i], 6);
    }

    // OK
    return WriteResult::OK;
}

DXILPhysicalBlockScan::WriteResult DXILPhysicalBlockScan::WriteRecord(LLVMBitStreamWriter &stream, const LLVMBlock *block, const LLVMRecord &record) {
    // Get abbreviation
    const LLVMAbbreviation *abbreviation{nullptr};

    // Determine from scanned type
    switch (record.abbreviation.type) {
        case LLVMRecordAbbreviationType::None:
            break;
        case LLVMRecordAbbreviationType::BlockMetadata:
            abbreviation = &block->metadata->abbreviations[record.abbreviation.abbreviationId];
            break;
        case LLVMRecordAbbreviationType::BlockLocal:
            abbreviation = &block->abbreviations[record.abbreviation.abbreviationId];
            break;
    }

    // Validate
    checkfSlow(abbreviation, TEXT("Writing abbreviated record with no abbreviation"));

    // Current operand offset
    uint32_t operandOffset{0};

    // Write id, usually literal parameter with no writeback
    if (abbreviation->parameters[0].encoding != LLVMAbbreviationEncoding::Literal) {
        WriteTrivialAbbreviationParameter(stream, abbreviation->parameters[0], record.id);
    }

    // Write all operands
    for (uint32_t i = 1; i < static_cast<uint32_t>(abbreviation->parameters.Num()); i++) {
        const LLVMAbbreviationParameter &parameter = abbreviation->parameters[i];

        // Handle encoding
        switch (parameter.encoding) {
            default: {
                checkfSlow(false, TEXT("Unknown encoding"));
                return WriteResult::Error;
            }

                /* Trivial types */
            case LLVMAbbreviationEncoding::Literal:
            case LLVMAbbreviationEncoding::Fixed:
            case LLVMAbbreviationEncoding::VBR:
            case LLVMAbbreviationEncoding::Char6: {
                if (WriteResult result = WriteTrivialAbbreviationParameter(stream, parameter, record.Op(operandOffset++)); result != WriteResult::OK) {
                    return result;
                }
                break;
            }

                /* Array */
            case LLVMAbbreviationEncoding::Array: {
                /*
                 * LLVM Specification
                *    When reading an array in an abbreviated record, the first integer is a vbr6 that indicates the array length, followed by the encoded elements of the array.
                 *   An array may only occur as the last operand of an abbreviation (except for the one final operand that gives the array’s type).
                 * */

                // Get contained type
                const LLVMAbbreviationParameter &contained = abbreviation->parameters[++i];

                // Always the last parameter
                const uint32_t count = record.opCount - operandOffset;

                // Write count
                stream.VBR<uint64_t>(count, 6);

                // Write all elements
                for (uint32_t elementIndex = 0; elementIndex < count; elementIndex++) {
                    if (WriteResult result = WriteTrivialAbbreviationParameter(stream, contained, record.Op(operandOffset++)); result != WriteResult::OK) {
                        return result;
                    }
                }
                break;
            }

                /* Blob */
            case LLVMAbbreviationEncoding::Blob: {
                /*
                 * LLVM Specification
                *    This field is emitted as a vbr6, followed by padding to a 32-bit boundary (for alignment) and an array of 8-bit objects.
                 *    The array of bytes is further followed by tail padding to ensure that its total length is a multiple of 4 bytes.
                 * */

                // Write size
                stream.VBR<uint64_t>(record.blobSize, 6);

                // Align to dword
                stream.AlignDWord();

                // Write out blob, size already aligned to dword
                checkfSlow(record.blobSize % sizeof(uint32_t) == 0, TEXT("Blob size must dword aligned"));
                stream.WriteDWord(record.blob, static_cast<uint32_t>(record.blobSize / sizeof(uint32_t)));
                break;
            }
        }
    }

    // OK
    return WriteResult::OK;
}

DXILPhysicalBlockScan::WriteResult DXILPhysicalBlockScan::WriteTrivialAbbreviationParameter(LLVMBitStreamWriter &stream, const LLVMAbbreviationParameter &parameter, uint64_t op) {
    switch (parameter.encoding) {
        default:
			checkfSlow(false, TEXT("Unexpected encoding"));
            return WriteResult::Error;

            /* Handle cases */
        case LLVMAbbreviationEncoding::Literal: {
            // No writeback, already part of the abbreviation
            break;
        }
        case LLVMAbbreviationEncoding::Fixed: {
            stream.Fixed<uint64_t>(op, static_cast<uint32_t>(parameter.value));
            break;
        }
        case LLVMAbbreviationEncoding::VBR: {
            stream.VBR<uint64_t>(op, static_cast<uint32_t>(parameter.value));
            break;
        }
        case LLVMAbbreviationEncoding::Char6: {
            stream.Char6(static_cast<char>(op));
            break;
        }
    }

    // OK
    return WriteResult::OK;
}
