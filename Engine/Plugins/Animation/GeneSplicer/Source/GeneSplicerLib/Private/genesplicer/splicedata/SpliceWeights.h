// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "genesplicer/TypeDefs.h"
#include "genesplicer/types/Aliases.h"
#include "genesplicer/types/Matrix.h"

#include <cstddef>
#include <cstdint>

namespace gs4 {

class SpliceWeights {
public:
    explicit SpliceWeights(std::uint16_t dnaCount, std::uint16_t regionCount, MemoryResource* memRes);
    void set(std::uint16_t dnaStartIndex, ConstArrayView<float> weights);

    ConstArrayView<float> get(std::uint16_t dnaIdx) const;
    const Matrix2D<float>& getData() const;
    std::uint16_t getDNACount() const;
    std::uint16_t getRegionCount() const;

private:
    Matrix2D<float> weights;
};

}  // namespace gs4
