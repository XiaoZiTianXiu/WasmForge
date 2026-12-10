// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "raf/Defs.h"
#include "raf/JointRegionAffiliationWriter.h"
#include "raf/VertexRegionAffiliationWriter.h"

#include <cstdint>

namespace raf {

class RegionAffiliationReader;

/**
    @brief Write-only accessors for vertex and joint region affiliation.
*/
class RAFAPI RegionAffiliationWriter : public JointRegionAffiliationWriter, public VertexRegionAffiliationWriter {
protected:
    virtual ~RegionAffiliationWriter();

public:
    virtual void clearRegionNames() = 0;
    virtual void setRegionName(std::uint16_t regionIndex, const char* regionName) = 0;
    virtual void setFrom(const RegionAffiliationReader* source) = 0;
};

}  // namespace raf
