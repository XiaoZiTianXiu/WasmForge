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

// Std
#include <vector>

template<size_t BLOCK_SIZE>
struct LinearBlockAllocator {
    // UE Change Begin
    /// Constructor
    LinearBlockAllocator(FMemStack& allocators) : allocators(allocators) {

    }

    /// Allocate a type, type must be trivially destructible
    /// \param count the number of elements
    /// \return the allocated type
    template<typename T>
    T* AllocateArray(uint32_t count) {
        const size_t size = sizeof(T) * count;

    	// Fast path
        uint8_t* bump = blockTop + size;
        if (LIKELY(bump <= blockEnd)) {
        	uint8_t* top = blockTop;
            blockTop = bump;
            return reinterpret_cast<T*>(top);
        }

    	// Allow for unexpected sizes on arrays
    	if (size > BLOCK_SIZE) {
    		return reinterpret_cast<T*>(allocators.PushBytes(size, alignof(T)));
    	}

    	// Push new block
    	Block& block = AllocateBlock();
    	blockTop = block.data + size;
    	blockEnd = block.data + block.tail;
    	return reinterpret_cast<T*>(block.data);
    }
    // UE Change End

private:
    struct Block {
        uint8_t* data{nullptr};
        size_t tail{0};
    };

    /// Allocate a new block
    Block& AllocateBlock() {
        constexpr float kGrowthFactor = 1.5f;

        // New tail
        const size_t length = blocks.empty() ? BLOCK_SIZE : static_cast<size_t>(blocks.back().tail * kGrowthFactor);

        // Create block
        Block& block = blocks.emplace_back();
        block.tail = length;
        // UE Change
        block.data = allocators.PushBytes(block.tail, 8);
        return block;
    }

private:
    // UE Change
    FMemStack& allocators;

    /// All allocated blocks
    std::vector<Block> blocks;

    /// Current block visitation head
    uint32_t freeBlockHead{0};

    // UE Change Begin
    /// Inline block
    uint8_t* blockTop{nullptr};
    uint8_t* blockEnd{nullptr};
    // UE Change End
};
