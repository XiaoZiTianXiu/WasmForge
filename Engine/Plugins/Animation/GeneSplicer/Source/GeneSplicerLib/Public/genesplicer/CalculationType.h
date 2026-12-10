// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace gs4 {

enum class CalculationType {
    Scalar,  ///< scalar implementation
    SSE,     ///< vectorized implementation
    AVX      ///< vectorized implementation
};

}  // namespace gs4
