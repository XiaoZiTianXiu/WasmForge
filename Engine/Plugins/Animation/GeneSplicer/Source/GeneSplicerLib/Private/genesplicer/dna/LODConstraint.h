// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "genesplicer/TypeDefs.h"

#include <cstdint>

namespace gs4 {

class LODConstraint {
public:
    LODConstraint(std::uint16_t maxLOD, std::uint16_t minLOD, MemoryResource* memRes);
    LODConstraint(ConstArrayView<std::uint16_t> lods, MemoryResource* memRes);

    bool hasImpactOn(std::uint16_t lodCount) const;
    std::uint16_t getMaxLOD() const;
    std::uint16_t getMinLOD() const;
    std::uint16_t getLODCount() const;
    void clampTo(std::uint16_t lodCount);
    void applyTo(Vector<std::uint16_t>& unconstrainedLODs) const;
    void applyTo(DynArray<std::uint16_t>& unconstrainedLODs) const;

private:
    Vector<std::uint16_t> lods;
};

}  // namespace gs4
