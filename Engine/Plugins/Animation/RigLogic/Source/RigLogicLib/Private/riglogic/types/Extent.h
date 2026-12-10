// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <cstdint>

namespace rl4 {

struct Extent {
    std::uint32_t rows;
    std::uint32_t cols;

    std::uint32_t size() const {
        return rows * cols;
    }

    template<class Archive>
    void serialize(Archive& archive) {
        archive(rows, cols);
    }
};

inline bool operator==(const Extent& lhs, const Extent& rhs) {
    return (lhs.rows == rhs.rows && lhs.cols == rhs.cols);
}

inline bool operator!=(const Extent& lhs, const Extent& rhs) {
    return !(lhs == rhs);
}

}  // namespace rl4
