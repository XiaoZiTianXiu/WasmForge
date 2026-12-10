// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "dna/types/Vector3.h"

#include <cstdint>

namespace dna {

struct TextureCoordinate {
    float u;
    float v;
};

using Position = Vector3;
using Normal = Vector3;
using Delta = Vector3;

struct VertexLayout {
    std::uint32_t position;
    std::uint32_t textureCoordinate;
    std::uint32_t normal;
};

}  // namespace dna
