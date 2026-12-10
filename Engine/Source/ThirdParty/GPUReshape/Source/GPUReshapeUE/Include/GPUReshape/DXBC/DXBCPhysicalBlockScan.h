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

#include "CoreMinimal.h"
#include "Misc/MemStack.h"

// Layer
#include "DXBCPhysicalBlock.h"
#include "DXBCPhysicalBlockType.h"
#include "DXBCHeader.h"

// Forward declarations
struct DXStream;

/// DXBC Scanner
struct DXBCPhysicalBlockScan {
public:
    // UE Change
    GPURESHAPEUE_API DXBCPhysicalBlockScan(FMemStack& Allocator);

    /// Scan the DXBC bytecode
    /// \param byteCode code start
    /// \param byteLength byte size of code
    /// \return success state
    // UE Change
    GPURESHAPEUE_API bool Scan(const void* byteCode, uint64_t byteLength);

    /// Stitch the resulting stream
    /// \param out
    // UE Change
    GPURESHAPEUE_API bool Stitch(DXStream& out, bool sign);

    /// Get a physical block of type
    /// \return nullptr if not found
    DXBCPhysicalBlock* GetPhysicalBlock(DXBCPhysicalBlockType type) {
        for (Section& section : sections) {
            if (section.type == type) {
                return &section.block;
            }
        }

        // Not found
        return nullptr;
    }

    /// Add a new physical block
    /// \param type block type
    /// \return block
    // UE Change Begin
    DXBCPhysicalBlock& AddPhysicalBlock(DXBCPhysicalBlockType type) {
        checkfSlow(!GetPhysicalBlock(type), TEXT("Duplicate physical block"));

        // Create section
        Section& section = sections.AddDefaulted_GetRef();
        section.type = type;
        section.unexposedType = static_cast<uint32_t>(type);
        return section.block;
    }
    // UE Change End
	
	// UE Change Begin
	uint32_t GetSectionCount() {
	    return sections.Num();
    }

	DXBCPhysicalBlockType GetSectionType(uint32_t index) {
    	return sections[index].type;
    }

	DXBCPhysicalBlock& GetPhysicalBlock(uint32_t index) {
    	return sections[index].block;
    }
	// UE Change End

    /// Top header
    DXBCHeader header;

private:
    struct Section {
        uint32_t unexposedType;
        DXBCPhysicalBlockType type;
        DXBCPhysicalBlock block;
    };
	
	// UE Change
	FMemStack& Allocator;

    /// All sections
    // UE Change
    TArray<Section, TMemStackAllocator<>> sections;
};
