// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "raf/RegionAffiliation.h"
#include "raf/TypeDefs.h"

namespace raf {

class BaseImpl {
protected:
    explicit BaseImpl(MemoryResource* memRes_) :
        memRes{memRes_},
        regionAffiliation{memRes} {
    }

    ~BaseImpl() = default;

    BaseImpl(const BaseImpl&) = delete;
    BaseImpl& operator=(const BaseImpl&) = delete;

    BaseImpl(BaseImpl&& rhs) = delete;
    BaseImpl& operator=(BaseImpl&&) = delete;

public:
    MemoryResource* getMemoryResource() {
        return memRes;
    }

protected:
    MemoryResource* memRes;
    RegionAffiliation regionAffiliation;
};

}  // namespace raf
