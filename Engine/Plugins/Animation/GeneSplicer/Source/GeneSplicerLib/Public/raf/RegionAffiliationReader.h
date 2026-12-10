// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "raf/Defs.h"
#include "raf/JointRegionAffiliationReader.h"
#include "raf/VertexRegionAffiliationReader.h"

#include <cstdint>

namespace raf {

/**
    @brief Read-only accessors for vertex and joint region affiliation.
*/
class RAFAPI RegionAffiliationReader : public JointRegionAffiliationReader, public VertexRegionAffiliationReader {
protected:
    virtual ~RegionAffiliationReader();

public:
    virtual std::uint16_t getRegionCount() const = 0;
    virtual StringView getRegionName(std::uint16_t regionIndex) const = 0;
};

}  // namespace raf
