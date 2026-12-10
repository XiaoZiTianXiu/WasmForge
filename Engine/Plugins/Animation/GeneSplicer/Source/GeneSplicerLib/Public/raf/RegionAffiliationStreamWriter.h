// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "raf/Defs.h"
#include "raf/RegionAffiliationWriter.h"
#include "raf/types/Aliases.h"

namespace raf {

class RAFAPI RegionAffiliationStreamWriter : public RegionAffiliationWriter {
public:
    static const StatusCode IOError;

protected:
    virtual ~RegionAffiliationStreamWriter();

public:
    virtual void write() = 0;
};

}  // namespace raf
