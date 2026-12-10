// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "genesplicer/TypeDefs.h"
#include "genesplicer/types/Block.h"
#include "genesplicer/types/BlockStorage.h"
#include "pma/TypeDefs.h"

#include <cstdint>

namespace gs4 {

class NeutralMeshPool {
public:
    NeutralMeshPool(MemoryResource* memRes);
    NeutralMeshPool(const Reader* deltaArchetype, ConstArrayView<const Reader*> dnaReaders, MemoryResource* memRes);
    ConstArrayView<XYZTiledMatrix<16u>> getData() const;
    Vec3 getDNAVertexPosition(std::uint16_t dnaIndex, std::uint16_t meshIndex, std::uint32_t vertexIndex) const;
    Vec3 getArchetypeVertexPosition(std::uint16_t meshIndex, std::uint32_t vertexIndex) const;
    std::uint32_t getVertexCount(std::uint16_t meshIndex) const;

    template<class Archive>
    void serialize(Archive& archive) {
        archive(dnas, arch);
    }

private:
    Vector<XYZTiledMatrix<16u>> dnas;
    Vector<RawVector3Vector> arch;
};

}  // namespace gs4
