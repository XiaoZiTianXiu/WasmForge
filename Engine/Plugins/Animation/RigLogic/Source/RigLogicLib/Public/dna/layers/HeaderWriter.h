// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "dna/Defs.h"

#include <cstdint>

namespace dna {

/**
    @brief Write-only accessors for the header data associated with a rig.
    @warning
        Implementors should inherit from Writer itself and not this class.
    @see Writer
*/
class DNAAPI HeaderWriter {
protected:
    virtual ~HeaderWriter();

public:
    virtual void setFileFormatGeneration(std::uint16_t generation) = 0;
    virtual void setFileFormatVersion(std::uint16_t version) = 0;
};

}  // namespace dna
