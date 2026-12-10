// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "riglogic/TypeDefs.h"

namespace rl4 {

template<typename T>
struct LODSpec {
    static_assert(std::is_unsigned<T>::value, "Template parameter must be an unsigned integer type");
    Matrix<T> indicesPerLOD;
    // Actual object count that we are LODing eg. RBF solver count, neural network count...
    T count;

    explicit LODSpec(MemoryResource* memRes) :
        indicesPerLOD{memRes},
        count{} {
    }

    LODSpec(Matrix<T>&& indicesPerLOD_, T count_) :
        indicesPerLOD{std::move(indicesPerLOD_)},
        count{count_} {
    }

    template<class Archive>
    void serialize(Archive& archive) {
        archive(indicesPerLOD, count);
    }
};

}  // namespace rl4
