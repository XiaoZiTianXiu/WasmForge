// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "pma/Defs.h"
#include "pma/MemoryResource.h"

#include <cstddef>

namespace pma {

/**
    @brief A MemoryResource that delegates to malloc / free.
    @see MemoryResource
*/
class PMAAPI DefaultMemoryResource : public MemoryResource {
public:
    void* allocate(std::size_t size, std::size_t alignment) override;
    void deallocate(void* ptr, std::size_t size, std::size_t alignment) override;
};

}  // namespace pma
