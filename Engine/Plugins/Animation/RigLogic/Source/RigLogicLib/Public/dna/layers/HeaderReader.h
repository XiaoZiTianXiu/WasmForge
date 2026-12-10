// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "dna/Defs.h"

#include <cstdint>

namespace dna {

/**
    @brief Read-only accessors to the header data associated with a rig.
    @warning
        Implementors should inherit from Reader itself and not this class.
*/
class DNAAPI HeaderReader {
protected:
    virtual ~HeaderReader();

public:
    virtual std::uint16_t getFileFormatGeneration() const = 0;
    virtual std::uint16_t getFileFormatVersion() const = 0;
};

}  // namespace dna
