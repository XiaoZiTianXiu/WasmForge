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

#pragma once

// Layer
#include "DXIL/DXILHeader.h"
#include "LLVM/LLVMHeader.h"
#include "LLVM/LLVMBlock.h"
#include "LLVM/LLVMBitStreamWriter.h"
#include "LibCommon/LinearBlockAllocator.h"

// Forward declarations
struct DXStream;
struct LLVMBitStreamReader;
struct LLVMBitStreamWriter;
struct LLVMBlockMetadata;

/// DXIL LLVM decoder
struct DXILPhysicalBlockScan {
public:
    // UE Change Begin
    GPURESHAPEUE_API DXILPhysicalBlockScan(FMemStack& Allocator);
    GPURESHAPEUE_API ~DXILPhysicalBlockScan();
    // UE Change End

    /// Set the block filter
    /// \param shlBitMask
    // UE Change
    GPURESHAPEUE_API void SetBlockFilter(uint64_t shlBitMask);

    /// Scan the DXIL bytecode
    /// \param byteCode code start
    /// \param byteLength byte size of code
    /// \return success state
    // UE Change
    GPURESHAPEUE_API bool Scan(const void* byteCode, uint64_t byteLength);

    /// Stitch the resulting stream
    /// \param out
    // UE Change
    GPURESHAPEUE_API void Stitch(DXStream& out);

    /// Get the root block
    /// \return
    const LLVMBlock& GetRoot() const {
        return root;
    }

    /// Get the root block
    /// \return
    LLVMBlock& GetRoot() {
        return root;
    }
	
	// UE Change Begin
	/// Set the record alignment state
	void SetRecordByteAlignment(bool enabled) {
    	enableRecordByteAlignment = enabled;
    }
	// UE Change End
private:
    /// Destroy a block
    /// \param block source block
    void DestroyBlockContents(const LLVMBlock* block);
    
private:
    /// Result of a scanning operation
    enum class ScanResult {
        OK,
        Error,
        Stop
    };

    /// Scan a new sub block
    /// \param stream the current stream
    /// \param block sub block to populate
    /// \return success or traversal state
    ScanResult ScanEnterSubBlock(LLVMBitStreamReader& stream, LLVMBlock* block);

    /// Scan an abbreviation
    /// \param stream the current stream
    /// \param block block to populate
    /// \return success or traversal state
    ScanResult ScanAbbreviation(LLVMBitStreamReader& stream, LLVMBlock* block);

    /// Scan an unabbreviated record
    /// \param stream the current stream
    /// \param block block to populate
    /// \return success or traversal state
    ScanResult ScanUnabbreviatedRecord(LLVMBitStreamReader& stream, LLVMBlock* block);

    /// Scan an unabbreviated INFOBLOCK record
    /// \param stream the current stream
    /// \param block block to populate
    /// \return success or traversal state
    ScanResult ScanUnabbreviatedInfoRecord(LLVMBitStreamReader& stream, LLVMBlockMetadata** metadata);

    /// Scan a new sub BLOCKINFO
    /// \param stream the current stream
    /// \param block sub BLOCKINFO to populate
    /// \param abbreviationSize fixed abbreviation size for record scanning
    /// \return success or traversal state
    ScanResult ScanBlockInfo(LLVMBitStreamReader& stream, LLVMBlock* block, uint32_t abbreviationSize);

    /// Scan an abbreviated record
    /// \param stream the current stream
    /// \param block block to populate
    /// \param encodedAbbreviationId encoded identifier for abbreviation expansion
    /// \return success or traversal state
    ScanResult ScanRecord(LLVMBitStreamReader& stream, LLVMBlock* block, uint32_t encodedAbbreviationId);

    /// Expand a trivial abbreviated parameter
    /// \param stream the current stream
    /// \param parameter the trivial parameter
    /// \return expanded value
    uint64_t ScanTrivialAbbreviationParameter(LLVMBitStreamReader& stream, const LLVMAbbreviationParameter& parameter);

private:
    /// Result of a write operation
    enum class WriteResult {
        OK,
        Error
    };
	
    /// Write a sub block
    /// \param stream destination stream
    /// \param block source block
    /// \return success state
    WriteResult WriteSubBlock(LLVMBitStreamWriter& stream, const LLVMBlock* block);
    
	// UE Change Begin
	/// Write a sub block from its scan data
	/// \param stream destination stream
	/// \param block source block
	/// \return success state
	WriteResult WriteBlockScanData(LLVMBitStreamWriter& stream, const LLVMBlock* block, const LLVMBitStreamWriter::Position& position);
	// UE Change End

    /// Write the BLOCKINFO
    /// \param stream destination stream
    /// \param block source block
    /// \return success state
    WriteResult WriteBlockInfo(LLVMBitStreamWriter &stream, const LLVMBlock *block, const LLVMBitStreamWriter::Position &lengthPos);

    /// Write an abbreviation
    /// \param stream destination stream
    /// \param abbreviation the abbreviation to be written
    /// \return success state
    WriteResult WriteAbbreviation(LLVMBitStreamWriter& stream, const LLVMAbbreviation& abbreviation);

    /// Write a record
    /// \param stream destination stream
    /// \param record the record to be written
    /// \return success state
    WriteResult WriteRecord(LLVMBitStreamWriter& stream, const LLVMBlock* block, const LLVMRecord& record);

    /// Write an unabbreviated record
    /// \param stream destination stream
    /// \param record the record to be written
    /// \return success state
    WriteResult WriteUnabbreviatedRecord(LLVMBitStreamWriter& stream, const LLVMRecord& record);

    /// Write a a trivial abbreviation parameter
    /// \param stream destination stream
    /// \param parameter the parameter to be written
    /// \param op the source opcode
    /// \return success state
    WriteResult WriteTrivialAbbreviationParameter(LLVMBitStreamWriter& stream, const LLVMAbbreviationParameter& parameter, uint64_t op);

private:
	// UE Change
	FMemStack& Allocator;

    /// Top header
    DXILHeader header;

    /// Hierarchical root block
    LLVMBlock root;

private:
    /// UID counter
    uint32_t uidCounter{0};

    /// Current filter
    uint64_t shlBlockFilter = UINT64_MAX;

    /// Cache for flat operand scanning
    // UE Change
	std::vector<uint64_t> recordOperandCache;

	/// Shared allocator for records
	LinearBlockAllocator<sizeof(uint64_t) * 1024u> recordAllocator;

    /// Lookup for out-of-place BLOCKINFO association
    // UE Change
    TMap<uint32_t, LLVMBlockMetadata*> metadataLookup;
	
	// UE Change
	/// If true, aligns all records to dword
	bool enableRecordByteAlignment = false;
};
