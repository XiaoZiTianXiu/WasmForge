// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "genesplicer/Splicer.h"

namespace gs4 {

Splicer::~Splicer() = default;

Splicer::Splicer(MemoryResource* memRes_) :
    memRes{memRes_} {
}

}  // namespace gs4
