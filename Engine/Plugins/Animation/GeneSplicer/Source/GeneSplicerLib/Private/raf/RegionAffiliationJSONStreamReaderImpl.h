// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "raf/ReaderImpl.h"
#include "raf/RegionAffiliationJSONStreamReader.h"
#include "raf/TypeDefs.h"

namespace raf {

class RegionAffiliationJSONStreamReaderImpl : public ReaderImpl<RegionAffiliationJSONStreamReader> {
public:
    RegionAffiliationJSONStreamReaderImpl(BoundedIOStream* stream_, MemoryResource* memRes_);

    void read() override;

private:
    static sc::StatusProvider status;
    BoundedIOStream* stream;
};

}  // namespace raf
